#ifndef SHIPBILL_VIEWS_H
#define SHIPBILL_VIEWS_H

/* Read-only screens: everything here prints and nothing changes data. */

#include <stdbool.h>
#include <stddef.h>

#include "shipbill/model.h"
#include "shipbill/store.h"
#include "shipbill/validate.h"

/* Table of bills matching `query` (blank = all). Returns how many rows were printed. */
size_t view_bill_table(const BillStore *store, const char *query);

/* Everything on one bill, section by section, followed by its problems. */
void view_bill(const Bill *bill);

void view_issues(const IssueList *issues);

/* "Aarav Textiles Pvt Ltd" or "(unknown 1234)" / "-" */
const char *party_label(PartyKind kind, int id);
const char *branch_label(PartyKind kind, int party_id, int branch_id);

void view_code_list(const CodeList *list);
void view_parties(PartyKind kind, unsigned role);
void view_branches(PartyKind kind, int party_id);

/* Reference data overview: ports, parties and code lists. */
void view_reference(void);

#endif
