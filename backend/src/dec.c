#include "shipbill/dec.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

const OptDec OPT_DEC_NONE = {false, 0};

OptDec opt_dec(Dec value)
{
    OptDec result = {true, value};
    return result;
}

DecParse dec_parse(const char *text, Dec *out)
{
    if (!text) return DEC_EMPTY;
    while (isspace((unsigned char)*text)) text++;
    if (!*text) return DEC_EMPTY;

    bool negative = false;
    if (*text == '-' || *text == '+') {
        negative = *text == '-';
        text++;
    }

    uint64_t whole = 0, fraction = 0;
    int whole_digits = 0, fraction_digits = 0;
    for (; isdigit((unsigned char)*text); text++, whole_digits++) {
        whole = whole * 10 + (uint64_t)(*text - '0');
        if (whole > (uint64_t)(DEC_MAX / DEC_SCALE)) return DEC_TOO_LARGE;
    }
    if (*text == '.') {
        text++;
        for (; isdigit((unsigned char)*text); text++, fraction_digits++) {
            if (fraction_digits == DEC_PLACES) {
                /* Trailing zeros past the fourth place are harmless (1.50000); anything else is real precision. */
                if (*text != '0') return DEC_TOO_PRECISE;
                continue;
            }
            fraction = fraction * 10 + (uint64_t)(*text - '0');
        }
    }
    while (isspace((unsigned char)*text)) text++;
    if (*text || whole_digits + fraction_digits == 0) return DEC_INVALID;

    for (int i = fraction_digits < DEC_PLACES ? fraction_digits : DEC_PLACES; i < DEC_PLACES; i++) fraction *= 10;

    Dec value = (Dec)(whole * DEC_SCALE + fraction);
    *out = negative ? -value : value;
    return DEC_OK;
}

const char *dec_parse_message(DecParse result)
{
    switch (result) {
    case DEC_OK: return "OK";
    case DEC_EMPTY: return "Enter a number";
    case DEC_INVALID: return "Not a number (use digits and an optional decimal point, no commas)";
    case DEC_TOO_PRECISE: return "Use at most 4 decimal places";
    case DEC_TOO_LARGE: return "Number is too large";
    }
    return "Not a number";
}

Dec dec_from_int(long long whole)
{
    return (Dec)whole * DEC_SCALE;
}

bool dec_is_whole(Dec value)
{
    return value % DEC_SCALE == 0;
}

bool dec_add(Dec a, Dec b, Dec *out)
{
    /* Both operands are within DEC_MAX, so the int64 sum itself cannot overflow. */
    Dec sum = a + b;
    if (sum > DEC_MAX || sum < -DEC_MAX) return false;
    *out = sum;
    return true;
}

static uint64_t magnitude(Dec value)
{
    return value < 0 ? (uint64_t)0 - (uint64_t)value : (uint64_t)value;
}

bool dec_mul(Dec a, Dec b, Dec *out)
{
    /*
     * a * b / SCALE without a 128-bit intermediate. Split a into whole units and a fraction:
     *   (w + f/S) * y = w*y + f*y/S,  and f*y/S = f*(y/S) + f*(y%S)/S
     * Every partial product stays below 2^64, and only the last term is rounded.
     */
    uint64_t x = magnitude(a), y = magnitude(b);
    uint64_t w = x / DEC_SCALE, f = x % DEC_SCALE;
    if (w != 0 && y > (uint64_t)DEC_MAX / w) return false;
    uint64_t result = w * y;
    uint64_t part = f * (y / DEC_SCALE) + (f * (y % DEC_SCALE) + DEC_SCALE / 2) / DEC_SCALE;
    if (result > (uint64_t)DEC_MAX - part) return false;
    result += part;
    *out = ((a < 0) != (b < 0)) ? -(Dec)result : (Dec)result;
    return true;
}

void dec_to_text(Dec value, char *out, size_t size)
{
    uint64_t m = magnitude(value);
    char fraction[DEC_PLACES + 1];
    snprintf(fraction, sizeof fraction, "%0*llu", DEC_PLACES, (unsigned long long)(m % DEC_SCALE));
    int keep = DEC_PLACES;
    while (keep > 0 && fraction[keep - 1] == '0') keep--;
    fraction[keep] = '\0';
    snprintf(out, size, "%s%llu%s%s", value < 0 ? "-" : "", (unsigned long long)(m / DEC_SCALE), keep ? "." : "",
             fraction);
}

void dec_format(Dec value, int places, bool group, char *out, size_t size)
{
    if (places < 0) places = 0;
    if (places > DEC_PLACES) places = DEC_PLACES;

    uint64_t step = 1;
    for (int i = places; i < DEC_PLACES; i++) step *= 10;
    uint64_t m = magnitude(value);
    m = (m + step / 2) / step; /* round half away from zero */

    uint64_t unit = 1;
    for (int i = 0; i < places; i++) unit *= 10;
    unsigned long long whole = (unsigned long long)(m / unit);
    unsigned long long fraction = (unsigned long long)(m % unit);

    char digits[32];
    snprintf(digits, sizeof digits, "%llu", whole);

    char grouped[48];
    size_t len = strlen(digits), g = 0;
    for (size_t i = 0; i < len; i++) {
        if (group && i > 0 && (len - i) % 3 == 0) grouped[g++] = ',';
        grouped[g++] = digits[i];
    }
    grouped[g] = '\0';

    const char *sign = value < 0 && m != 0 ? "-" : "";
    if (places > 0) {
        snprintf(out, size, "%s%s.%0*llu", sign, grouped, places, fraction);
    } else {
        snprintf(out, size, "%s%s", sign, grouped);
    }
}
