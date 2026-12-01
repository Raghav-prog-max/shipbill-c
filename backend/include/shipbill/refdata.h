#ifndef SHIPBILL_REFDATA_H
#define SHIPBILL_REFDATA_H

/* Read-only reference data: code lists, ports and the party master. Taken from the web app's mock reference data. */

#include <stdbool.h>
#include <stddef.h>

/* Scheme flags: which export incentives a scheme code claims. */
enum {
    SCHEME_DRAWBACK = 1u << 0,
    SCHEME_RODTEP = 1u << 1,
    SCHEME_ROSCTL = 1u << 2
};

typedef struct {
    const char *code;
    const char *label;
    unsigned flags;
} CodeRef;

typedef struct {
    const char *name; /* "currency", "port of loading"… used in messages */
    const CodeRef *items;
    size_t count;
} CodeList;

extern const CodeList CURRENCIES;
extern const CodeList CONTRACT_TYPES;
extern const CodeList SEAL_TYPES;
extern const CodeList CARGO_TYPES;
extern const CodeList WEIGHT_UNITS;
extern const CodeList QUANTITY_UNITS;
extern const CodeList IGST_STATUSES;
extern const CodeList CONTAINER_SIZES;
extern const CodeList DOCUMENT_TYPES;
extern const CodeList SCHEMES;
/* Ports are UN/LOCODEs: the first two letters are the ISO country. Loading ports are Indian; destinations foreign. */
extern const CodeList LOADING_PORTS;
extern const CodeList DESTINATION_PORTS;

const CodeRef *code_find(const CodeList *list, const char *code);

#define IGST_AGAINST_PAYMENT "P"

typedef struct {
    int id;
    const char *name;
    const char *city;
    const char *country;
} BranchRef;

typedef enum { PARTY_EXPORTER, PARTY_BUSINESS } PartyKind;

/* Business roles. A business can be several at once. */
enum {
    ROLE_CONSIGNEE = 1u << 0,
    ROLE_BUYER = 1u << 1,
    ROLE_THIRD_PARTY = 1u << 2
};

typedef struct {
    int id;
    const char *name;
    const char *iec; /* Importer-Exporter Code: 10 characters, exporters only */
    unsigned roles;
    const BranchRef *branches;
    size_t branch_count;
} PartyRef;

const PartyRef *party_list(PartyKind kind, size_t *count);
const PartyRef *party_find(PartyKind kind, int id);
/* A branch belongs to exactly one party, so lookups are always through the owner. */
const BranchRef *branch_find(const PartyRef *party, int branch_id);

#endif
