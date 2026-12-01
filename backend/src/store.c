#include "shipbill/store.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "shipbill/text.h"

/* ---- In-memory store ------------------------------------------------------------------------------------------- */

void store_init(BillStore *store)
{
    memset(store, 0, sizeof *store);
    store->next_id = STORE_FIRST_ID;
}

void store_free(BillStore *store)
{
    for (size_t i = 0; i < store->count; i++) bill_free(&store->items[i]);
    free(store->items);
    store_init(store);
}

static Bill *store_push(BillStore *store)
{
    if (store->count == store->cap) {
        size_t cap = store->cap ? store->cap * 2 : 8;
        Bill *grown = realloc(store->items, cap * sizeof *grown);
        if (!grown) return NULL;
        store->items = grown;
        store->cap = cap;
    }
    Bill *bill = &store->items[store->count++];
    memset(bill, 0, sizeof *bill);
    return bill;
}

void store_touch(Bill *bill)
{
    timestamp_now(bill->updated);
}

Bill *store_add(BillStore *store)
{
    Bill *bill = store_push(store);
    if (!bill) return NULL;
    bill_init(bill);
    bill->id = store->next_id++;
    timestamp_now(bill->created);
    text_copy(bill->updated, sizeof bill->updated, bill->created);
    return bill;
}

Bill *store_find(BillStore *store, int id)
{
    for (size_t i = 0; i < store->count; i++) {
        if (store->items[i].id == id) return &store->items[i];
    }
    return NULL;
}

bool store_delete(BillStore *store, int id)
{
    for (size_t i = 0; i < store->count; i++) {
        if (store->items[i].id != id) continue;
        bill_free(&store->items[i]);
        memmove(&store->items[i], &store->items[i + 1], (store->count - i - 1) * sizeof *store->items);
        store->count--;
        return true;
    }
    return false;
}

/* ---- Writing --------------------------------------------------------------------------------------------------- */

static void write_value(FILE *out, const char *value)
{
    for (; *value; value++) {
        switch (*value) {
        case '\\': fputs("\\\\", out); break;
        case '\n': fputs("\\n", out); break;
        case '\r': fputs("\\r", out); break;
        default: fputc(*value, out);
        }
    }
}

/* Writes "[section]" and every field that has a value. Booleans are always written. */
static void write_record(FILE *out, const FieldSet *set, const void *record)
{
    fprintf(out, "[%s]\n", set->name);
    for (size_t i = 0; i < set->count; i++) {
        const FieldDesc *f = &set->fields[i];
        if (!field_is_set(f, record)) continue;
        char value[LONG_SIZE * 2];
        field_get(f, record, value, sizeof value);
        fprintf(out, "%s=", f->key);
        write_value(out, value);
        fputc('\n', out);
    }
}

bool store_write(const BillStore *store, FILE *out)
{
    fprintf(out, "# shipbill database\nversion=%d\nnext_id=%d\n", STORE_FORMAT_VERSION, store->next_id);
    for (size_t b = 0; b < store->count; b++) {
        const Bill *bill = &store->items[b];
        fputc('\n', out);
        write_record(out, &BILL_FIELDS, bill);
        for (size_t i = 0; i < bill->invoices.count; i++) {
            const Invoice *invoice = &bill->invoices.items[i];
            write_record(out, &INVOICE_FIELDS, invoice);
            for (size_t j = 0; j < invoice->items.count; j++) write_record(out, &ITEM_FIELDS, &invoice->items.items[j]);
        }
        for (size_t i = 0; i < bill->containers.count; i++) {
            write_record(out, &CONTAINER_FIELDS, &bill->containers.items[i]);
        }
        for (size_t i = 0; i < bill->packing.count; i++) write_record(out, &PACKING_FIELDS, &bill->packing.items[i]);
        for (size_t i = 0; i < bill->documents.count; i++) {
            write_record(out, &DOCUMENT_FIELDS, &bill->documents.items[i]);
        }
        for (size_t i = 0; i < bill->licences.count; i++) write_record(out, &LICENCE_FIELDS, &bill->licences.items[i]);
    }
    return !ferror(out);
}

bool store_save(const BillStore *store, const char *path, char *error, size_t error_size)
{
    char temp[1024];
    if (snprintf(temp, sizeof temp, "%s.tmp", path) >= (int)sizeof temp) {
        text_copy(error, error_size, "Database path is too long");
        return false;
    }
    FILE *out = fopen(temp, "wb");
    if (!out) {
        snprintf(error, error_size, "Cannot write %s: %s", temp, strerror(errno));
        return false;
    }
    bool ok = store_write(store, out);
    if (fclose(out) != 0) ok = false;
    if (!ok) {
        remove(temp);
        snprintf(error, error_size, "Writing %s failed", temp);
        return false;
    }
    /* C's rename() will not replace an existing file on Windows, so the old file goes first. The window between the
       two calls is tiny, and the complete new data is already safe in the .tmp file if it is ever hit. */
    remove(path);
    if (rename(temp, path) != 0) {
        snprintf(error, error_size, "Cannot replace %s: %s (your data is in %s)", path, strerror(errno), temp);
        return false;
    }
    return true;
}

/* ---- Reading --------------------------------------------------------------------------------------------------- */

static bool unescape(char *value)
{
    char *out = value;
    for (const char *in = value; *in; in++) {
        if (*in != '\\') {
            *out++ = *in;
            continue;
        }
        in++;
        switch (*in) {
        case '\\': *out++ = '\\'; break;
        case 'n': *out++ = '\n'; break;
        case 'r': *out++ = '\r'; break;
        default: return false;
        }
    }
    *out = '\0';
    return true;
}

typedef struct {
    BillStore *store;
    const FieldSet *section; /* which record the key=value lines belong to */
    void *record;
    bool seen_version;
} Reader;

static Bill *current_bill(Reader *r)
{
    return r->store->count ? &r->store->items[r->store->count - 1] : NULL;
}

/* Opens a [section]: appends the record it names to its owner. */
static const char *open_section(Reader *r, const char *name)
{
    Bill *bill = current_bill(r);
    if (strcmp(name, "bill") == 0) {
        bill = store_push(r->store);
        if (!bill) return "Out of memory";
        r->section = &BILL_FIELDS;
        r->record = bill;
        return NULL;
    }
    if (!bill) return "A [bill] section must come first";

    if (strcmp(name, "item") == 0) {
        if (bill->invoices.count == 0) return "[item] must follow an [invoice]";
        r->section = &ITEM_FIELDS;
        r->record = item_list_push(&bill->invoices.items[bill->invoices.count - 1].items);
    } else if (strcmp(name, "invoice") == 0) {
        r->section = &INVOICE_FIELDS;
        r->record = invoice_list_push(&bill->invoices);
    } else if (strcmp(name, "container") == 0) {
        r->section = &CONTAINER_FIELDS;
        r->record = container_list_push(&bill->containers);
    } else if (strcmp(name, "packing") == 0) {
        r->section = &PACKING_FIELDS;
        r->record = packing_list_push(&bill->packing);
    } else if (strcmp(name, "document") == 0) {
        r->section = &DOCUMENT_FIELDS;
        r->record = document_list_push(&bill->documents);
    } else if (strcmp(name, "licence") == 0) {
        r->section = &LICENCE_FIELDS;
        r->record = licence_list_push(&bill->licences);
    } else {
        return "Unknown section";
    }
    return r->record ? NULL : "Out of memory";
}

static const char *read_setting(Reader *r, const char *key, const char *value)
{
    if (strcmp(key, "version") == 0) {
        if (atoi(value) != STORE_FORMAT_VERSION) return "Unsupported database version";
        r->seen_version = true;
        return NULL;
    }
    if (strcmp(key, "next_id") == 0) {
        if (!text_is_digits(value)) return "next_id must be a number";
        r->store->next_id = atoi(value);
        return NULL;
    }
    return "Unknown setting";
}

bool store_read(BillStore *store, FILE *in, char *error, size_t error_size)
{
    Reader r = {store, NULL, NULL, false};
    char line[LONG_SIZE * 4];
    char field_error[96];
    int number = 0;

    while (fgets(line, sizeof line, in)) {
        number++;
        size_t len = strlen(line);
        if (len == sizeof line - 1 && line[len - 1] != '\n' && !feof(in)) {
            snprintf(error, error_size, "Line %d: line is too long", number);
            return false;
        }
        line[strcspn(line, "\r\n")] = '\0';
        char *text = text_trim(line);
        if (*text == '\0' || *text == '#') continue;

        const char *problem = NULL;
        if (*text == '[') {
            char *close = strchr(text, ']');
            if (!close || close[1] != '\0') {
                problem = "Section names look like [bill]";
            } else {
                *close = '\0';
                problem = open_section(&r, text + 1);
            }
        } else {
            char *equals = strchr(text, '=');
            if (!equals) {
                problem = "Expected key=value";
            } else {
                *equals = '\0';
                char *key = text_trim(text);
                char *value = equals + 1;
                if (!unescape(value)) {
                    problem = "Bad escape sequence (use \\\\, \\n or \\r)";
                } else if (!r.section) {
                    problem = read_setting(&r, key, value);
                } else {
                    const FieldDesc *field = field_find(r.section, key);
                    if (!field) {
                        problem = "Unknown key";
                    } else if (!field_set(field, r.record, value, field_error, sizeof field_error)) {
                        problem = field_error;
                    }
                }
            }
        }
        if (problem) {
            snprintf(error, error_size, "Line %d: %s", number, problem);
            return false;
        }
    }
    if (ferror(in)) {
        text_copy(error, error_size, "Read error");
        return false;
    }
    if (!r.seen_version) {
        text_copy(error, error_size, "Not a shipbill database (no version line)");
        return false;
    }

    /* Ids must be unique, and new bills must never reuse one. */
    for (size_t i = 0; i < store->count; i++) {
        int id = store->items[i].id;
        if (id <= 0) {
            snprintf(error, error_size, "Bill %zu has no id", i + 1);
            return false;
        }
        for (size_t j = 0; j < i; j++) {
            if (store->items[j].id == id) {
                snprintf(error, error_size, "Bill id %d appears twice", id);
                return false;
            }
        }
        if (id >= store->next_id) store->next_id = id + 1;
    }
    return true;
}

bool store_load(BillStore *store, const char *path, bool *missing, char *error, size_t error_size)
{
    store_init(store);
    *missing = false;
    FILE *in = fopen(path, "rb");
    if (!in) {
        if (errno == ENOENT) {
            *missing = true;
            return true;
        }
        snprintf(error, error_size, "Cannot open %s: %s", path, strerror(errno));
        return false;
    }
    char problem[200];
    bool ok = store_read(store, in, problem, sizeof problem);
    fclose(in);
    if (!ok) {
        snprintf(error, error_size, "%s: %s", path, problem);
        store_free(store);
    }
    return ok;
}

/* ---- Search ---------------------------------------------------------------------------------------------------- */

static bool party_matches(PartyKind kind, int id, const char *query)
{
    const PartyRef *party = party_find(kind, id);
    return party && text_contains_ci(party->name, query);
}

bool bill_matches(const Bill *bill, const char *query)
{
    if (text_is_blank(query)) return true;
    char id[16];
    snprintf(id, sizeof id, "%d", bill->id);
    if (strcmp(id, query) == 0) return true;
    if (text_contains_ci(bill->job_number, query) || text_contains_ci(bill->loading_port, query) ||
        text_contains_ci(bill->destination_port, query) || party_matches(PARTY_EXPORTER, bill->exporter_id, query) ||
        party_matches(PARTY_BUSINESS, bill->consignee_id, query)) {
        return true;
    }
    for (size_t i = 0; i < bill->invoices.count; i++) {
        if (text_contains_ci(bill->invoices.items[i].number, query)) return true;
    }
    return false;
}
