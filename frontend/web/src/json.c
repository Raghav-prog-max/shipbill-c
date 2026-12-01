#include "json.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- Output buffer --------------------------------------------------------------------------------------------- */

void buf_free(Buf *buf)
{
    free(buf->data);
    memset(buf, 0, sizeof *buf);
}

static bool buf_reserve(Buf *buf, size_t extra)
{
    if (buf->failed) return false;
    size_t need = buf->len + extra + 1;
    if (need <= buf->cap) return true;
    size_t cap = buf->cap ? buf->cap : 256;
    while (cap < need) cap *= 2;
    char *grown = realloc(buf->data, cap);
    if (!grown) {
        buf->failed = true;
        return false;
    }
    buf->data = grown;
    buf->cap = cap;
    buf->data[buf->len] = '\0'; /* an empty buffer is a valid empty string, not uninitialised memory */
    return true;
}

void buf_append(Buf *buf, const char *bytes, size_t len)
{
    if (!buf_reserve(buf, len)) return;
    memcpy(buf->data + buf->len, bytes, len);
    buf->len += len;
    buf->data[buf->len] = '\0';
}

void buf_puts(Buf *buf, const char *text)
{
    buf_append(buf, text, strlen(text));
}

void buf_printf(Buf *buf, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    va_list copy;
    va_copy(copy, args);
    int needed = vsnprintf(NULL, 0, format, copy);
    va_end(copy);
    if (needed >= 0 && buf_reserve(buf, (size_t)needed)) {
        vsnprintf(buf->data + buf->len, (size_t)needed + 1, format, args);
        buf->len += (size_t)needed;
    }
    va_end(args);
}

void json_string(Buf *buf, const char *text)
{
    buf_puts(buf, "\"");
    for (const unsigned char *p = (const unsigned char *)(text ? text : ""); *p; p++) {
        switch (*p) {
        case '"': buf_puts(buf, "\\\""); break;
        case '\\': buf_puts(buf, "\\\\"); break;
        case '\n': buf_puts(buf, "\\n"); break;
        case '\r': buf_puts(buf, "\\r"); break;
        case '\t': buf_puts(buf, "\\t"); break;
        default:
            if (*p < 0x20) {
                buf_printf(buf, "\\u%04x", *p);
            } else {
                buf_append(buf, (const char *)p, 1);
            }
        }
    }
    buf_puts(buf, "\"");
}

void json_key(Buf *buf, const char *key)
{
    json_string(buf, key);
    buf_puts(buf, ":");
}

/* ---- Parser ---------------------------------------------------------------------------------------------------- */

#define MAX_DEPTH 32

typedef struct {
    const char *p, *end, *start;
    char *error;
    size_t error_size;
    bool failed;
} Parser;

static JsonValue *parse_value(Parser *ps, int depth);

static JsonValue *fail(Parser *ps, const char *message)
{
    if (!ps->failed) {
        snprintf(ps->error, ps->error_size, "%s at character %ld", message, (long)(ps->p - ps->start) + 1);
        ps->failed = true;
    }
    return NULL;
}

static void skip_space(Parser *ps)
{
    while (ps->p < ps->end && (*ps->p == ' ' || *ps->p == '\t' || *ps->p == '\n' || *ps->p == '\r')) ps->p++;
}

static JsonValue *new_value(JsonType type)
{
    JsonValue *value = calloc(1, sizeof *value);
    if (value) value->type = type;
    return value;
}

static bool add_item(JsonValue *parent, JsonValue *child)
{
    JsonValue **grown = realloc(parent->items, (parent->count + 1) * sizeof *grown);
    if (!grown) return false;
    parent->items = grown;
    parent->items[parent->count++] = child;
    return true;
}

static bool literal(Parser *ps, const char *word)
{
    size_t len = strlen(word);
    if ((size_t)(ps->end - ps->p) < len || memcmp(ps->p, word, len) != 0) return false;
    ps->p += len;
    return true;
}

static int hex4(const char *p)
{
    int value = 0;
    for (int i = 0; i < 4; i++) {
        int c = p[i];
        value <<= 4;
        if (c >= '0' && c <= '9') value |= c - '0';
        else if (c >= 'a' && c <= 'f') value |= c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') value |= c - 'A' + 10;
        else return -1;
    }
    return value;
}

static void put_utf8(Buf *out, unsigned long code)
{
    char bytes[4];
    size_t n;
    if (code < 0x80) {
        bytes[0] = (char)code;
        n = 1;
    } else if (code < 0x800) {
        bytes[0] = (char)(0xC0 | (code >> 6));
        bytes[1] = (char)(0x80 | (code & 0x3F));
        n = 2;
    } else if (code < 0x10000) {
        bytes[0] = (char)(0xE0 | (code >> 12));
        bytes[1] = (char)(0x80 | ((code >> 6) & 0x3F));
        bytes[2] = (char)(0x80 | (code & 0x3F));
        n = 3;
    } else {
        bytes[0] = (char)(0xF0 | (code >> 18));
        bytes[1] = (char)(0x80 | ((code >> 12) & 0x3F));
        bytes[2] = (char)(0x80 | ((code >> 6) & 0x3F));
        bytes[3] = (char)(0x80 | (code & 0x3F));
        n = 4;
    }
    buf_append(out, bytes, n);
}

/* Reads a string literal (ps->p is on the opening quote) into a newly allocated UTF-8 string. */
static char *parse_string_raw(Parser *ps)
{
    ps->p++;
    Buf out = {0};
    buf_reserve(&out, 16);
    while (ps->p < ps->end && *ps->p != '"') {
        unsigned char c = (unsigned char)*ps->p;
        if (c < 0x20) {
            buf_free(&out);
            fail(ps, "Control character in string");
            return NULL;
        }
        if (c != '\\') {
            buf_append(&out, ps->p, 1);
            ps->p++;
            continue;
        }
        ps->p++;
        if (ps->p >= ps->end) break;
        char escape = *ps->p++;
        switch (escape) {
        case '"': buf_puts(&out, "\""); break;
        case '\\': buf_puts(&out, "\\"); break;
        case '/': buf_puts(&out, "/"); break;
        case 'b': buf_puts(&out, "\b"); break;
        case 'f': buf_puts(&out, "\f"); break;
        case 'n': buf_puts(&out, "\n"); break;
        case 'r': buf_puts(&out, "\r"); break;
        case 't': buf_puts(&out, "\t"); break;
        case 'u': {
            int code = ps->end - ps->p >= 4 ? hex4(ps->p) : -1;
            if (code < 0) {
                buf_free(&out);
                fail(ps, "Bad \\u escape");
                return NULL;
            }
            ps->p += 4;
            unsigned long full = (unsigned long)code;
            /* A high surrogate must be followed by a low one; together they encode one code point. */
            if (code >= 0xD800 && code <= 0xDBFF && ps->end - ps->p >= 6 && ps->p[0] == '\\' && ps->p[1] == 'u') {
                int low = hex4(ps->p + 2);
                if (low >= 0xDC00 && low <= 0xDFFF) {
                    full = 0x10000 + (((unsigned long)code - 0xD800) << 10) + ((unsigned long)low - 0xDC00);
                    ps->p += 6;
                }
            }
            if (full >= 0xD800 && full <= 0xDFFF) full = 0xFFFD; /* lone surrogate */
            put_utf8(&out, full);
            break;
        }
        default:
            buf_free(&out);
            fail(ps, "Bad escape");
            return NULL;
        }
    }
    if (ps->p >= ps->end) {
        buf_free(&out);
        fail(ps, "Unterminated string");
        return NULL;
    }
    ps->p++; /* closing quote */
    if (out.failed) {
        buf_free(&out);
        fail(ps, "Out of memory");
        return NULL;
    }
    return out.data;
}

static JsonValue *parse_number(Parser *ps)
{
    const char *start = ps->p;
    if (ps->p < ps->end && *ps->p == '-') ps->p++;
    if (ps->p >= ps->end || !isdigit((unsigned char)*ps->p)) return fail(ps, "Bad number");
    while (ps->p < ps->end && (isdigit((unsigned char)*ps->p) || strchr(".eE+-", *ps->p))) ps->p++;
    JsonValue *value = new_value(JSON_NUMBER);
    if (!value) return fail(ps, "Out of memory");
    size_t len = (size_t)(ps->p - start);
    value->text = malloc(len + 1);
    if (!value->text) {
        free(value);
        return fail(ps, "Out of memory");
    }
    memcpy(value->text, start, len);
    value->text[len] = '\0';
    return value;
}

static JsonValue *parse_container(Parser *ps, int depth, bool object)
{
    if (depth >= MAX_DEPTH) return fail(ps, "Nested too deeply");
    JsonValue *container = new_value(object ? JSON_OBJECT : JSON_ARRAY);
    if (!container) return fail(ps, "Out of memory");
    char close = object ? '}' : ']';
    ps->p++;
    skip_space(ps);
    if (ps->p < ps->end && *ps->p == close) {
        ps->p++;
        return container;
    }
    for (;;) {
        char *key = NULL;
        if (object) {
            skip_space(ps);
            if (ps->p >= ps->end || *ps->p != '"') {
                json_free(container);
                return fail(ps, "Expected a member name");
            }
            key = parse_string_raw(ps);
            skip_space(ps);
            if (!key || ps->p >= ps->end || *ps->p != ':') {
                free(key);
                json_free(container);
                return fail(ps, "Expected ':'");
            }
            ps->p++;
        }
        JsonValue *child = parse_value(ps, depth + 1);
        if (!child) {
            free(key);
            json_free(container);
            return NULL;
        }
        child->key = key;
        if (!add_item(container, child)) {
            json_free(child);
            json_free(container);
            return fail(ps, "Out of memory");
        }
        skip_space(ps);
        if (ps->p < ps->end && *ps->p == ',') {
            ps->p++;
            continue;
        }
        if (ps->p < ps->end && *ps->p == close) {
            ps->p++;
            return container;
        }
        json_free(container);
        return fail(ps, object ? "Expected ',' or '}'" : "Expected ',' or ']'");
    }
}

static JsonValue *parse_value(Parser *ps, int depth)
{
    skip_space(ps);
    if (ps->p >= ps->end) return fail(ps, "Unexpected end of input");
    char c = *ps->p;
    if (c == '{') return parse_container(ps, depth, true);
    if (c == '[') return parse_container(ps, depth, false);
    if (c == '"') {
        char *text = parse_string_raw(ps);
        if (!text) return NULL;
        JsonValue *value = new_value(JSON_STRING);
        if (!value) {
            free(text);
            return fail(ps, "Out of memory");
        }
        value->text = text;
        return value;
    }
    if (c == '-' || isdigit((unsigned char)c)) return parse_number(ps);
    JsonValue *value = NULL;
    if (literal(ps, "true") || literal(ps, "false")) {
        value = new_value(JSON_BOOL);
        if (value) value->boolean = ps->p[-1] == 'e' && ps->p[-2] == 'u';
    } else if (literal(ps, "null")) {
        value = new_value(JSON_NULL);
    } else {
        return fail(ps, "Unexpected character");
    }
    return value ? value : fail(ps, "Out of memory");
}

JsonValue *json_parse(const char *text, size_t len, char *error, size_t error_size)
{
    Parser ps = {text, text + len, text, error, error_size, false};
    JsonValue *value = parse_value(&ps, 0);
    if (!value) return NULL;
    skip_space(&ps);
    if (ps.p != ps.end) {
        json_free(value);
        fail(&ps, "Unexpected text after the value");
        return NULL;
    }
    return value;
}

void json_free(JsonValue *value)
{
    if (!value) return;
    for (size_t i = 0; i < value->count; i++) json_free(value->items[i]);
    free(value->items);
    free(value->text);
    free(value->key);
    free(value);
}

const JsonValue *json_get(const JsonValue *object, const char *key)
{
    if (!object || object->type != JSON_OBJECT) return NULL;
    for (size_t i = 0; i < object->count; i++) {
        if (strcmp(object->items[i]->key, key) == 0) return object->items[i];
    }
    return NULL;
}

const char *json_get_string(const JsonValue *object, const char *key)
{
    const JsonValue *value = json_get(object, key);
    return value && value->type == JSON_STRING ? value->text : NULL;
}
