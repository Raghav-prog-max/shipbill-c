#ifndef SHIPBILL_HTTP_H
#define SHIPBILL_HTTP_H

/*
 * A minimal HTTP/1.1 server for a single local user: one connection at a time, Connection: close, bodies up to
 * 1 MB. It listens on 127.0.0.1 only and is not meant to face a network.
 *
 * Two checks keep other websites in the same browser from using it:
 *  - the Host header must be localhost or 127.0.0.1 (stops DNS-rebinding pages from reading the API);
 *  - requests that change data must send Content-Type: application/json. A cross-site page can only send that
 *    after a CORS preflight, which this server never approves.
 */

#include <stdbool.h>
#include <stddef.h>

#include "json.h"

#define HTTP_MAX_BODY (1024 * 1024)

typedef struct {
    char method[8];
    char path[512];  /* decoded path without the query string */
    char query[512]; /* raw query string, without '?' */
    char host[128];
    char content_type[128];
    Buf body;
} HttpRequest;

typedef struct {
    int status;
    const char *content_type;
    char extra_headers[256]; /* complete header lines ending in \r\n, e.g. Content-Disposition */
    Buf body;
} HttpResponse;

typedef void (*HttpHandler)(const HttpRequest *request, HttpResponse *response, void *context);

/* Serves until the process is stopped. Returns false (with a message on stderr) when it cannot listen. */
bool http_serve(int port, HttpHandler handler, void *context);

/* A decoded query parameter ("q=blue+harbor" -> "blue harbor"). False when absent. */
bool http_query_param(const HttpRequest *request, const char *name, char *out, size_t size);

const char *http_status_text(int status);

#endif
