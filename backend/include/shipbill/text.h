#ifndef SHIPBILL_TEXT_H
#define SHIPBILL_TEXT_H

/* Small string and date helpers. Every function here treats NULL as an empty string. */

#include <stdbool.h>
#include <stddef.h>

/* Copies src into dst, always NUL-terminating. Returns false when src had to be cut short. */
bool text_copy(char *dst, size_t dst_size, const char *src);

/* Strips leading and trailing whitespace in place and returns the first non-blank character. */
char *text_trim(char *s);

void text_upper(char *s);
bool text_is_blank(const char *s);
bool text_is_digits(const char *s);
bool text_equals_ci(const char *a, const char *b);
bool text_contains_ci(const char *haystack, const char *needle);

/* A real calendar date written as YYYY-MM-DD (leap years included). */
bool date_is_valid(const char *s);

/* Today's local calendar date as YYYY-MM-DD. Local, not UTC: in India the UTC date is a day behind before 05:30. */
void date_today(char out[11]);

/* Current UTC time as 2026-12-01T06:30:00Z. */
void timestamp_now(char out[21]);

#endif
