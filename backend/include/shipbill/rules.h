#ifndef SHIPBILL_RULES_H
#define SHIPBILL_RULES_H

/* Pure domain rules shared by validation, the flat-file export and the frontend. Nothing here does I/O. */

#include <stdbool.h>
#include <stddef.h>

#include "shipbill/model.h"

typedef struct {
    char currency[CODE_SIZE];
    Dec amount;
} MoneyTotal;

/* Port codes are UN/LOCODEs, so the first two letters are the ISO country ("INMUN1" -> "IN"). */
void port_country(const char *port_code, char out[3]);

/* The discharge port is only entered when it differs from the final destination. */
const char *discharge_port_of(const Bill *bill);

/* "Buyer and consignee are the same" sends the consignee as the buyer. */
void invoice_buyer(const Bill *bill, const Invoice *invoice, int *party_id, int *branch_id);

/* Listed containers win over the typed count. */
long container_count(const Bill *bill);

/* An entered item total overrides quantity x unit price. Returns false when the product overflows. */
bool item_line_total(const Item *item, Dec *out);

/* A declared invoice total overrides the sum of its items. */
bool invoice_total(const Invoice *invoice, Dec *out);
bool invoice_items_total(const Invoice *invoice, Dec *out);

/* Invoices can be in different currencies, so totals are only added up per currency, in order of first use.
   Returns how many totals were written (at most `max`), or 0 with *ok=false when a sum overflowed. */
size_t bill_totals(const Bill *bill, MoneyTotal *out, size_t max, bool *ok);

/* "USD 16,875.00 + EUR 1,280.00", or "-" when the bill has no invoices. */
void bill_totals_text(const Bill *bill, char *out, size_t size);

/* Drawback, RoDTEP and RoSCTL schemes need extra incentive details. */
bool scheme_needs_incentive_details(const char *scheme_code);

/* Taxable value and IGST amount apply only when IGST is paid. */
bool item_needs_igst_details(const Item *item);

/* ISO 6346 container number: 3-letter owner, category U/J/Z, 6-digit serial, check digit. */
bool container_number_is_valid(const char *number);
/* The check digit the first ten characters call for, or -1 when they are malformed. */
int container_check_digit(const char *number);

/* Number of packages a packing range covers (to - from + 1), or 0 when incomplete. */
long packing_range_size(const PackingRange *range);

#endif
