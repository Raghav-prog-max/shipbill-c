#include "api.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shipbill/flatfile.h"
#include "shipbill/rules.h"
#include "shipbill/text.h"
#include "shipbill/validate.h"

#define MAX_LIST_ROWS 500

/* ---- Responses ------------------------------------------------------------------------------------------------- */

static void reply_json(HttpResponse *response, int status)
{
    response->status = status;
    response->content_type = "application/json";
}

static void reply_error(HttpResponse *response, int status, const char *message)
{
    buf_free(&response->body);
    reply_json(response, status);
    buf_puts(&response->body, "{\"error\":");
    json_string(&response->body, message);
    buf_puts(&response->body, "}");
}

/* ---- Reference data -------------------------------------------------------------------------------------------- */

typedef struct {
    const char *id;
    const CodeList *list;
} NamedList;

static const NamedList code_lists[] = {
    {"currencies", &CURRENCIES},        {"contractTypes", &CONTRACT_TYPES},  {"sealTypes", &SEAL_TYPES},
    {"cargoTypes", &CARGO_TYPES},       {"weightUnits", &WEIGHT_UNITS},      {"quantityUnits", &QUANTITY_UNITS},
    {"igstStatuses", &IGST_STATUSES},   {"containerSizes", &CONTAINER_SIZES}, {"documentTypes", &DOCUMENT_TYPES},
    {"schemes", &SCHEMES},              {"loadingPorts", &LOADING_PORTS},    {"destinationPorts", &DESTINATION_PORTS},
};

static const char *list_id(const CodeList *list)
{
    for (size_t i = 0; i < sizeof code_lists / sizeof code_lists[0]; i++) {
        if (code_lists[i].list == list) return code_lists[i].id;
    }
    return NULL;
}

static const char *type_name(FieldType type)
{
    switch (type) {
    case FT_TEXT: return "text";
    case FT_CODE: return "code";
    case FT_DATE: return "date";
    case FT_INT: return "id";
    case FT_BOOL: return "bool";
    case FT_DEC: return "number";
    }
    return "text";
}

static const char *ref_name(RefKind ref)
{
    switch (ref) {
    case REF_EXPORTER: return "exporter";
    case REF_EXPORTER_BRANCH: return "exporterBranch";
    case REF_CONSIGNEE: return "consignee";
    case REF_CONSIGNEE_BRANCH: return "consigneeBranch";
    case REF_BUYER: return "buyer";
    case REF_BUYER_BRANCH: return "buyerBranch";
    case REF_NONE: return NULL;
    }
    return NULL;
}

static void write_field_set(Buf *out, const FieldSet *set)
{
    json_key(out, set->name);
    buf_puts(out, "[");
    bool first = true;
    for (size_t i = 0; i < set->count; i++) {
        const FieldDesc *f = &set->fields[i];
        if (f->flags & F_INTERNAL) continue;
        if (!first) buf_puts(out, ",");
        first = false;
        buf_puts(out, "{");
        json_key(out, "key");
        json_string(out, f->key);
        buf_puts(out, ",");
        json_key(out, "label");
        json_string(out, f->label);
        buf_puts(out, ",");
        json_key(out, "type");
        json_string(out, type_name(f->type));
        buf_printf(out, ",\"required\":%s,\"whole\":%s,\"maxLength\":%zu", (f->flags & F_REQUIRED) ? "true" : "false",
                   (f->flags & F_WHOLE) ? "true" : "false", f->type == FT_TEXT || f->type == FT_CODE ? f->size - 1 : 0);
        const char *codes = f->codes ? list_id(f->codes) : NULL;
        if (codes) {
            buf_puts(out, ",");
            json_key(out, "codes");
            json_string(out, codes);
        }
        if (ref_name(f->ref)) {
            buf_puts(out, ",");
            json_key(out, "ref");
            json_string(out, ref_name(f->ref));
        }
        buf_puts(out, "}");
    }
    buf_puts(out, "]");
}

static void write_parties(Buf *out, PartyKind kind)
{
    size_t count;
    const PartyRef *parties = party_list(kind, &count);
    buf_puts(out, "[");
    for (size_t i = 0; i < count; i++) {
        const PartyRef *p = &parties[i];
        buf_printf(out, "%s{\"id\":%d,\"name\":", i ? "," : "", p->id);
        json_string(out, p->name);
        buf_printf(out, ",\"consignee\":%s,\"buyer\":%s,\"branches\":[", (p->roles & ROLE_CONSIGNEE) ? "true" : "false",
                   (p->roles & ROLE_BUYER) ? "true" : "false");
        for (size_t j = 0; j < p->branch_count; j++) {
            const BranchRef *b = &p->branches[j];
            buf_printf(out, "%s{\"id\":%d,\"name\":", j ? "," : "", b->id);
            json_string(out, b->name);
            buf_puts(out, ",\"city\":");
            json_string(out, b->city);
            buf_puts(out, ",\"country\":");
            json_string(out, b->country);
            buf_puts(out, "}");
        }
        buf_puts(out, "]}");
    }
    buf_puts(out, "]");
}

static void get_reference(HttpResponse *response)
{
    Buf *out = &response->body;
    buf_puts(out, "{\"fields\":{");
    const FieldSet *sets[] = {&BILL_FIELDS,     &INVOICE_FIELDS,  &ITEM_FIELDS,   &CONTAINER_FIELDS,
                              &PACKING_FIELDS,  &DOCUMENT_FIELDS, &LICENCE_FIELDS};
    for (size_t i = 0; i < sizeof sets / sizeof sets[0]; i++) {
        if (i) buf_puts(out, ",");
        write_field_set(out, sets[i]);
    }
    buf_puts(out, "},\"codes\":{");
    for (size_t i = 0; i < sizeof code_lists / sizeof code_lists[0]; i++) {
        const CodeList *list = code_lists[i].list;
        buf_printf(out, "%s", i ? "," : "");
        json_key(out, code_lists[i].id);
        buf_puts(out, "[");
        for (size_t j = 0; j < list->count; j++) {
            buf_puts(out, j ? ",{\"code\":" : "{\"code\":");
            json_string(out, list->items[j].code);
            buf_puts(out, ",\"label\":");
            json_string(out, list->items[j].label);
            buf_puts(out, "}");
        }
        buf_puts(out, "]");
    }
    buf_puts(out, "},\"parties\":{\"exporter\":");
    write_parties(out, PARTY_EXPORTER);
    buf_puts(out, ",\"business\":");
    write_parties(out, PARTY_BUSINESS);
    buf_puts(out, "}}");
    reply_json(response, 200);
}

/* ---- Bills to JSON --------------------------------------------------------------------------------------------- */

static void write_money(Buf *out, const char *key, bool ok, Dec value)
{
    char text[48] = "";
    if (ok) dec_format(value, 2, true, text, sizeof text);
    buf_puts(out, ",");
    json_key(out, key);
    json_string(out, ok ? text : "too large");
}

/* The record's editable fields; strings for everything except booleans. Opens the object but does not close it. */
static void write_record(Buf *out, const FieldSet *set, const void *record)
{
    buf_puts(out, "{");
    bool first = true;
    for (size_t i = 0; i < set->count; i++) {
        const FieldDesc *f = &set->fields[i];
        if (f->flags & F_INTERNAL) continue;
        if (!first) buf_puts(out, ",");
        first = false;
        json_key(out, f->key);
        if (f->type == FT_BOOL) {
            buf_puts(out, *(const bool *)((const char *)record + f->offset) ? "true" : "false");
        } else {
            char value[LONG_SIZE * 2];
            field_get(f, record, value, sizeof value);
            json_string(out, value);
        }
    }
}

#define WRITE_LIST(out, key, set, list)                                                                              \
    do {                                                                                                             \
        buf_puts(out, ",\"" key "\":[");                                                                             \
        for (size_t i_ = 0; i_ < (list).count; i_++) {                                                               \
            if (i_) buf_puts(out, ",");                                                                              \
            write_record(out, set, &(list).items[i_]);                                                               \
            buf_puts(out, "}");                                                                                      \
        }                                                                                                            \
        buf_puts(out, "]");                                                                                          \
    } while (0)

static void write_bill(Buf *out, const Bill *bill)
{
    write_record(out, &BILL_FIELDS, bill);
    buf_printf(out, ",\"id\":%d,\"created\":", bill->id);
    json_string(out, bill->created);
    buf_puts(out, ",\"updated\":");
    json_string(out, bill->updated);

    buf_puts(out, ",\"invoices\":[");
    for (size_t i = 0; i < bill->invoices.count; i++) {
        const Invoice *invoice = &bill->invoices.items[i];
        if (i) buf_puts(out, ",");
        write_record(out, &INVOICE_FIELDS, invoice);
        buf_puts(out, ",\"items\":[");
        for (size_t j = 0; j < invoice->items.count; j++) {
            const Item *item = &invoice->items.items[j];
            if (j) buf_puts(out, ",");
            write_record(out, &ITEM_FIELDS, item);
            Dec line;
            bool ok = item_line_total(item, &line);
            write_money(out, "_lineTotal", ok, line);
            buf_puts(out, "}");
        }
        buf_puts(out, "]");
        Dec total;
        bool ok = invoice_total(invoice, &total);
        write_money(out, "_total", ok, total);
        buf_puts(out, "}");
    }
    buf_puts(out, "]");
    WRITE_LIST(out, "containers", &CONTAINER_FIELDS, bill->containers);
    WRITE_LIST(out, "packing", &PACKING_FIELDS, bill->packing);
    WRITE_LIST(out, "documents", &DOCUMENT_FIELDS, bill->documents);
    WRITE_LIST(out, "licences", &LICENCE_FIELDS, bill->licences);
    buf_puts(out, "}");
}

static void write_issues(Buf *out, const IssueList *issues)
{
    buf_printf(out, "\"errors\":%zu,\"warnings\":%zu,\"issues\":[", issues->errors, issues->warnings);
    for (size_t i = 0; i < issues->count; i++) {
        const Issue *issue = &issues->items[i];
        buf_printf(out, "%s{\"level\":\"%s\",\"where\":", i ? "," : "", issue->level == ISSUE_ERROR ? "error" : "warning");
        json_string(out, issue->where);
        buf_puts(out, ",\"message\":");
        json_string(out, issue->message);
        buf_puts(out, "}");
    }
    buf_puts(out, "]");
}

/* {"bill": ..., "totals": "USD 1.00", "errors": n, "warnings": n, "issues": [...]} */
static void reply_bill(HttpResponse *response, const Bill *bill, int status)
{
    Buf *out = &response->body;
    buf_puts(out, "{\"bill\":");
    write_bill(out, bill);
    char totals[160];
    bill_totals_text(bill, totals, sizeof totals);
    buf_puts(out, ",\"totals\":");
    json_string(out, totals);
    buf_puts(out, ",");
    IssueList issues = {0};
    validate_bill(bill, &issues);
    write_issues(out, &issues);
    issue_list_free(&issues);
    buf_puts(out, "}");
    reply_json(response, status);
}

static const char *party_name(PartyKind kind, int id)
{
    const PartyRef *party = party_find(kind, id);
    return party ? party->name : "";
}

static void list_bills(const WebApp *app, const HttpRequest *request, HttpResponse *response)
{
    char query[128] = "";
    http_query_param(request, "q", query, sizeof query);
    Buf *out = &response->body;
    buf_puts(out, "{\"bills\":[");
    bool first = true;
    /* Newest first: bills are stored in creation order. */
    for (size_t k = app->store.count; k-- > 0;) {
        const Bill *bill = &app->store.items[k];
        if (!bill_matches(bill, query)) continue;
        if (!first) buf_puts(out, ",");
        first = false;
        char totals[160];
        bill_totals_text(bill, totals, sizeof totals);
        IssueList issues = {0};
        validate_bill(bill, &issues);
        buf_printf(out, "{\"id\":%d,\"jobNumber\":", bill->id);
        json_string(out, bill->job_number);
        buf_puts(out, ",\"jobDate\":");
        json_string(out, bill->job_date);
        buf_puts(out, ",\"exporter\":");
        json_string(out, party_name(PARTY_EXPORTER, bill->exporter_id));
        buf_puts(out, ",\"consignee\":");
        json_string(out, party_name(PARTY_BUSINESS, bill->consignee_id));
        buf_puts(out, ",\"loadingPort\":");
        json_string(out, bill->loading_port);
        buf_puts(out, ",\"destinationPort\":");
        json_string(out, bill->destination_port);
        buf_puts(out, ",\"totals\":");
        json_string(out, totals);
        buf_printf(out, ",\"errors\":%zu,\"warnings\":%zu}", issues.errors, issues.warnings);
        issue_list_free(&issues);
    }
    buf_puts(out, "]}");
    reply_json(response, 200);
}

/* ---- JSON to bills --------------------------------------------------------------------------------------------- */

typedef struct {
    Buf errors; /* JSON array body: {"path":..., "message":...},... */
    size_t count;
} FieldErrors;

static void add_error(FieldErrors *e, const char *path, const char *message)
{
    if (e->count >= 100) return;
    buf_printf(&e->errors, "%s{\"path\":", e->count ? "," : "");
    json_string(&e->errors, path);
    buf_puts(&e->errors, ",\"message\":");
    json_string(&e->errors, message);
    buf_puts(&e->errors, "}");
    e->count++;
}

/* Fills one record from a JSON object through the field table. `path` is like "invoices.0". */
static void read_record(const FieldSet *set, void *record, const JsonValue *object, const char *path, FieldErrors *e)
{
    if (!object || object->type != JSON_OBJECT) {
        add_error(e, path, "Expected an object");
        return;
    }
    for (size_t i = 0; i < set->count; i++) {
        const FieldDesc *f = &set->fields[i];
        if (f->flags & F_INTERNAL) continue;
        const JsonValue *value = json_get(object, f->key);
        if (!value) continue; /* absent: stays blank */
        const char *text;
        switch (value->type) {
        case JSON_STRING:
        case JSON_NUMBER: text = value->text; break;
        case JSON_BOOL: text = value->boolean ? "yes" : "no"; break;
        case JSON_NULL: text = ""; break;
        default: text = NULL;
        }
        char where[128], error[96];
        snprintf(where, sizeof where, "%s%s%s", path, *path ? "." : "", f->key);
        if (!text) {
            add_error(e, where, "Expected text");
        } else if (!field_set(f, record, text, error, sizeof error)) {
            add_error(e, where, error);
        }
    }
}

/* Reads a JSON array of records into a list, using the list's push function. */
#define READ_LIST(json_parent, key, list, push, init, set, e)                                                        \
    do {                                                                                                             \
        const JsonValue *array_ = json_get(json_parent, key);                                                        \
        if (array_ && array_->type != JSON_ARRAY) add_error(e, key, "Expected a list");                              \
        for (size_t i_ = 0; array_ && array_->type == JSON_ARRAY && i_ < array_->count; i_++) {                      \
            char path_[64];                                                                                          \
            snprintf(path_, sizeof path_, "%s.%zu", key, i_);                                                        \
            if (i_ >= MAX_LIST_ROWS) {                                                                               \
                add_error(e, key, "Too many rows");                                                                  \
                break;                                                                                               \
            }                                                                                                        \
            void *row_ = push(list);                                                                                 \
            if (!row_) {                                                                                             \
                add_error(e, path_, "Out of memory");                                                                \
                break;                                                                                               \
            }                                                                                                        \
            init;                                                                                                    \
            read_record(set, row_, array_->items[i_], path_, e);                                                     \
        }                                                                                                            \
    } while (0)

static void read_bill(Bill *bill, const JsonValue *json, FieldErrors *e)
{
    read_record(&BILL_FIELDS, bill, json, "", e);

    const JsonValue *invoices = json_get(json, "invoices");
    if (invoices && invoices->type != JSON_ARRAY) add_error(e, "invoices", "Expected a list");
    for (size_t i = 0; invoices && invoices->type == JSON_ARRAY && i < invoices->count && i < MAX_LIST_ROWS; i++) {
        char path[64];
        snprintf(path, sizeof path, "invoices.%zu", i);
        Invoice *invoice = invoice_list_push(&bill->invoices);
        if (!invoice) {
            add_error(e, path, "Out of memory");
            return;
        }
        read_record(&INVOICE_FIELDS, invoice, invoices->items[i], path, e);

        const JsonValue *items = json_get(invoices->items[i], "items");
        for (size_t j = 0; items && items->type == JSON_ARRAY && j < items->count && j < MAX_LIST_ROWS; j++) {
            char item_path[96];
            snprintf(item_path, sizeof item_path, "%s.items.%zu", path, j);
            Item *item = item_list_push(&invoice->items);
            if (!item) {
                add_error(e, item_path, "Out of memory");
                return;
            }
            read_record(&ITEM_FIELDS, item, items->items[j], item_path, e);
        }
    }
    READ_LIST(json, "containers", &bill->containers, container_list_push, (void)0, &CONTAINER_FIELDS, e);
    READ_LIST(json, "packing", &bill->packing, packing_list_push, (void)0, &PACKING_FIELDS, e);
    READ_LIST(json, "documents", &bill->documents, document_list_push, (void)0, &DOCUMENT_FIELDS, e);
    READ_LIST(json, "licences", &bill->licences, licence_list_push, (void)0, &LICENCE_FIELDS, e);
}

static bool save(WebApp *app, HttpResponse *response)
{
    char error[256];
    if (store_save(&app->store, app->db_path, error, sizeof error)) return true;
    reply_error(response, 500, error);
    return false;
}

static void put_bill(WebApp *app, Bill *bill, const HttpRequest *request, HttpResponse *response)
{
    char error[160];
    JsonValue *json = json_parse(request->body.data, request->body.len, error, sizeof error);
    if (!json) {
        reply_error(response, 400, error);
        return;
    }
    if (json->type != JSON_OBJECT) {
        json_free(json);
        reply_error(response, 400, "Expected a bill object");
        return;
    }

    /* Build the new version separately, so a rejected edit leaves the stored bill untouched. */
    Bill next;
    memset(&next, 0, sizeof next);
    FieldErrors errors = {{0}, 0};
    read_bill(&next, json, &errors);
    json_free(json);

    if (errors.count) {
        bill_free(&next);
        Buf *out = &response->body;
        buf_puts(out, "{\"error\":\"Some values could not be read\",\"fields\":[");
        buf_append(out, errors.errors.data ? errors.errors.data : "", errors.errors.len);
        buf_puts(out, "]}");
        buf_free(&errors.errors);
        reply_json(response, 422);
        return;
    }
    buf_free(&errors.errors);

    next.id = bill->id;
    text_copy(next.created, sizeof next.created, bill->created);
    bill_free(bill);
    *bill = next;
    store_touch(bill);
    if (save(app, response)) reply_bill(response, bill, 200);
}

static void get_flat_file(const Bill *bill, HttpResponse *response)
{
    char name[64];
    flatfile_name(bill, name, sizeof name);
    FILE *temp = tmpfile();
    if (!temp) {
        reply_error(response, 500, "Cannot create a temporary file");
        return;
    }
    flatfile_write(bill, temp);
    long size = ftell(temp);
    rewind(temp);
    char chunk[4096];
    size_t n;
    while (size > 0 && (n = fread(chunk, 1, sizeof chunk, temp)) > 0) buf_append(&response->body, chunk, n);
    fclose(temp);
    response->status = 200;
    response->content_type = "text/plain; charset=utf-8";
    snprintf(response->extra_headers, sizeof response->extra_headers,
             "Content-Disposition: attachment; filename=\"%s\"\r\n", name);
}

/* ---- Static files ---------------------------------------------------------------------------------------------- */

static const char *content_type_for(const char *path)
{
    const char *dot = strrchr(path, '.');
    if (!dot) return NULL;
    if (strcmp(dot, ".html") == 0) return "text/html; charset=utf-8";
    if (strcmp(dot, ".js") == 0) return "text/javascript; charset=utf-8";
    if (strcmp(dot, ".css") == 0) return "text/css; charset=utf-8";
    if (strcmp(dot, ".svg") == 0) return "image/svg+xml";
    return NULL;
}

static void get_static(const WebApp *app, const HttpRequest *request, HttpResponse *response)
{
    const char *path = strcmp(request->path, "/") == 0 ? "/index.html" : request->path;
    /* Only plain names under the static folder: no parent directories, drive letters or backslashes. */
    if (strstr(path, "..") || strchr(path, '\\') || strchr(path, ':') || !content_type_for(path)) {
        reply_error(response, 404, "Not found");
        return;
    }
    char full[1024];
    snprintf(full, sizeof full, "%s%s", app->static_dir, path);
    FILE *in = fopen(full, "rb");
    if (!in) {
        reply_error(response, 404, "Not found");
        return;
    }
    char chunk[8192];
    size_t n;
    while ((n = fread(chunk, 1, sizeof chunk, in)) > 0) buf_append(&response->body, chunk, n);
    fclose(in);
    response->status = 200;
    response->content_type = content_type_for(path);
    text_copy(response->extra_headers, sizeof response->extra_headers,
              "Content-Security-Policy: default-src 'self'; style-src 'self' https://fonts.googleapis.com; "
              "font-src https://fonts.gstatic.com\r\n");
}

/* ---- Routing --------------------------------------------------------------------------------------------------- */

static bool is(const HttpRequest *request, const char *method)
{
    return strcmp(request->method, method) == 0;
}

void api_handle(const HttpRequest *request, HttpResponse *response, void *web_app)
{
    WebApp *app = web_app;
    const char *path = request->path;

    if (strncmp(path, "/api/", 5) != 0) {
        if (is(request, "GET")) {
            get_static(app, request, response);
        } else {
            reply_error(response, 405, "Method not allowed");
        }
        return;
    }

    if (strcmp(path, "/api/reference") == 0 && is(request, "GET")) {
        get_reference(response);
        return;
    }
    if (strcmp(path, "/api/bills") == 0) {
        if (is(request, "GET")) {
            list_bills(app, request, response);
        } else if (is(request, "POST")) {
            Bill *bill = store_add(&app->store);
            if (!bill) {
                reply_error(response, 500, "Out of memory");
            } else if (save(app, response)) {
                reply_bill(response, bill, 201);
            }
        } else {
            reply_error(response, 405, "Method not allowed");
        }
        return;
    }

    int id = 0;
    char rest[32] = "";
    if (sscanf(path, "/api/bills/%9d%31s", &id, rest) >= 1 && id > 0) {
        Bill *bill = store_find(&app->store, id);
        if (!bill) {
            reply_error(response, 404, "No such bill");
        } else if (rest[0] == '\0' && is(request, "GET")) {
            reply_bill(response, bill, 200);
        } else if (rest[0] == '\0' && is(request, "PUT")) {
            put_bill(app, bill, request, response);
        } else if (rest[0] == '\0' && is(request, "DELETE")) {
            store_delete(&app->store, id);
            if (save(app, response)) response->status = 204;
        } else if (strcmp(rest, "/flatfile") == 0 && is(request, "GET")) {
            get_flat_file(bill, response);
        } else {
            reply_error(response, 405, "Method not allowed");
        }
        return;
    }
    reply_error(response, 404, "Not found");
}
