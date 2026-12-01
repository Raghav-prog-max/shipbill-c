#include "http.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shipbill/text.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET Socket;
#define BAD_SOCKET INVALID_SOCKET
#define close_socket closesocket
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
typedef int Socket;
#define BAD_SOCKET (-1)
#define close_socket close
#endif

#define MAX_HEADER 16384
#define READ_TIMEOUT_MS 5000

const char *http_status_text(int status)
{
    switch (status) {
    case 200: return "OK";
    case 201: return "Created";
    case 204: return "No Content";
    case 400: return "Bad Request";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 413: return "Payload Too Large";
    case 415: return "Unsupported Media Type";
    case 422: return "Unprocessable Entity";
    case 500: return "Internal Server Error";
    default: return "Unknown";
    }
}

/* ---- Decoding -------------------------------------------------------------------------------------------------- */

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    c = (char)tolower((unsigned char)c);
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

/* Percent-decodes `in` (at most `len` bytes) into `out`. '+' becomes a space when `plus` is set (query strings). */
static void url_decode(const char *in, size_t len, char *out, size_t size, bool plus)
{
    size_t o = 0;
    for (size_t i = 0; i < len && o + 1 < size; i++) {
        if (in[i] == '%' && i + 2 < len && hex_digit(in[i + 1]) >= 0 && hex_digit(in[i + 2]) >= 0) {
            char c = (char)(hex_digit(in[i + 1]) * 16 + hex_digit(in[i + 2]));
            out[o++] = c ? c : ' '; /* never let %00 cut the string short */
            i += 2;
        } else if (plus && in[i] == '+') {
            out[o++] = ' ';
        } else {
            out[o++] = in[i];
        }
    }
    out[o] = '\0';
}

bool http_query_param(const HttpRequest *request, const char *name, char *out, size_t size)
{
    size_t name_len = strlen(name);
    const char *p = request->query;
    while (*p) {
        const char *end = strchr(p, '&');
        if (!end) end = p + strlen(p);
        if ((size_t)(end - p) > name_len && strncmp(p, name, name_len) == 0 && p[name_len] == '=') {
            url_decode(p + name_len + 1, (size_t)(end - p - (ptrdiff_t)name_len - 1), out, size, true);
            return true;
        }
        p = *end ? end + 1 : end;
    }
    return false;
}

/* ---- Socket I/O ------------------------------------------------------------------------------------------------ */

static void set_timeout(Socket s)
{
#ifdef _WIN32
    DWORD ms = READ_TIMEOUT_MS;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&ms, sizeof ms);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&ms, sizeof ms);
#else
    struct timeval tv = {READ_TIMEOUT_MS / 1000, 0};
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
#endif
}

static bool send_all(Socket s, const char *data, size_t len)
{
    while (len > 0) {
        int chunk = len > 65536 ? 65536 : (int)len;
        int sent = (int)send(s, data, chunk, 0);
        if (sent <= 0) return false;
        data += sent;
        len -= (size_t)sent;
    }
    return true;
}

static void respond(Socket s, const HttpResponse *response)
{
    char head[768];
    size_t body_len = response->body.failed ? 0 : response->body.len;
    int len = snprintf(head, sizeof head,
                       "HTTP/1.1 %d %s\r\n"
                       "Content-Type: %s\r\n"
                       "Content-Length: %zu\r\n"
                       "Connection: close\r\n"
                       "Cache-Control: no-store\r\n"
                       "X-Content-Type-Options: nosniff\r\n"
                       "%s\r\n",
                       response->status, http_status_text(response->status),
                       response->content_type ? response->content_type : "text/plain; charset=utf-8", body_len,
                       response->extra_headers);
    if (len < 0 || (size_t)len >= sizeof head) return;
    if (send_all(s, head, (size_t)len) && body_len) send_all(s, response->body.data, body_len);
}

static void respond_error(Socket s, int status, const char *message)
{
    HttpResponse response = {status, "application/json", "", {0}};
    buf_puts(&response.body, "{\"error\":");
    json_string(&response.body, message);
    buf_puts(&response.body, "}");
    respond(s, &response);
    buf_free(&response.body);
}

/* Copies a header's value (case-insensitive name) out of the raw header block. */
static void header_value(const char *headers, const char *name, char *out, size_t size)
{
    out[0] = '\0';
    size_t name_len = strlen(name);
    for (const char *line = strstr(headers, "\r\n"); line; line = strstr(line + 2, "\r\n")) {
        const char *start = line + 2;
        bool match = true;
        for (size_t i = 0; i < name_len && match; i++) {
            match = tolower((unsigned char)start[i]) == tolower((unsigned char)name[i]);
        }
        if (!match || start[name_len] != ':') continue;
        const char *value = start + name_len + 1;
        while (*value == ' ' || *value == '\t') value++;
        const char *end = strstr(value, "\r\n");
        size_t len = end ? (size_t)(end - value) : strlen(value);
        if (len >= size) len = size - 1;
        memcpy(out, value, len);
        out[len] = '\0';
        return;
    }
}

/* Local names only: blocks DNS-rebinding pages that point their own hostname at 127.0.0.1. */
static bool host_is_local(const char *host)
{
    char name[128];
    text_copy(name, sizeof name, host);
    char *colon = strrchr(name, ':');
    if (colon && name[0] != '[') *colon = '\0';
    return text_equals_ci(name, "localhost") || strcmp(name, "127.0.0.1") == 0;
}

static void handle_connection(Socket s, HttpHandler handler, void *context)
{
    char *head = malloc(MAX_HEADER + 1);
    if (!head) return;
    size_t got = 0;
    char *header_end = NULL;
    while (!header_end && got < MAX_HEADER) {
        int n = (int)recv(s, head + got, (int)(MAX_HEADER - got), 0);
        if (n <= 0) break;
        got += (size_t)n;
        head[got] = '\0';
        header_end = strstr(head, "\r\n\r\n");
    }
    if (!header_end) {
        if (got) respond_error(s, 400, "Request headers too large or incomplete");
        free(head);
        return;
    }
    *header_end = '\0';

    HttpRequest request;
    memset(&request, 0, sizeof request);
    char target[1024];
    if (sscanf(head, "%7s %1023s", request.method, target) != 2) {
        respond_error(s, 400, "Malformed request line");
        free(head);
        return;
    }
    char *question = strchr(target, '?');
    if (question) {
        text_copy(request.query, sizeof request.query, question + 1);
        *question = '\0';
    }
    url_decode(target, strlen(target), request.path, sizeof request.path, false);
    header_value(head, "Host", request.host, sizeof request.host);
    header_value(head, "Content-Type", request.content_type, sizeof request.content_type);
    char length_text[32];
    header_value(head, "Content-Length", length_text, sizeof length_text);
    long length = text_is_digits(length_text) ? strtol(length_text, NULL, 10) : 0;

    if (!host_is_local(request.host)) {
        respond_error(s, 403, "Open this app at http://localhost");
        free(head);
        return;
    }
    if (length > HTTP_MAX_BODY) {
        respond_error(s, 413, "Request body is larger than 1 MB");
        free(head);
        return;
    }
    bool changes_data = strcmp(request.method, "GET") != 0 && strcmp(request.method, "HEAD") != 0;
    /* Even without a body: an HTML form on another site could otherwise POST here with no preflight. */
    if (changes_data && strncmp(request.content_type, "application/json", 16) != 0) {
        respond_error(s, 415, "Send the request body as application/json");
        free(head);
        return;
    }

    /* Whatever followed the headers in the last read is the start of the body. */
    char *body_start = header_end + 4;
    size_t already = got - (size_t)(body_start - head);
    if (already > (size_t)length) already = (size_t)length;
    buf_append(&request.body, body_start, already);
    while (request.body.len < (size_t)length && !request.body.failed) {
        char chunk[8192];
        size_t want = (size_t)length - request.body.len;
        int n = (int)recv(s, chunk, (int)(want < sizeof chunk ? want : sizeof chunk), 0);
        if (n <= 0) break;
        buf_append(&request.body, chunk, (size_t)n);
    }
    free(head);
    if (request.body.len < (size_t)length) {
        respond_error(s, 400, "Request body was cut short");
        buf_free(&request.body);
        return;
    }
    if (!request.body.data) buf_append(&request.body, "", 0);

    HttpResponse response;
    memset(&response, 0, sizeof response);
    response.status = 200;
    handler(&request, &response, context);
    if (response.body.failed) {
        buf_free(&response.body);
        respond_error(s, 500, "Out of memory");
    } else {
        respond(s, &response);
    }
    printf("%s %s -> %d\n", request.method, request.path, response.status);
    fflush(stdout);
    buf_free(&response.body);
    buf_free(&request.body);
}

bool http_serve(int port, HttpHandler handler, void *context)
{
#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        fprintf(stderr, "shipbill-web: cannot start Winsock\n");
        return false;
    }
#else
    signal(SIGPIPE, SIG_IGN); /* a browser closing early must not kill the server */
#endif

    Socket listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listener == BAD_SOCKET) {
        fprintf(stderr, "shipbill-web: cannot create a socket\n");
        return false;
    }
#ifndef _WIN32
    int yes = 1; /* allow a quick restart; on Windows the same option would let another program share the port */
    setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
#endif

    struct sockaddr_in address;
    memset(&address, 0, sizeof address);
    address.sin_family = AF_INET;
    address.sin_port = htons((unsigned short)port);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(listener, (struct sockaddr *)&address, sizeof address) != 0 || listen(listener, 16) != 0) {
        fprintf(stderr, "shipbill-web: cannot listen on port %d (is it already in use? try --port)\n", port);
        close_socket(listener);
        return false;
    }

    printf("shipbill is running at http://localhost:%d  (Ctrl-C to stop)\n", port);
    fflush(stdout);
    for (;;) {
        Socket client = accept(listener, NULL, NULL);
        if (client == BAD_SOCKET) continue;
        set_timeout(client);
        handle_connection(client, handler, context);
        close_socket(client);
    }
}
