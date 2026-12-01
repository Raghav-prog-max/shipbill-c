#include "shipbill/model.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shipbill/text.h"

/* ---- Growable arrays ------------------------------------------------------------------------------------------- */

/* Generates the functions DECLARE_LIST promises. `destroy` frees what one element owns. */
#define DEFINE_LIST(List, T, prefix, destroy)                                                                        \
    T *prefix##_push(List *list)                                                                                     \
    {                                                                                                                \
        if (list->count == list->cap) {                                                                              \
            size_t cap = list->cap ? list->cap * 2 : 4;                                                              \
            T *grown = realloc(list->items, cap * sizeof *grown);                                                    \
            if (!grown) return NULL;                                                                                 \
            list->items = grown;                                                                                     \
            list->cap = cap;                                                                                         \
        }                                                                                                            \
        T *slot = &list->items[list->count++];                                                                       \
        memset(slot, 0, sizeof *slot);                                                                               \
        return slot;                                                                                                 \
    }                                                                                                                \
    void prefix##_remove(List *list, size_t index)                                                                   \
    {                                                                                                                \
        if (index >= list->count) return;                                                                            \
        destroy(&list->items[index]);                                                                                \
        memmove(&list->items[index], &list->items[index + 1], (list->count - index - 1) * sizeof *list->items);     \
        list->count--;                                                                                               \
    }                                                                                                                \
    void prefix##_clear(List *list)                                                                                  \
    {                                                                                                                \
        for (size_t i = 0; i < list->count; i++) destroy(&list->items[i]);                                           \
        free(list->items);                                                                                           \
        list->items = NULL;                                                                                          \
        list->count = list->cap = 0;                                                                                 \
    }

static void owns_nothing(void *record)
{
    (void)record;
}

static void item_free(Item *item)
{
    owns_nothing(item);
}
static void container_free(Container *container)
{
    owns_nothing(container);
}
static void packing_free(PackingRange *range)
{
    owns_nothing(range);
}
static void document_free(Document *document)
{
    owns_nothing(document);
}
static void licence_free(Licence *licence)
{
    owns_nothing(licence);
}

DEFINE_LIST(ItemList, Item, item_list, item_free)
DEFINE_LIST(InvoiceList, Invoice, invoice_list, invoice_free)
DEFINE_LIST(ContainerList, Container, container_list, container_free)
DEFINE_LIST(PackingList, PackingRange, packing_list, packing_free)
DEFINE_LIST(DocumentList, Document, document_list, document_free)
DEFINE_LIST(LicenceList, Licence, licence_list, licence_free)

/* ---- Defaults and cleanup -------------------------------------------------------------------------------------- */

void bill_init(Bill *bill)
{
    memset(bill, 0, sizeof *bill);
    date_today(bill->job_date);
    text_copy(bill->cargo_type, sizeof bill->cargo_type, "P");
    text_copy(bill->weight_unit, sizeof bill->weight_unit, "KG");
}

void invoice_init(Invoice *invoice)
{
    memset(invoice, 0, sizeof *invoice);
    date_today(invoice->date);
    text_copy(invoice->currency, sizeof invoice->currency, "USD");
    text_copy(invoice->contract_type, sizeof invoice->contract_type, "FOB");
    invoice->buyer_is_consignee = true;
}

void item_init(Item *item)
{
    memset(item, 0, sizeof *item);
    text_copy(item->unit, sizeof item->unit, "PCS");
    text_copy(item->igst_status, sizeof item->igst_status, "LUT");
}

void document_init(Document *document)
{
    memset(document, 0, sizeof *document);
    date_today(document->issue_date);
}

void invoice_free(Invoice *invoice)
{
    item_list_clear(&invoice->items);
}

void bill_free(Bill *bill)
{
    invoice_list_clear(&bill->invoices);
    container_list_clear(&bill->containers);
    packing_list_clear(&bill->packing);
    document_list_clear(&bill->documents);
    licence_list_clear(&bill->licences);
    memset(bill, 0, sizeof *bill);
}

/* ---- Field tables ---------------------------------------------------------------------------------------------- */

#define MEMBER_SIZE(T, m) sizeof(((T *)0)->m)
#define FIELD(T, m, type, key, label, flags, codes, ref)                                                             \
    {key, label, type, offsetof(T, m), MEMBER_SIZE(T, m), flags, codes, ref}
#define TEXT(T, m, key, label, flags) FIELD(T, m, FT_TEXT, key, label, flags, NULL, REF_NONE)
#define CODE(T, m, key, label, flags, codes) FIELD(T, m, FT_CODE, key, label, flags, codes, REF_NONE)
#define DATE(T, m, key, label, flags) FIELD(T, m, FT_DATE, key, label, flags, NULL, REF_NONE)
#define NUM(T, m, key, label, flags) FIELD(T, m, FT_DEC, key, label, flags, NULL, REF_NONE)
#define ID(T, m, key, label, flags, ref) FIELD(T, m, FT_INT, key, label, flags, NULL, ref)
#define FIELD_SET(name, fields) {name, fields, sizeof(fields) / sizeof((fields)[0])}

static const FieldDesc bill_fields[] = {
    ID(Bill, id, "id", "Bill id", F_INTERNAL, REF_NONE),
    TEXT(Bill, created, "created", "Created", F_INTERNAL),
    TEXT(Bill, updated, "updated", "Updated", F_INTERNAL),
    TEXT(Bill, job_number, "job_number", "Job number", F_DIGITS),
    DATE(Bill, job_date, "job_date", "Job date", F_REQUIRED),
    ID(Bill, exporter_id, "exporter_id", "Exporter", F_REQUIRED, REF_EXPORTER),
    ID(Bill, exporter_branch_id, "exporter_branch_id", "Exporter branch", F_REQUIRED, REF_EXPORTER_BRANCH),
    ID(Bill, consignee_id, "consignee_id", "Consignee", F_REQUIRED, REF_CONSIGNEE),
    ID(Bill, consignee_branch_id, "consignee_branch_id", "Consignee branch", F_REQUIRED, REF_CONSIGNEE_BRANCH),
    CODE(Bill, loading_port, "loading_port", "Port of loading", F_REQUIRED, &LOADING_PORTS),
    CODE(Bill, destination_port, "destination_port", "Final destination port", F_REQUIRED, &DESTINATION_PORTS),
    CODE(Bill, discharge_port, "discharge_port", "Port of discharge (if different)", 0, &DESTINATION_PORTS),
    CODE(Bill, cargo_type, "cargo_type", "Nature of cargo", F_REQUIRED, &CARGO_TYPES),
    CODE(Bill, seal_type, "seal_type", "Seal type", 0, &SEAL_TYPES),
    NUM(Bill, container_count, "container_count", "Number of containers", F_WHOLE | F_NONNEG),
    NUM(Bill, gross_weight, "gross_weight", "Gross weight", F_NONNEG),
    NUM(Bill, net_weight, "net_weight", "Net weight", F_NONNEG),
    CODE(Bill, weight_unit, "weight_unit", "Weight unit", F_REQUIRED, &WEIGHT_UNITS),
    NUM(Bill, total_packages, "total_packages", "Total packages", F_WHOLE | F_NONNEG),
    TEXT(Bill, marks, "marks", "Marks and numbers", 0),
    TEXT(Bill, rbi_waiver_number, "rbi_waiver_number", "RBI waiver number", 0),
    DATE(Bill, rbi_waiver_date, "rbi_waiver_date", "RBI waiver date", 0),
};

/* Charges live in an array inside Invoice, so their offsets are computed per element. */
#define CHARGE_OFFSET(kind, m) (offsetof(Invoice, charges) + (kind) * sizeof(Charge) + offsetof(Charge, m))
#define CHARGE_FIELDS(kind, prefix, title)                                                                           \
    {prefix "_rate", title " rate (%)", FT_DEC, CHARGE_OFFSET(kind, rate), sizeof(OptDec), F_NONNEG, NULL,           \
     REF_NONE},                                                                                                      \
        {prefix "_amount", title " amount", FT_DEC, CHARGE_OFFSET(kind, amount), sizeof(OptDec), F_NONNEG, NULL,     \
         REF_NONE},                                                                                                  \
        {prefix "_currency", title " currency (blank = invoice's)", FT_CODE, CHARGE_OFFSET(kind, currency),          \
         MEMBER_SIZE(Charge, currency), 0, &CURRENCIES, REF_NONE}

static const FieldDesc invoice_fields[] = {
    TEXT(Invoice, number, "number", "Invoice number", F_REQUIRED),
    DATE(Invoice, date, "date", "Invoice date", F_REQUIRED),
    CODE(Invoice, currency, "currency", "Currency", F_REQUIRED, &CURRENCIES),
    CODE(Invoice, contract_type, "contract_type", "Contract type", F_REQUIRED, &CONTRACT_TYPES),
    FIELD(Invoice, buyer_is_consignee, FT_BOOL, "buyer_is_consignee", "Buyer is the consignee", 0, NULL, REF_NONE),
    ID(Invoice, buyer_id, "buyer_id", "Buyer", 0, REF_BUYER),
    ID(Invoice, buyer_branch_id, "buyer_branch_id", "Buyer branch", 0, REF_BUYER_BRANCH),
    CHARGE_FIELDS(CHARGE_FREIGHT, "freight", "Freight"),
    CHARGE_FIELDS(CHARGE_INSURANCE, "insurance", "Insurance"),
    CHARGE_FIELDS(CHARGE_COMMISSION, "commission", "Commission"),
    CHARGE_FIELDS(CHARGE_DISCOUNT, "discount", "Discount"),
    CHARGE_FIELDS(CHARGE_OTHER, "other_deductions", "Other deductions"),
    NUM(Invoice, declared_total, "declared_total", "Invoice total (blank = sum of items)", F_NONNEG),
};

static const FieldDesc item_fields[] = {
    CODE(Item, ritc_code, "ritc_code", "ITC(HS) code", F_REQUIRED | F_DIGITS, NULL),
    TEXT(Item, description, "description", "Description of goods", F_REQUIRED),
    NUM(Item, quantity, "quantity", "Quantity", F_REQUIRED | F_POSITIVE),
    CODE(Item, unit, "unit", "Unit", F_REQUIRED, &QUANTITY_UNITS),
    NUM(Item, unit_price, "unit_price", "Unit price", F_REQUIRED | F_POSITIVE),
    NUM(Item, line_total, "line_total", "Item total (blank = quantity x price)", F_NONNEG),
    CODE(Item, scheme_code, "scheme_code", "Scheme code", 0, &SCHEMES),
    CODE(Item, igst_status, "igst_status", "IGST payment status", 0, &IGST_STATUSES),
    NUM(Item, taxable_value, "taxable_value", "Taxable value (IGST paid only)", F_NONNEG),
    NUM(Item, igst_amount, "igst_amount", "IGST amount (IGST paid only)", F_NONNEG),
};

static const FieldDesc container_fields[] = {
    CODE(Container, number, "number", "Container number", F_REQUIRED, NULL),
    CODE(Container, size, "size", "Size", 0, &CONTAINER_SIZES),
    TEXT(Container, seal_number, "seal_number", "Excise seal number", 0),
};

static const FieldDesc packing_fields[] = {
    NUM(PackingRange, from, "from", "Package from", F_REQUIRED | F_WHOLE | F_POSITIVE),
    NUM(PackingRange, to, "to", "Package to", F_REQUIRED | F_WHOLE | F_POSITIVE),
    CODE(PackingRange, code, "code", "Package code (blank = CTN)", 0, &QUANTITY_UNITS),
};

static const FieldDesc document_fields[] = {
    CODE(Document, type_code, "type_code", "Document type", F_REQUIRED, &DOCUMENT_TYPES),
    TEXT(Document, reference, "reference", "Reference number", F_REQUIRED),
    DATE(Document, issue_date, "issue_date", "Issue date", 0),
};

static const FieldDesc licence_fields[] = {
    TEXT(Licence, registration_number, "registration_number", "Registration number", F_REQUIRED),
    DATE(Licence, registration_date, "registration_date", "Registration date", 0),
    NUM(Licence, quantity, "quantity", "Quantity", F_NONNEG),
};

const FieldSet BILL_FIELDS = FIELD_SET("bill", bill_fields);
const FieldSet INVOICE_FIELDS = FIELD_SET("invoice", invoice_fields);
const FieldSet ITEM_FIELDS = FIELD_SET("item", item_fields);
const FieldSet CONTAINER_FIELDS = FIELD_SET("container", container_fields);
const FieldSet PACKING_FIELDS = FIELD_SET("packing", packing_fields);
const FieldSet DOCUMENT_FIELDS = FIELD_SET("document", document_fields);
const FieldSet LICENCE_FIELDS = FIELD_SET("licence", licence_fields);

const FieldDesc *field_find(const FieldSet *set, const char *key)
{
    for (size_t i = 0; i < set->count; i++) {
        if (strcmp(set->fields[i].key, key) == 0) return &set->fields[i];
    }
    return NULL;
}

/* ---- Reading and writing one field ----------------------------------------------------------------------------- */

static void *at(void *record, const FieldDesc *field)
{
    return (char *)record + field->offset;
}

static const void *at_const(const void *record, const FieldDesc *field)
{
    return (const char *)record + field->offset;
}

static bool fail(char *error, size_t size, const char *message)
{
    text_copy(error, size, message);
    return false;
}

static bool parse_bool(const char *text, bool *out)
{
    static const char *yes[] = {"y", "yes", "true", "1"};
    static const char *no[] = {"n", "no", "false", "0"};
    for (size_t i = 0; i < 4; i++) {
        if (text_equals_ci(text, yes[i])) return *out = true, true;
        if (text_equals_ci(text, no[i])) return *out = false, true;
    }
    return false;
}

bool field_set(const FieldDesc *field, void *record, const char *text, char *error, size_t error_size)
{
    char buffer[LONG_SIZE * 2];
    if (!text_copy(buffer, sizeof buffer, text)) return fail(error, error_size, "Too long");
    char *value = text_trim(buffer);
    bool blank = *value == '\0';

    switch (field->type) {
    case FT_CODE:
        text_upper(value);
        /* fall through */
    case FT_TEXT:
    case FT_DATE:
        if (strlen(value) >= field->size) {
            char message[64];
            snprintf(message, sizeof message, "Too long (at most %zu characters)", field->size - 1);
            return fail(error, error_size, message);
        }
        if (!blank && field->type == FT_DATE && !date_is_valid(value)) {
            return fail(error, error_size, "Use a real date written as YYYY-MM-DD");
        }
        if (!blank && (field->flags & F_DIGITS) && !text_is_digits(value)) {
            return fail(error, error_size, "Use digits only");
        }
        memcpy(at(record, field), value, strlen(value) + 1);
        return true;

    case FT_INT: {
        long id = 0;
        if (!blank) {
            if (!text_is_digits(value)) return fail(error, error_size, "Enter the id number");
            errno = 0;
            id = strtol(value, NULL, 10);
            if (errno == ERANGE || id > INT_MAX) return fail(error, error_size, "Id is too large");
        }
        *(int *)at(record, field) = (int)id;
        return true;
    }

    case FT_BOOL: {
        bool flag = false;
        if (!parse_bool(value, &flag)) return fail(error, error_size, "Answer yes or no");
        *(bool *)at(record, field) = flag;
        return true;
    }

    case FT_DEC: {
        OptDec number = OPT_DEC_NONE;
        if (!blank) {
            DecParse result = dec_parse(value, &number.value);
            if (result != DEC_OK) return fail(error, error_size, dec_parse_message(result));
            number.set = true;
            if ((field->flags & (F_NONNEG | F_POSITIVE)) && number.value < 0) {
                return fail(error, error_size, "Cannot be negative");
            }
            if ((field->flags & F_POSITIVE) && number.value == 0) {
                return fail(error, error_size, "Enter a number above zero");
            }
            if ((field->flags & F_WHOLE) && !dec_is_whole(number.value)) {
                return fail(error, error_size, "Use a whole number");
            }
        }
        *(OptDec *)at(record, field) = number;
        return true;
    }
    }
    return fail(error, error_size, "Unknown field type");
}

void field_get(const FieldDesc *field, const void *record, char *out, size_t size)
{
    switch (field->type) {
    case FT_TEXT:
    case FT_CODE:
    case FT_DATE:
        text_copy(out, size, (const char *)at_const(record, field));
        return;
    case FT_INT: {
        int id = *(const int *)at_const(record, field);
        if (id == 0) {
            text_copy(out, size, "");
        } else {
            snprintf(out, size, "%d", id);
        }
        return;
    }
    case FT_BOOL:
        text_copy(out, size, *(const bool *)at_const(record, field) ? "yes" : "no");
        return;
    case FT_DEC: {
        const OptDec *number = (const OptDec *)at_const(record, field);
        if (number->set) {
            dec_to_text(number->value, out, size);
        } else {
            text_copy(out, size, "");
        }
        return;
    }
    }
    text_copy(out, size, "");
}

bool field_is_set(const FieldDesc *field, const void *record)
{
    switch (field->type) {
    case FT_TEXT:
    case FT_CODE:
    case FT_DATE:
        return *(const char *)at_const(record, field) != '\0';
    case FT_INT:
        return *(const int *)at_const(record, field) != 0;
    case FT_BOOL:
        return true;
    case FT_DEC:
        return ((const OptDec *)at_const(record, field))->set;
    }
    return false;
}
