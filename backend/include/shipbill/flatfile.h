#ifndef SHIPBILL_FLATFILE_H
#define SHIPBILL_FLATFILE_H

/*
 * ICEGATE-style ".sb" flat file for a bill: header and trailer records around tables of '^'-separated fields,
 * CRLF line endings. Same layout as the web app's export.
 */

#include <stdbool.h>
#include <stdio.h>

#include "shipbill/model.h"

/* "shipping_bill_2081.sb" (the job number, or the bill id when there is none). */
void flatfile_name(const Bill *bill, char *out, size_t size);

/* Writes the file. Open `out` in binary mode ("wb"): the CRLFs are written explicitly, and text mode on Windows
   would turn each into CR CR LF. */
bool flatfile_write(const Bill *bill, FILE *out);

#endif
