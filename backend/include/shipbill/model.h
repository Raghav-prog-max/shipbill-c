#ifndef SHIPBILL_MODEL_H
#define SHIPBILL_MODEL_H

/*
 * The shipping bill: one export consignment, its invoices and items, and the containers, packing ranges, supporting
 * documents and licences that go with it.
 *
 * Every record type also has a field table (FieldSet). Storage, the editor and the generic checks walk those tables,
 * so adding a field means adding it to the struct and to its table — nothing else.
 */

#include <stdbool.h>
#include <stddef.h>

#include "shipbill/dec.h"
#include "shipbill/refdata.h"

#define DATE_SIZE 11 /* YYYY-MM-DD + NUL */
#define STAMP_SIZE 21
#define CODE_SIZE 8
#define NAME_SIZE 40
#define LONG_SIZE 120

/* ---- Growable arrays ------------------------------------------------------------------------------------------- */

/* Declares push / remove / clear for a struct { T *items; size_t count, cap; }. */
#define DECLARE_LIST(List, T, prefix)                                                                                \
    T *prefix##_push(List *list);                                                                                    \
    void prefix##_remove(List *list, size_t index);                                                                  \
    void prefix##_clear(List *list);

/* ---- Records --------------------------------------------------------------------------------------------------- */

typedef struct {
    char ritc_code[CODE_SIZE + 4]; /* ITC(HS) code, 8 digits */
    char description[LONG_SIZE];
    OptDec quantity;
    char unit[CODE_SIZE];
    OptDec unit_price;
    OptDec line_total; /* when entered, overrides quantity x unit price */
    char scheme_code[CODE_SIZE];
    char igst_status[CODE_SIZE];
    OptDec taxable_value; /* only when IGST is paid */
    OptDec igst_amount;
} Item;

typedef struct {
    Item *items;
    size_t count, cap;
} ItemList;

/* A charge is a rate (percent of the invoice) or an amount, never both. A blank currency means the invoice's. */
typedef enum { CHARGE_FREIGHT, CHARGE_INSURANCE, CHARGE_COMMISSION, CHARGE_DISCOUNT, CHARGE_OTHER, CHARGE_COUNT } ChargeKind;

typedef struct {
    OptDec rate;
    OptDec amount;
    char currency[CODE_SIZE];
} Charge;

typedef struct {
    char number[NAME_SIZE];
    char date[DATE_SIZE];
    char currency[CODE_SIZE];
    char contract_type[CODE_SIZE];
    bool buyer_is_consignee;
    int buyer_id;
    int buyer_branch_id;
    Charge charges[CHARGE_COUNT];
    OptDec declared_total; /* when entered, overrides the sum of the items */
    ItemList items;
} Invoice;

typedef struct {
    Invoice *items;
    size_t count, cap;
} InvoiceList;

typedef struct {
    char number[CODE_SIZE + 8]; /* ISO 6346, e.g. MSKU4471025 */
    char size[CODE_SIZE];
    char seal_number[NAME_SIZE];
} Container;

typedef struct {
    Container *items;
    size_t count, cap;
} ContainerList;

typedef struct {
    OptDec from;
    OptDec to;
    char code[CODE_SIZE];
} PackingRange;

typedef struct {
    PackingRange *items;
    size_t count, cap;
} PackingList;

typedef struct {
    char type_code[CODE_SIZE];
    char reference[NAME_SIZE];
    char issue_date[DATE_SIZE];
} Document;

typedef struct {
    Document *items;
    size_t count, cap;
} DocumentList;

typedef struct {
    char registration_number[NAME_SIZE];
    char registration_date[DATE_SIZE];
    OptDec quantity;
} Licence;

typedef struct {
    Licence *items;
    size_t count, cap;
} LicenceList;

typedef struct {
    int id;
    char created[STAMP_SIZE];
    char updated[STAMP_SIZE];

    char job_number[CODE_SIZE + 8];
    char job_date[DATE_SIZE];
    int exporter_id;
    int exporter_branch_id;
    int consignee_id;
    int consignee_branch_id;
    char loading_port[CODE_SIZE];
    char destination_port[CODE_SIZE];
    char discharge_port[CODE_SIZE]; /* only when it differs from the destination */
    char cargo_type[CODE_SIZE];
    char seal_type[CODE_SIZE];
    OptDec container_count; /* typed count; listed containers win */
    OptDec gross_weight;
    OptDec net_weight;
    char weight_unit[CODE_SIZE];
    OptDec total_packages;
    char marks[LONG_SIZE];
    char rbi_waiver_number[NAME_SIZE];
    char rbi_waiver_date[DATE_SIZE];

    InvoiceList invoices;
    ContainerList containers;
    PackingList packing;
    DocumentList documents;
    LicenceList licences;
} Bill;

DECLARE_LIST(ItemList, Item, item_list)
DECLARE_LIST(InvoiceList, Invoice, invoice_list)
DECLARE_LIST(ContainerList, Container, container_list)
DECLARE_LIST(PackingList, PackingRange, packing_list)
DECLARE_LIST(DocumentList, Document, document_list)
DECLARE_LIST(LicenceList, Licence, licence_list)

/* Defaults a new record starts with (today's date, USD, FOB, PCS…). */
void bill_init(Bill *bill);
void invoice_init(Invoice *invoice);
void item_init(Item *item);
void document_init(Document *document);

/* Frees everything a bill owns. The Bill struct itself is left zeroed. */
void bill_free(Bill *bill);
void invoice_free(Invoice *invoice);

/* ---- Field tables ---------------------------------------------------------------------------------------------- */

typedef enum {
    FT_TEXT, /* free text */
    FT_CODE, /* upper-cased code, optionally from a code list */
    FT_DATE, /* YYYY-MM-DD */
    FT_INT,  /* party / branch id; 0 means not chosen */
    FT_BOOL,
    FT_DEC /* OptDec */
} FieldType;

enum {
    F_REQUIRED = 1u << 0,
    F_WHOLE = 1u << 1,    /* counts, package and serial numbers */
    F_POSITIVE = 1u << 2, /* above zero */
    F_NONNEG = 1u << 3,   /* zero or more */
    F_DIGITS = 1u << 4,   /* digits only */
    F_INTERNAL = 1u << 5  /* stored, never edited (id, timestamps) */
};

/* What an id field points at, so the editor can offer choices and the checks can verify them. */
typedef enum {
    REF_NONE,
    REF_EXPORTER,
    REF_EXPORTER_BRANCH,
    REF_CONSIGNEE,
    REF_CONSIGNEE_BRANCH,
    REF_BUYER,
    REF_BUYER_BRANCH
} RefKind;

typedef struct {
    const char *key;   /* name in the database file */
    const char *label; /* name shown to people */
    FieldType type;
    size_t offset;
    size_t size; /* buffer size, for text types */
    unsigned flags;
    const CodeList *codes; /* allowed values, or NULL */
    RefKind ref;
} FieldDesc;

typedef struct {
    const char *name; /* section name in the database file */
    const FieldDesc *fields;
    size_t count;
} FieldSet;

extern const FieldSet BILL_FIELDS;
extern const FieldSet INVOICE_FIELDS;
extern const FieldSet ITEM_FIELDS;
extern const FieldSet CONTAINER_FIELDS;
extern const FieldSet PACKING_FIELDS;
extern const FieldSet DOCUMENT_FIELDS;
extern const FieldSet LICENCE_FIELDS;

const FieldDesc *field_find(const FieldSet *set, const char *key);

/* Parses text into the field. Blank clears it. On failure the record is unchanged and `error` says why. */
bool field_set(const FieldDesc *field, void *record, const char *text, char *error, size_t error_size);

/* The field's value as text ("" when not set). Round-trips through field_set. */
void field_get(const FieldDesc *field, const void *record, char *out, size_t size);

bool field_is_set(const FieldDesc *field, const void *record);

#endif
