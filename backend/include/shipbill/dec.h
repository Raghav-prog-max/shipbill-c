#ifndef SHIPBILL_DEC_H
#define SHIPBILL_DEC_H

/*
 * Exact decimal numbers for money, quantities and weights.
 *
 * A Dec is a 64-bit integer counting ten-thousandths, so 3.831 is stored as 38310. Binary floating point cannot
 * represent amounts like 0.1 exactly and drifts when you add many of them; integers do not. Four decimal places
 * cover the unit prices on export invoices (3.831 USD a piece) while leaving room for totals up to 10^14.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef int64_t Dec;

#define DEC_PLACES 4
#define DEC_SCALE 10000
/* Largest magnitude allowed: 99,999,999,999,999.9999. Keeps sums and products clear of int64 overflow. */
#define DEC_MAX INT64_C(999999999999999999)

/* An optional number: `set` is false when the user left the field blank. */
typedef struct {
    bool set;
    Dec value;
} OptDec;

typedef enum {
    DEC_OK,
    DEC_EMPTY,
    DEC_INVALID,
    DEC_TOO_PRECISE,
    DEC_TOO_LARGE
} DecParse;

/* Parses "-12", "3.831" or ".5". Rejects grouping commas, exponents and more than four decimals. */
DecParse dec_parse(const char *text, Dec *out);
const char *dec_parse_message(DecParse result);

Dec dec_from_int(long long whole);
bool dec_is_whole(Dec value);

/* Checked arithmetic: returns false instead of overflowing past DEC_MAX. */
bool dec_add(Dec a, Dec b, Dec *out);
bool dec_mul(Dec a, Dec b, Dec *out);

/* Shortest exact form, as a user would type it: 34.6, 16000, -0.0005. */
void dec_to_text(Dec value, char *out, size_t size);

/* Rounded to `places` decimals (half away from zero), optionally with thousands separators: 16,875.00. */
void dec_format(Dec value, int places, bool group, char *out, size_t size);

OptDec opt_dec(Dec value);
extern const OptDec OPT_DEC_NONE;

#endif
