#include "shipbill/validate.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shipbill/rules.h"
#include "shipbill/text.h"

/* ---- Collecting issues ----------------------------------------------------------------------------------------- */

typedef struct {
    IssueList *issues;
    char where[64]; /* prefix for the record being checked: "Invoice 2 > Item 1" */
} Checker;

static void report(Checker *c, IssueLevel level, const char *field, const char *format, ...)
{
    IssueList *list = c->issues;
    if (list->count == list->cap) {
        size_t cap = list->cap ? list->cap * 2 : 8;
        Issue *grown = realloc(list->items, cap * sizeof *grown);
        if (!grown) return; /* out of memory: drop the issue rather than crash; counts stay consistent */
        list->items = grown;
        list->cap = cap;
    }
    Issue *issue = &list->items[list->count++];
    issue->level = level;
    if (field && *c->where) {
        /* Over-long paths are cut short; the message still says what is wrong. */
        if (snprintf(issue->where, sizeof issue->where, "%s > %s", c->where, field) < 0) issue->where[0] = '\0';
    } else {
        text_copy(issue->where, sizeof issue->where, field ? field : c->where);
    }
    va_list args;
    va_start(args, format);
    vsnprintf(issue->message, sizeof issue->message, format, args);
    va_end(args);
    if (level == ISSUE_ERROR) {
        list->errors++;
    } else {
        list->warnings++;
    }
}

#define ERROR(c, field, ...) report(c, ISSUE_ERROR, field, __VA_ARGS__)
#define WARNING(c, field, ...) report(c, ISSUE_WARNING, field, __VA_ARGS__)

static void enter(Checker *c, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vsnprintf(c->where, sizeof c->where, format, args);
    va_end(args);
}

void issue_list_free(IssueList *issues)
{
    free(issues->items);
    memset(issues, 0, sizeof *issues);
}

/* ---- Rules every field table carries --------------------------------------------------------------------------- */

static const OptDec *dec_at(const void *record, const FieldDesc *field)
{
    return (const OptDec *)((const char *)record + field->offset);
}

static const char *text_at(const void *record, const FieldDesc *field)
{
    return (const char *)record + field->offset;
}

static void check_fields(Checker *c, const FieldSet *set, const void *record)
{
    for (size_t i = 0; i < set->count; i++) {
        const FieldDesc *f = &set->fields[i];
        if (f->flags & F_INTERNAL) continue;
        if (!field_is_set(f, record)) {
            if (f->flags & F_REQUIRED) ERROR(c, f->label, "Required");
            continue;
        }
        if (f->codes && !code_find(f->codes, text_at(record, f))) {
            ERROR(c, f->label, "'%s' is not a known %s", text_at(record, f), f->codes->name);
        }
        /* Parsing enforces these on entry; re-checked here so a hand-edited database cannot slip past. */
        if (f->type == FT_DEC) {
            const OptDec *n = dec_at(record, f);
            if ((f->flags & (F_NONNEG | F_POSITIVE)) && n->value < 0) ERROR(c, f->label, "Cannot be negative");
            if ((f->flags & F_POSITIVE) && n->value == 0) ERROR(c, f->label, "Enter a number above zero");
            if ((f->flags & F_WHOLE) && !dec_is_whole(n->value)) ERROR(c, f->label, "Use a whole number");
        }
    }
}

/* ---- Parties --------------------------------------------------------------------------------------------------- */

static void check_party(Checker *c, PartyKind kind, unsigned role, int party_id, int branch_id, const char *party_label,
                        const char *branch_label)
{
    if (party_id == 0) return; /* "Required" is reported by check_fields when the field demands it */
    const PartyRef *party = party_find(kind, party_id);
    if (!party) {
        ERROR(c, party_label, "No party with id %d", party_id);
        return;
    }
    if (role && !(party->roles & role)) {
        ERROR(c, party_label, "%s is not set up as a %s", party->name,
              role == ROLE_CONSIGNEE ? "consignee" : role == ROLE_BUYER ? "buyer" : "third party");
    }
    if (branch_id != 0 && !branch_find(party, branch_id)) {
        ERROR(c, branch_label, "Branch %d does not belong to %s", branch_id, party->name);
    }
}

/* ---- Bill-level rules ------------------------------------------------------------------------------------------ */

static void check_header(Checker *c, const Bill *bill)
{
    enter(c, "%s", "");
    check_fields(c, &BILL_FIELDS, bill);

    check_party(c, PARTY_EXPORTER, 0, bill->exporter_id, bill->exporter_branch_id, "Exporter", "Exporter branch");
    check_party(c, PARTY_BUSINESS, ROLE_CONSIGNEE, bill->consignee_id, bill->consignee_branch_id, "Consignee",
                "Consignee branch");

    if (*bill->discharge_port && strcmp(bill->discharge_port, bill->destination_port) == 0) {
        WARNING(c, "Port of discharge", "Same as the final destination; leave it blank");
    }

    /* An RBI waiver is identified by its number and date together. */
    bool has_number = !text_is_blank(bill->rbi_waiver_number);
    bool has_date = !text_is_blank(bill->rbi_waiver_date);
    if (has_number && !has_date) ERROR(c, "RBI waiver date", "Enter the date of this waiver");
    if (has_date && !has_number) ERROR(c, "RBI waiver number", "Enter the waiver number for this date");

    /* Net weight excludes packaging, so it cannot exceed gross weight. */
    if (bill->gross_weight.set && bill->net_weight.set && bill->net_weight.value > bill->gross_weight.value) {
        ERROR(c, "Net weight", "Cannot be more than the gross weight");
    }

    if (bill->containers.count > 0 && bill->container_count.set &&
        bill->container_count.value != dec_from_int((long long)bill->containers.count)) {
        WARNING(c, "Number of containers", "Ignored: %zu container(s) are listed, and the list wins",
                bill->containers.count);
    }
    bool containerised = strcmp(bill->cargo_type, "C") == 0 || strcmp(bill->cargo_type, "CP") == 0;
    if (containerised && container_count(bill) == 0) {
        WARNING(c, "Containers", "Cargo is containerised but no containers are given");
    }
}

/* ---- Invoices and items ---------------------------------------------------------------------------------------- */

static const char *const charge_titles[CHARGE_COUNT] = {"Freight", "Insurance", "Commission", "Discount",
                                                        "Other deductions"};

static void check_item(Checker *c, const Item *item)
{
    check_fields(c, &ITEM_FIELDS, item);

    /* Indian ITC(HS) codes have 8 digits. */
    if (*item->ritc_code && (strlen(item->ritc_code) != 8 || !text_is_digits(item->ritc_code))) {
        ERROR(c, "ITC(HS) code", "Enter the 8-digit ITC(HS) code");
    }

    Dec line;
    if (!item_line_total(item, &line)) ERROR(c, "Item total", "Quantity x unit price is too large");

    if (item_needs_igst_details(item)) {
        if (!item->taxable_value.set) ERROR(c, "Taxable value", "Required when IGST is paid");
        if (!item->igst_amount.set) ERROR(c, "IGST amount", "Required when IGST is paid");
    } else {
        if (item->taxable_value.set) ERROR(c, "Taxable value", "Only applies when IGST is paid (status P)");
        if (item->igst_amount.set) ERROR(c, "IGST amount", "Only applies when IGST is paid (status P)");
    }
}

static void check_invoice(Checker *c, const Bill *bill, size_t index)
{
    const Invoice *invoice = &bill->invoices.items[index];
    enter(c, "Invoice %zu", index + 1);
    check_fields(c, &INVOICE_FIELDS, invoice);

    for (size_t j = 0; j < index; j++) {
        if (*invoice->number && text_equals_ci(invoice->number, bill->invoices.items[j].number)) {
            ERROR(c, "Invoice number", "'%s' is already used by invoice %zu", invoice->number, j + 1);
            break;
        }
    }

    if (!invoice->buyer_is_consignee) {
        if (invoice->buyer_id == 0) ERROR(c, "Buyer", "Choose the buyer, or mark the buyer as the consignee");
        if (invoice->buyer_branch_id == 0) ERROR(c, "Buyer branch", "Required");
        check_party(c, PARTY_BUSINESS, ROLE_BUYER, invoice->buyer_id, invoice->buyer_branch_id, "Buyer",
                    "Buyer branch");
    }

    /* A charge is a rate or an amount, never both. Rates are percentages. */
    for (int k = 0; k < CHARGE_COUNT; k++) {
        const Charge *charge = &invoice->charges[k];
        if (charge->rate.set && charge->amount.set) {
            ERROR(c, charge_titles[k], "Enter a rate or an amount, not both");
        }
        if (charge->rate.set && charge->rate.value > dec_from_int(100)) {
            ERROR(c, charge_titles[k], "A rate is a percentage, at most 100");
        }
    }

    if (invoice->items.count == 0) ERROR(c, "Items", "Add at least one item");

    for (size_t i = 0; i < invoice->items.count; i++) {
        enter(c, "Invoice %zu > Item %zu", index + 1, i + 1);
        check_item(c, &invoice->items.items[i]);
    }

    enter(c, "Invoice %zu", index + 1);
    Dec items_total;
    if (invoice->declared_total.set && invoice->items.count > 0 && invoice_items_total(invoice, &items_total) &&
        items_total != invoice->declared_total.value) {
        char declared[40], summed[40];
        dec_format(invoice->declared_total.value, 2, true, declared, sizeof declared);
        dec_format(items_total, 2, true, summed, sizeof summed);
        WARNING(c, "Invoice total", "Declared %s %s but the items add up to %s", invoice->currency, declared, summed);
    }
}

/* ---- Other sections -------------------------------------------------------------------------------------------- */

static void check_containers(Checker *c, const Bill *bill)
{
    for (size_t i = 0; i < bill->containers.count; i++) {
        const Container *container = &bill->containers.items[i];
        enter(c, "Container %zu", i + 1);
        check_fields(c, &CONTAINER_FIELDS, container);
        if (!*container->number) continue;

        if (!container_number_is_valid(container->number)) {
            int digit = container_check_digit(container->number);
            if (digit >= 0 && strlen(container->number) == 11) {
                ERROR(c, "Container number", "Check digit should be %d; the number may be mistyped", digit);
            } else {
                ERROR(c, "Container number", "Use 4 letters ending in U, J or Z, then 7 digits (e.g. MSKU4471025)");
            }
        }
        for (size_t j = 0; j < i; j++) {
            if (strcmp(container->number, bill->containers.items[j].number) == 0) {
                ERROR(c, "Container number", "Already listed as container %zu", j + 1);
                break;
            }
        }
    }
}

static void check_packing(Checker *c, const Bill *bill)
{
    long covered = 0;
    for (size_t i = 0; i < bill->packing.count; i++) {
        const PackingRange *range = &bill->packing.items[i];
        enter(c, "Packing range %zu", i + 1);
        check_fields(c, &PACKING_FIELDS, range);
        if (!range->from.set || !range->to.set) continue;

        /* Package numbers run upwards, and a package can only be in one range. */
        if (range->to.value < range->from.value) {
            ERROR(c, "Package to", "Cannot be lower than 'Package from'");
            continue;
        }
        covered += packing_range_size(range);
        for (size_t j = 0; j < i; j++) {
            const PackingRange *other = &bill->packing.items[j];
            if (other->from.set && other->to.set && other->to.value >= other->from.value &&
                range->from.value <= other->to.value && other->from.value <= range->to.value) {
                ERROR(c, NULL, "Overlaps packing range %zu", j + 1);
                break;
            }
        }
    }
    enter(c, "%s", "");
    if (covered > 0 && bill->total_packages.set && dec_from_int(covered) != bill->total_packages.value) {
        WARNING(c, "Total packages", "Packing ranges cover %ld package(s), but the total says %lld", covered,
                (long long)(bill->total_packages.value / DEC_SCALE));
    }
}

static void check_simple_list(Checker *c, const char *title, const FieldSet *set, const void *items, size_t count,
                              size_t size)
{
    for (size_t i = 0; i < count; i++) {
        enter(c, "%s %zu", title, i + 1);
        check_fields(c, set, (const char *)items + i * size);
    }
}

size_t validate_bill(const Bill *bill, IssueList *issues)
{
    Checker c = {issues, ""};
    size_t errors_before = issues->errors;

    check_header(&c, bill);

    if (bill->invoices.count == 0) {
        enter(&c, "%s", "");
        ERROR(&c, "Invoices", "Add at least one invoice");
    }
    for (size_t i = 0; i < bill->invoices.count; i++) check_invoice(&c, bill, i);

    check_containers(&c, bill);
    check_packing(&c, bill);
    check_simple_list(&c, "Document", &DOCUMENT_FIELDS, bill->documents.items, bill->documents.count,
                      sizeof(Document));
    check_simple_list(&c, "Licence", &LICENCE_FIELDS, bill->licences.items, bill->licences.count, sizeof(Licence));

    return issues->errors - errors_before;
}
