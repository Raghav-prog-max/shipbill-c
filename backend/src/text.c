#include "shipbill/text.h"

#include <ctype.h>
#include <string.h>
#include <time.h>

bool text_copy(char *dst, size_t dst_size, const char *src)
{
    if (dst_size == 0) return false;
    if (!src) src = "";
    size_t len = strlen(src);
    bool fits = len < dst_size;
    if (!fits) len = dst_size - 1;
    memcpy(dst, src, len);
    dst[len] = '\0';
    return fits;
}

char *text_trim(char *s)
{
    while (isspace((unsigned char)*s)) s++;
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) s[--len] = '\0';
    return s;
}

void text_upper(char *s)
{
    for (; *s; s++) *s = (char)toupper((unsigned char)*s);
}

bool text_is_blank(const char *s)
{
    if (!s) return true;
    for (; *s; s++) {
        if (!isspace((unsigned char)*s)) return false;
    }
    return true;
}

bool text_is_digits(const char *s)
{
    if (!s || !*s) return false;
    for (; *s; s++) {
        if (!isdigit((unsigned char)*s)) return false;
    }
    return true;
}

bool text_equals_ci(const char *a, const char *b)
{
    if (!a) a = "";
    if (!b) b = "";
    for (; *a && *b; a++, b++) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return false;
    }
    return *a == *b;
}

bool text_contains_ci(const char *haystack, const char *needle)
{
    if (!needle || !*needle) return true;
    if (!haystack) return false;
    size_t n = strlen(needle);
    for (; *haystack; haystack++) {
        size_t i = 0;
        while (i < n && haystack[i] &&
               tolower((unsigned char)haystack[i]) == tolower((unsigned char)needle[i])) {
            i++;
        }
        if (i == n) return true;
    }
    return false;
}

static int days_in_month(int year, int month)
{
    static const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    return month == 2 && leap ? 29 : days[month - 1];
}

bool date_is_valid(const char *s)
{
    if (!s || strlen(s) != 10 || s[4] != '-' || s[7] != '-') return false;
    for (int i = 0; i < 10; i++) {
        if (i != 4 && i != 7 && !isdigit((unsigned char)s[i])) return false;
    }
    int year = (s[0] - '0') * 1000 + (s[1] - '0') * 100 + (s[2] - '0') * 10 + (s[3] - '0');
    int month = (s[5] - '0') * 10 + (s[6] - '0');
    int day = (s[8] - '0') * 10 + (s[9] - '0');
    return year >= 1900 && month >= 1 && month <= 12 && day >= 1 && day <= days_in_month(year, month);
}

void date_today(char out[11])
{
    time_t now = time(NULL);
    struct tm *local = localtime(&now);
    if (!local || strftime(out, 11, "%Y-%m-%d", local) == 0) text_copy(out, 11, "1970-01-01");
}

void timestamp_now(char out[21])
{
    time_t now = time(NULL);
    struct tm *utc = gmtime(&now);
    if (!utc || strftime(out, 21, "%Y-%m-%dT%H:%M:%SZ", utc) == 0) text_copy(out, 21, "1970-01-01T00:00:00Z");
}
