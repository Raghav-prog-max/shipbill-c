#ifndef SHIPBILL_JSON_H
#define SHIPBILL_JSON_H

/* Just enough JSON for the web API: a growable output buffer with a writer, and a small strict parser. */

#include <stdbool.h>
#include <stddef.h>

/* ---- Output buffer --------------------------------------------------------------------------------------------- */

typedef struct {
    char *data;
    size_t len, cap;
    bool failed; /* set when an allocation failed; later appends are ignored */
} Buf;

void buf_free(Buf *buf);
void buf_append(Buf *buf, const char *bytes, size_t len);
void buf_puts(Buf *buf, const char *text);
void buf_printf(Buf *buf, const char *format, ...);

/* A JSON string literal, quotes included, with control characters, quotes and backslashes escaped. */
void json_string(Buf *buf, const char *text);
/* "key": */
void json_key(Buf *buf, const char *key);

/* ---- Parsed values --------------------------------------------------------------------------------------------- */

typedef enum { JSON_NULL, JSON_BOOL, JSON_NUMBER, JSON_STRING, JSON_ARRAY, JSON_OBJECT } JsonType;

typedef struct JsonValue JsonValue;
struct JsonValue {
    JsonType type;
    bool boolean;
    char *text;          /* JSON_STRING: decoded UTF-8; JSON_NUMBER: the literal as written */
    char *key;           /* when this value is an object member */
    JsonValue **items;   /* array elements or object members */
    size_t count;
};

/* Parses a complete document. NULL on error, with a message saying where. Free the result with json_free. */
JsonValue *json_parse(const char *text, size_t len, char *error, size_t error_size);
void json_free(JsonValue *value);

/* Member of an object, or NULL. */
const JsonValue *json_get(const JsonValue *object, const char *key);
/* The string of a member, or NULL when absent or not a string. */
const char *json_get_string(const JsonValue *object, const char *key);

#endif
