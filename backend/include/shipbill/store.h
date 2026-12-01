#ifndef SHIPBILL_STORE_H
#define SHIPBILL_STORE_H

/*
 * The bill store: every saved bill, kept in memory and persisted to a plain-text database file.
 *
 * File format (UTF-8, one value per line, readable and diff-friendly):
 *
 *     # shipbill database
 *     version=1
 *     next_id=3003
 *
 *     [bill]
 *     id=3000
 *     job_number=2081
 *     ...
 *     [invoice]          <- belongs to the bill above
 *     number=EX/2081/2026
 *     [item]             <- belongs to the invoice above
 *     ritc_code=61091000
 *     [container]        <- belongs to the bill
 *
 * Keys are the field-table keys in model.c. Backslash, CR and LF inside values are escaped as \\, \r and \n.
 * Saving writes a temporary file first and swaps it in, so a crash mid-save never leaves a half-written database.
 */

#include <stdbool.h>
#include <stdio.h>

#include "shipbill/model.h"

#define STORE_FORMAT_VERSION 1
#define STORE_FIRST_ID 3000

typedef struct {
    Bill *items;
    size_t count, cap;
    int next_id;
} BillStore;

void store_init(BillStore *store);
void store_free(BillStore *store);

/* Adds a new bill with defaults, a fresh id and timestamps. NULL when out of memory. */
Bill *store_add(BillStore *store);
Bill *store_find(BillStore *store, int id);
bool store_delete(BillStore *store, int id);

/* Marks a bill as changed now. */
void store_touch(Bill *bill);

/* Load and save through files. A missing file loads as an empty store and sets *missing. */
bool store_load(BillStore *store, const char *path, bool *missing, char *error, size_t error_size);
bool store_save(const BillStore *store, const char *path, char *error, size_t error_size);

/* The same, through open streams (used by the file functions and by the tests). */
bool store_read(BillStore *store, FILE *in, char *error, size_t error_size);
bool store_write(const BillStore *store, FILE *out);

/* True when the bill matches the query: job number, invoice number, party name, port or bill id (case-insensitive).
   An empty query matches everything. */
bool bill_matches(const Bill *bill, const char *query);

#endif
