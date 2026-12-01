#ifndef SHIPBILL_VALIDATE_H
#define SHIPBILL_VALIDATE_H

/*
 * Checks a bill for completeness and consistency.
 *
 * Field parsing (model.c) already guarantees each value is well formed: real dates, whole numbers where needed, no
 * negative weights. This module checks what parsing cannot: required fields, codes and parties that exist, and rules
 * that span fields (net weight vs gross, rate vs amount, overlapping packing ranges…).
 *
 * Errors must be fixed before filing. Warnings point at something that is probably a mistake but may be deliberate.
 */

#include <stddef.h>

#include "shipbill/model.h"

typedef enum { ISSUE_ERROR, ISSUE_WARNING } IssueLevel;

typedef struct {
    IssueLevel level;
    char where[64];    /* "Invoice 1 > Item 2 > Quantity" */
    char message[128];
} Issue;

typedef struct {
    Issue *items;
    size_t count, cap;
    size_t errors;
    size_t warnings;
} IssueList;

/* Appends every problem found in `bill` to `issues` and returns the number of errors. */
size_t validate_bill(const Bill *bill, IssueList *issues);

void issue_list_free(IssueList *issues);

#endif
