#include "menus.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "console.h"
#include "shipbill/flatfile.h"
#include "shipbill/rules.h"
#include "shipbill/text.h"
#include "shipbill/validate.h"
#include "views.h"

bool app_save(App *app)
{
    char error[256];
    if (store_save(&app->store, app->db_path, error, sizeof error)) return true;
    printf("  !! Not saved: %s\n", error);
    return false;
}

static void commit(App *app, Bill *bill)
{
    store_touch(bill);
    app_save(app);
}

/* ---- Parties behind id fields ---------------------------------------------------------------------------------- */

static PartyKind ref_kind(RefKind ref)
{
    return ref == REF_EXPORTER || ref == REF_EXPORTER_BRANCH ? PARTY_EXPORTER : PARTY_BUSINESS;
}

static unsigned ref_role(RefKind ref)
{
    switch (ref) {
    case REF_CONSIGNEE: return ROLE_CONSIGNEE;
    case REF_BUYER: return ROLE_BUYER;
    default: return 0;
    }
}

static bool ref_is_branch(RefKind ref)
{
    return ref == REF_EXPORTER_BRANCH || ref == REF_CONSIGNEE_BRANCH || ref == REF_BUYER_BRANCH;
}

/* The party a branch field belongs to: exporter and consignee live on the bill, the buyer on the invoice. */
static int branch_owner(RefKind ref, const Bill *bill, const void *record)
{
    switch (ref) {
    case REF_EXPORTER_BRANCH: return bill->exporter_id;
    case REF_CONSIGNEE_BRANCH: return bill->consignee_id;
    case REF_BUYER_BRANCH: return ((const Invoice *)record)->buyer_id;
    default: return 0;
    }
}

/* A branch belongs to one party, so changing the party clears a branch that is no longer its own. */
static void clear_stale_branch(int party_id, PartyKind kind, int *branch_id, const char *what)
{
    if (*branch_id && !branch_find(party_find(kind, party_id), *branch_id)) {
        *branch_id = 0;
        printf("  The %s branch was cleared because it belongs to another party. Choose a new one.\n", what);
    }
}

/* ---- Editing one field ----------------------------------------------------------------------------------------- */

/* The value as people read it: "1000  Aarav Textiles Pvt Ltd", "INMUN1  Mundra". */
static void display_value(const FieldDesc *f, const Bill *bill, const void *record, char *out, size_t size)
{
    char raw[LONG_SIZE * 2];
    field_get(f, record, raw, sizeof raw);
    if (!*raw) {
        text_copy(out, size, "-");
        return;
    }
    const char *name = NULL;
    if (f->codes) {
        const CodeRef *code = code_find(f->codes, raw);
        name = code ? code->label : "(unknown code)";
    } else if (f->ref != REF_NONE) {
        int id = *(const int *)((const char *)record + f->offset);
        name = ref_is_branch(f->ref) ? branch_label(ref_kind(f->ref), branch_owner(f->ref, bill, record), id)
                                     : party_label(ref_kind(f->ref), id);
    }
    if (name) {
        /* A long party name is cut to fit the screen line. */
        if (snprintf(out, size, "%-8s %s", raw, name) < 0) text_copy(out, size, raw);
    } else {
        text_copy(out, size, raw);
    }
}

static void show_choices(const FieldDesc *f, const Bill *bill, const void *record)
{
    if (f->codes) {
        printf("  Choices for %s:\n", f->label);
        view_code_list(f->codes);
    } else if (ref_is_branch(f->ref)) {
        printf("  Branches:\n");
        view_branches(ref_kind(f->ref), branch_owner(f->ref, bill, record));
    } else if (f->ref != REF_NONE) {
        printf("  Choices for %s:\n", f->label);
        view_parties(ref_kind(f->ref), ref_role(f->ref));
    } else if (f->type == FT_DATE) {
        puts("  Format: YYYY-MM-DD");
    } else if (f->type == FT_BOOL) {
        puts("  Answer y or n");
    }
}

/* Checks a typed value against the code list or party master before it is stored. */
static bool choice_is_valid(const FieldDesc *f, const Bill *bill, const void *record, const char *value)
{
    if (text_is_blank(value)) return true;
    if (f->codes && !code_find(f->codes, value)) {
        printf("  '%s' is not a known %s.\n", value, f->codes->name);
        return false;
    }
    if (f->ref != REF_NONE && text_is_digits(value)) {
        int id = atoi(value);
        PartyKind kind = ref_kind(f->ref);
        if (ref_is_branch(f->ref)) {
            int owner = branch_owner(f->ref, bill, record);
            if (!branch_find(party_find(kind, owner), id)) {
                printf("  %d is not a branch of %s.\n", id, party_label(kind, owner));
                return false;
            }
        } else {
            const PartyRef *party = party_find(kind, id);
            unsigned role = ref_role(f->ref);
            if (!party || (role && !(party->roles & role))) {
                printf("  No %s with id %d.\n", role == ROLE_BUYER ? "buyer" : role ? "consignee" : "exporter", id);
                return false;
            }
        }
    }
    return true;
}

/* Asks for a new value until one is accepted. Enter keeps the current value, '-' clears it.
   Returns false only when input ends. */
static bool edit_field(const FieldDesc *f, Bill *bill, void *record)
{
    show_choices(f, bill, record);
    char current[LONG_SIZE * 2], prompt[LONG_SIZE * 4], answer[LONG_SIZE * 2], error[96];
    display_value(f, bill, record, current, sizeof current);
    snprintf(prompt, sizeof prompt, "  %s [%s]: ", f->label, current);

    for (;;) {
        if (!ask_line(prompt, answer, sizeof answer)) return false;
        if (*answer == '\0') return true;
        if (strcmp(answer, "-") == 0) answer[0] = '\0';
        if (!choice_is_valid(f, bill, record, answer)) continue;
        if (field_set(f, record, answer, error, sizeof error)) return true;
        printf("  %s\n", error);
    }
}

/* Lists the editable fields of a record and lets the user change them one by one. */
static void edit_record(App *app, Bill *bill, const FieldSet *set, void *record, const char *title)
{
    for (;;) {
        print_heading(title);
        int shown = 0;
        const FieldDesc *numbered[64];
        for (size_t i = 0; i < set->count && shown < 64; i++) {
            const FieldDesc *f = &set->fields[i];
            if (f->flags & F_INTERNAL) continue;
            char value[LONG_SIZE * 2];
            display_value(f, bill, record, value, sizeof value);
            numbered[shown++] = f;
            printf("  %2d. %-40s %s%s\n", shown, f->label, value,
                   (f->flags & F_REQUIRED) && !field_is_set(f, record) ? "   <- required" : "");
        }
        int choice;
        if (!ask_number("\nField to change (Enter = done): ", 0, shown, 0, &choice) || choice == 0) return;
        if (!edit_field(numbered[choice - 1], bill, record)) return;

        clear_stale_branch(bill->exporter_id, PARTY_EXPORTER, &bill->exporter_branch_id, "exporter");
        clear_stale_branch(bill->consignee_id, PARTY_BUSINESS, &bill->consignee_branch_id, "consignee");
        if (set == &INVOICE_FIELDS) {
            Invoice *invoice = record;
            clear_stale_branch(invoice->buyer_id, PARTY_BUSINESS, &invoice->buyer_branch_id, "buyer");
        }
        commit(app, bill);
    }
}

/* Walks through the required fields of a new record, then any extra keys named in `also`. */
static bool fill_required(Bill *bill, const FieldSet *set, void *record, const char *const *also)
{
    for (size_t i = 0; i < set->count; i++) {
        const FieldDesc *f = &set->fields[i];
        if ((f->flags & F_REQUIRED) && !(f->flags & F_INTERNAL) && !edit_field(f, bill, record)) return false;
    }
    for (; also && *also; also++) {
        const FieldDesc *f = field_find(set, *also);
        if (f && !edit_field(f, bill, record)) return false;
    }
    return true;
}

/* ---- Editing a list of records --------------------------------------------------------------------------------- */

typedef struct ListKind ListKind;
struct ListKind {
    const char *title;
    const char *noun;
    const FieldSet *fields;
    void *(*push)(void *list);
    void (*remove)(void *list, size_t index);
    size_t (*count)(const void *list);
    void *(*at)(void *list, size_t index);
    void (*init)(void *record);
    void (*describe)(const void *record, char *out, size_t size);
    /* Optional: what happens after a new record's required fields are filled in. */
    bool (*after_add)(App *app, Bill *bill, void *record);
    /* Optional: replaces the plain field editor when a record is opened. */
    void (*open)(App *app, Bill *bill, size_t index);
};

#define LIST_ADAPTER(List, T, prefix)                                                                                \
    static void *prefix##_push_any(void *list)                                                                       \
    {                                                                                                                \
        return prefix##_push((List *)list);                                                                          \
    }                                                                                                                \
    static void prefix##_remove_any(void *list, size_t index)                                                        \
    {                                                                                                                \
        prefix##_remove((List *)list, index);                                                                        \
    }                                                                                                                \
    static size_t prefix##_count_any(const void *list)                                                               \
    {                                                                                                                \
        return ((const List *)list)->count;                                                                          \
    }                                                                                                                \
    static void *prefix##_at_any(void *list, size_t index)                                                           \
    {                                                                                                                \
        return &((List *)list)->items[index];                                                                        \
    }

LIST_ADAPTER(InvoiceList, Invoice, invoice_list)
LIST_ADAPTER(ItemList, Item, item_list)
LIST_ADAPTER(ContainerList, Container, container_list)
LIST_ADAPTER(PackingList, PackingRange, packing_list)
LIST_ADAPTER(DocumentList, Document, document_list)
LIST_ADAPTER(LicenceList, Licence, licence_list)

#define LIST_OPS(prefix) prefix##_push_any, prefix##_remove_any, prefix##_count_any, prefix##_at_any

static void edit_list(App *app, Bill *bill, const ListKind *kind, void *list)
{
    for (;;) {
        print_heading(kind->title);
        size_t count = kind->count(list);
        for (size_t i = 0; i < count; i++) {
            char line[200];
            kind->describe(kind->at(list, i), line, sizeof line);
            printf("  %2zu. %s\n", i + 1, line);
        }
        if (count == 0) printf("  (no %ss yet)\n", kind->noun);

        char answer[32];
        printf("\n  a = add a %s, a number = open it, d and a number = delete it (d2)\n", kind->noun);
        if (!ask_line("Choice (Enter = back): ", answer, sizeof answer) || *answer == '\0') return;

        if (text_equals_ci(answer, "a")) {
            void *record = kind->push(list);
            if (!record) {
                puts("  Out of memory.");
                continue;
            }
            if (kind->init) kind->init(record);
            printf("\n  New %s. Enter keeps the value in brackets.\n", kind->noun);
            bool completed = fill_required(bill, kind->fields, record, NULL);
            if (completed && kind->after_add) kind->after_add(app, bill, record);
            commit(app, bill);
            if (!completed) return;
            continue;
        }

        bool deleting = tolower((unsigned char)answer[0]) == 'd';
        const char *digits = deleting ? text_trim(answer + 1) : answer;
        size_t index = text_is_digits(digits) ? (size_t)strtoul(digits, NULL, 10) : 0;
        if (index < 1 || index > count) {
            puts("  Not one of the choices.");
            continue;
        }
        if (deleting) {
            bool sure;
            char question[80];
            snprintf(question, sizeof question, "  Delete %s %zu? (y/N): ", kind->noun, index);
            if (!ask_yes_no(question, false, &sure)) return;
            if (sure) {
                kind->remove(list, index - 1);
                commit(app, bill);
            }
        } else if (kind->open) {
            kind->open(app, bill, index - 1);
        } else {
            char title[64];
            snprintf(title, sizeof title, "%s %zu", kind->noun, index);
            title[0] = (char)toupper((unsigned char)title[0]);
            edit_record(app, bill, kind->fields, kind->at(list, index - 1), title);
        }
        if (input_ended()) return;
    }
}

/* ---- What each list shows ------------------------------------------------------------------------------------- */

static void describe_item(const void *record, char *out, size_t size)
{
    const Item *item = record;
    char quantity[32] = "?", price[32] = "?", total[48] = "?";
    if (item->quantity.set) dec_to_text(item->quantity.value, quantity, sizeof quantity);
    if (item->unit_price.set) dec_to_text(item->unit_price.value, price, sizeof price);
    Dec line;
    if (item_line_total(item, &line)) dec_format(line, 2, true, total, sizeof total);
    snprintf(out, size, "%-9s %.36s, %s %s x %s = %s", *item->ritc_code ? item->ritc_code : "-", item->description,
             quantity, item->unit, price, total);
}

static void describe_invoice(const void *record, char *out, size_t size)
{
    const Invoice *invoice = record;
    char total[48] = "?";
    Dec amount;
    if (invoice_total(invoice, &amount)) dec_format(amount, 2, true, total, sizeof total);
    snprintf(out, size, "%-16s %s  %s %s  (%zu item%s)", *invoice->number ? invoice->number : "(no number)",
             invoice->date, invoice->currency, total, invoice->items.count, invoice->items.count == 1 ? "" : "s");
}

static void describe_container(const void *record, char *out, size_t size)
{
    const Container *c = record;
    snprintf(out, size, "%-12s %s ft  seal %s", c->number, *c->size ? c->size : "?",
             *c->seal_number ? c->seal_number : "-");
}

static void describe_packing(const void *record, char *out, size_t size)
{
    const PackingRange *r = record;
    char from[24] = "?", to[24] = "?";
    if (r->from.set) dec_to_text(r->from.value, from, sizeof from);
    if (r->to.set) dec_to_text(r->to.value, to, sizeof to);
    snprintf(out, size, "%s to %s %s", from, to, *r->code ? r->code : "CTN");
}

static void describe_document(const void *record, char *out, size_t size)
{
    const Document *d = record;
    const CodeRef *type = code_find(&DOCUMENT_TYPES, d->type_code);
    snprintf(out, size, "%s %s, ref %s", d->type_code, type ? type->label : "", d->reference);
}

static void describe_licence(const void *record, char *out, size_t size)
{
    const Licence *l = record;
    snprintf(out, size, "%s %s", l->registration_number, l->registration_date);
}

static void init_invoice(void *record)
{
    invoice_init(record);
}
static void init_item(void *record)
{
    item_init(record);
}
static void init_document(void *record)
{
    document_init(record);
}

static const ListKind ITEM_LIST = {
    "Items", "item", &ITEM_FIELDS, LIST_OPS(item_list), init_item, describe_item, NULL, NULL,
};

/* After a new invoice: settle who the buyer is, then add its first item. */
static bool after_add_invoice(App *app, Bill *bill, void *record)
{
    (void)app;
    Invoice *invoice = record;
    if (!edit_field(field_find(&INVOICE_FIELDS, "buyer_is_consignee"), bill, invoice)) return false;
    if (!invoice->buyer_is_consignee) {
        if (!edit_field(field_find(&INVOICE_FIELDS, "buyer_id"), bill, invoice)) return false;
        if (!edit_field(field_find(&INVOICE_FIELDS, "buyer_branch_id"), bill, invoice)) return false;
    }
    Item *item = item_list_push(&invoice->items);
    if (!item) return false;
    item_init(item);
    puts("\n  First item on this invoice:");
    return fill_required(bill, &ITEM_FIELDS, item, NULL);
}

static void open_invoice(App *app, Bill *bill, size_t index)
{
    for (;;) {
        Invoice *invoice = &bill->invoices.items[index];
        char title[80];
        snprintf(title, sizeof title, "Invoice %zu: %s", index + 1, invoice->number);
        print_heading(title);
        printf("  1. Invoice details, buyer and charges\n  2. Items (%zu)\n  0. Back\n", invoice->items.count);
        int choice;
        if (!ask_number("Choice: ", 0, 2, 0, &choice) || choice == 0) return;
        if (choice == 1) {
            edit_record(app, bill, &INVOICE_FIELDS, invoice, title);
        } else {
            edit_list(app, bill, &ITEM_LIST, &invoice->items);
        }
        if (input_ended()) return;
    }
}

static const ListKind INVOICE_LIST = {
    "Invoices", "invoice", &INVOICE_FIELDS, LIST_OPS(invoice_list), init_invoice, describe_invoice, after_add_invoice,
    open_invoice,
};
static const ListKind CONTAINER_LIST = {
    "Containers", "container", &CONTAINER_FIELDS, LIST_OPS(container_list), NULL, describe_container, NULL, NULL,
};
static const ListKind PACKING_LIST = {
    "Packing ranges", "packing range", &PACKING_FIELDS, LIST_OPS(packing_list), NULL, describe_packing, NULL, NULL,
};
static const ListKind DOCUMENT_LIST = {
    "Supporting documents", "document", &DOCUMENT_FIELDS, LIST_OPS(document_list), init_document, describe_document,
    NULL, NULL,
};
static const ListKind LICENCE_LIST = {
    "Licences", "licence", &LICENCE_FIELDS, LIST_OPS(licence_list), NULL, describe_licence, NULL, NULL,
};

/* ---- One bill -------------------------------------------------------------------------------------------------- */

static void export_flat_file(Bill *bill)
{
    IssueList issues = {0};
    validate_bill(bill, &issues);
    size_t errors = issues.errors;
    issue_list_free(&issues);
    if (errors) {
        bool go_on;
        char question[96];
        snprintf(question, sizeof question, "  This bill has %zu error%s. Export anyway? (y/N): ", errors,
                 errors == 1 ? "" : "s");
        if (!ask_yes_no(question, false, &go_on) || !go_on) return;
    }

    char name[64], prompt[128], path[260];
    flatfile_name(bill, name, sizeof name);
    snprintf(prompt, sizeof prompt, "  Save as [%s]: ", name);
    if (!ask_line(prompt, path, sizeof path)) return;
    if (!*path) text_copy(path, sizeof path, name);

    FILE *out = fopen(path, "wb");
    if (!out) {
        printf("  Cannot write %s: %s\n", path, strerror(errno));
        return;
    }
    bool ok = flatfile_write(bill, out);
    if (fclose(out) != 0) ok = false;
    printf(ok ? "  Wrote %s\n" : "  Writing %s failed\n", path);
}

/* Returns false when the bill was deleted. */
static bool bill_menu(App *app, int id)
{
    for (;;) {
        Bill *bill = store_find(&app->store, id);
        if (!bill) return false;
        view_bill(bill);
        printf("\n  1. General details     2. Invoices and items (%zu)   3. Containers (%zu)\n"
               "  4. Packing ranges (%zu)  5. Documents (%zu)             6. Licences (%zu)\n"
               "  7. Export flat file     8. Delete this bill           0. Back\n",
               bill->invoices.count, bill->containers.count, bill->packing.count, bill->documents.count,
               bill->licences.count);
        int choice;
        if (!ask_number("Choice: ", 0, 8, 0, &choice) || choice == 0) return true;

        switch (choice) {
        case 1: edit_record(app, bill, &BILL_FIELDS, bill, "General details"); break;
        case 2: edit_list(app, bill, &INVOICE_LIST, &bill->invoices); break;
        case 3: edit_list(app, bill, &CONTAINER_LIST, &bill->containers); break;
        case 4: edit_list(app, bill, &PACKING_LIST, &bill->packing); break;
        case 5: edit_list(app, bill, &DOCUMENT_LIST, &bill->documents); break;
        case 6: edit_list(app, bill, &LICENCE_LIST, &bill->licences); break;
        case 7: export_flat_file(bill); break;
        case 8: {
            bool sure;
            char question[80];
            snprintf(question, sizeof question, "  Delete bill %d for good? (y/N): ", id);
            if (ask_yes_no(question, false, &sure) && sure) {
                store_delete(&app->store, id);
                app_save(app);
                printf("  Bill %d deleted.\n", id);
                return false;
            }
            break;
        }
        }
        if (input_ended()) return true;
    }
}

static void new_bill(App *app)
{
    Bill *bill = store_add(&app->store);
    if (!bill) {
        puts("  Out of memory.");
        return;
    }
    int id = bill->id;
    printf("\n  New bill %d. Enter keeps the value in brackets; you can change everything later.\n", id);
    bool completed = fill_required(bill, &BILL_FIELDS, bill, (const char *const[]){"job_number", NULL});
    if (completed) {
        puts("\n  First invoice:");
        Invoice *invoice = invoice_list_push(&bill->invoices);
        if (invoice) {
            invoice_init(invoice);
            completed = fill_required(bill, &INVOICE_FIELDS, invoice, NULL) && after_add_invoice(app, bill, invoice);
        }
    }
    clear_stale_branch(bill->exporter_id, PARTY_EXPORTER, &bill->exporter_branch_id, "exporter");
    clear_stale_branch(bill->consignee_id, PARTY_BUSINESS, &bill->consignee_branch_id, "consignee");
    commit(app, bill);
    if (completed) bill_menu(app, id);
}

/* ---- Main menu ------------------------------------------------------------------------------------------------- */

void run_menus(App *app)
{
    for (;;) {
        print_heading("Shipping bills");
        printf("  %zu bill%s in %s\n\n", app->store.count, app->store.count == 1 ? "" : "s", app->db_path);
        puts("  1. List all bills\n  2. Search bills\n  3. Open a bill\n  4. New bill\n  5. Reference data\n  0. Quit");
        int choice;
        if (!ask_number("Choice: ", 0, 5, -1, &choice) || choice == 0) return;

        char query[64];
        int id;
        switch (choice) {
        case 1: view_bill_table(&app->store, ""); break;
        case 2:
            if (ask_line("Search for (job, invoice, party, port): ", query, sizeof query)) {
                view_bill_table(&app->store, query);
            }
            break;
        case 3:
            view_bill_table(&app->store, "");
            if (ask_number("Bill id (Enter = back): ", 0, 999999999, 0, &id) && id != 0) {
                if (store_find(&app->store, id)) {
                    bill_menu(app, id);
                } else {
                    printf("  No bill %d.\n", id);
                }
            }
            break;
        case 4: new_bill(app); break;
        case 5:
            view_reference();
            pause_for_enter();
            break;
        default: break;
        }
        if (input_ended()) return;
    }
}
