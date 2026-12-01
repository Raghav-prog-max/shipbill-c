/* Tests for the web frontend's JSON code and API routes. The handler is called directly; no sockets involved.
   Run from the project folder (the static-file tests read frontend/web/static). */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "api.h"
#include "json.h"
#include "shipbill/seed.h"

static int checks, failures;

#define CHECK(cond)                                                                                                  \
    do {                                                                                                             \
        checks++;                                                                                                    \
        if (!(cond)) {                                                                                               \
            failures++;                                                                                              \
            fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond);                                 \
        }                                                                                                            \
    } while (0)

/* ---- JSON ------------------------------------------------------------------------------------------------------ */

static JsonValue *parse(const char *text)
{
    char error[128];
    return json_parse(text, strlen(text), error, sizeof error);
}

static void test_json_parse(void)
{
    JsonValue *v = parse(" {\"a\": [1, -2.5e3, true, false, null], \"b\": {\"c\": \"d\"}} ");
    CHECK(v && v->type == JSON_OBJECT && v->count == 2);
    const JsonValue *a = json_get(v, "a");
    CHECK(a && a->type == JSON_ARRAY && a->count == 5);
    CHECK(a && strcmp(a->items[1]->text, "-2.5e3") == 0);
    CHECK(a && a->items[2]->boolean && !a->items[3]->boolean && a->items[4]->type == JSON_NULL);
    CHECK(strcmp(json_get_string(json_get(v, "b"), "c"), "d") == 0);
    CHECK(json_get(v, "missing") == NULL);
    json_free(v);

    v = parse("\"\"");
    CHECK(v && v->type == JSON_STRING && v->text[0] == '\0');
    json_free(v);

    v = parse("\"caf\\u00e9 \\ud83d\\udce6 \\\"q\\\" \\\\ \\n\"");
    CHECK(v && strcmp(v->text, "caf\xc3\xa9 \xf0\x9f\x93\xa6 \"q\" \\ \n") == 0);
    json_free(v);

    char error[128];
    CHECK(!json_parse("[1,]", 4, error, sizeof error));
    CHECK(!json_parse("{\"a\" 1}", 7, error, sizeof error));
    CHECK(!json_parse("\"open", 5, error, sizeof error));
    CHECK(!json_parse("[1] x", 5, error, sizeof error));
    CHECK(!json_parse("tru", 3, error, sizeof error));
    CHECK(strstr(error, "character 1") != NULL);

    char deep[100];
    memset(deep, '[', sizeof deep);
    CHECK(!json_parse(deep, sizeof deep, error, sizeof error)); /* nesting limit, not a stack overflow */
}

static void test_json_write(void)
{
    Buf out = {0};
    json_string(&out, "a\"b\\c\nd\x01");
    CHECK(strcmp(out.data, "\"a\\\"b\\\\c\\nd\\u0001\"") == 0);
    buf_free(&out);
}

/* ---- API ------------------------------------------------------------------------------------------------------- */

static WebApp app;

static HttpResponse call(const char *method, const char *target, const char *body)
{
    HttpRequest request;
    memset(&request, 0, sizeof request);
    snprintf(request.method, sizeof request.method, "%s", method);
    const char *question = strchr(target, '?');
    size_t path_len = question ? (size_t)(question - target) : strlen(target);
    snprintf(request.path, sizeof request.path, "%.*s", (int)path_len, target);
    if (question) snprintf(request.query, sizeof request.query, "%s", question + 1);
    buf_puts(&request.body, body ? body : "");

    HttpResponse response;
    memset(&response, 0, sizeof response);
    response.status = 200;
    api_handle(&request, &response, &app);
    buf_free(&request.body);
    if (!response.body.data) buf_puts(&response.body, "");
    return response;
}

static bool contains(const HttpResponse *response, const char *text)
{
    bool found = strstr(response->body.data, text) != NULL;
    if (!found) fprintf(stderr, "  response does not contain %s:\n  %.300s\n", text, response->body.data);
    return found;
}

static void test_api(void)
{
    HttpResponse r = call("GET", "/api/bills", NULL);
    CHECK(r.status == 200 && contains(&r, "\"id\":3002") && contains(&r, "\"totals\":\"EUR 14,800.00\""));
    buf_free(&r.body);

    r = call("GET", "/api/bills?q=blue+harbor", NULL);
    CHECK(contains(&r, "\"id\":3001") && !strstr(r.body.data, "\"id\":3000"));
    buf_free(&r.body);

    r = call("GET", "/api/bills/3000", NULL);
    CHECK(r.status == 200 && contains(&r, "\"_lineTotal\":\"195.38\"") && contains(&r, "\"errors\":0"));
    CHECK(contains(&r, "\"buyer_is_consignee\":true") && contains(&r, "\"gross_weight\":\"34.6\""));
    buf_free(&r.body);

    r = call("GET", "/api/reference", NULL);
    CHECK(r.status == 200 && contains(&r, "\"loadingPorts\":[{\"code\":\"INNSA1\"") && contains(&r, "\"ref\":\"exporter\""));
    buf_free(&r.body);

    /* A malformed value is refused with its path, and the stored bill is unchanged. */
    r = call("PUT", "/api/bills/3000", "{\"net_weight\":\"abc\",\"invoices\":[{\"items\":[{\"quantity\":\"-1\"}]}]}");
    CHECK(r.status == 422 && contains(&r, "\"path\":\"net_weight\"") &&
          contains(&r, "\"path\":\"invoices.0.items.0.quantity\""));
    buf_free(&r.body);
    CHECK(store_find(&app.store, 3000)->invoices.count == 1);

    r = call("PUT", "/api/bills/3000", "{not json");
    CHECK(r.status == 400);
    buf_free(&r.body);

    /* A good edit replaces the bill; computed keys like _lineTotal are ignored on the way in. */
    /* Empty strings clear fields (a decoder bug once read them as garbage and answered "Too long"). */
    r = call("PUT", "/api/bills/3000",
             "{\"job_number\":\"77\",\"job_date\":\"2026-11-30\",\"discharge_port\":\"\",\"seal_type\":\"\","
             "\"container_count\":\"\",\"_lineTotal\":\"x\",\"invoices\":[{\"number\":\"A1\","
             "\"buyer_is_consignee\":true,\"items\":[{\"quantity\":\"2\",\"unit_price\":\"0.5\"}]}]}");
    CHECK(r.status == 200 && contains(&r, "\"job_number\":\"77\"") && contains(&r, "\"_lineTotal\":\"1.00\""));
    CHECK(contains(&r, "\"level\":\"error\"")); /* now incomplete, so it has problems */
    buf_free(&r.body);
    Bill *edited = store_find(&app.store, 3000);
    CHECK(edited && strcmp(edited->job_number, "77") == 0 && strcmp(edited->created, "2026-09-18T08:00:00Z") == 0);

    r = call("POST", "/api/bills", "{}");
    CHECK(r.status == 201 && contains(&r, "\"id\":3003"));
    buf_free(&r.body);

    r = call("GET", "/api/bills/3001/flatfile", NULL);
    CHECK(r.status == 200 && strstr(r.extra_headers, "filename=\"shipping_bill_2094.sb\"") &&
          contains(&r, "<TABLE>PACKING"));
    buf_free(&r.body);

    r = call("DELETE", "/api/bills/3003", NULL);
    CHECK(r.status == 204);
    buf_free(&r.body);
    r = call("GET", "/api/bills/3003", NULL);
    CHECK(r.status == 404);
    buf_free(&r.body);

    r = call("PATCH", "/api/bills/3000", "{}");
    CHECK(r.status == 405);
    buf_free(&r.body);

    /* The saved file reloads with the edit in it. */
    BillStore reloaded;
    bool missing;
    char error[256];
    CHECK(store_load(&reloaded, app.db_path, &missing, error, sizeof error) && reloaded.count == 3);
    CHECK(strcmp(store_find(&reloaded, 3000)->job_number, "77") == 0);
    store_free(&reloaded);
}

static void test_static_files(void)
{
    HttpResponse r = call("GET", "/", NULL);
    CHECK(r.status == 200 && strstr(r.content_type, "text/html") && contains(&r, "<html"));
    buf_free(&r.body);
    r = call("GET", "/app.js", NULL);
    CHECK(r.status == 200 && strstr(r.content_type, "javascript"));
    buf_free(&r.body);
    r = call("GET", "/../../Makefile", NULL);
    CHECK(r.status == 404);
    buf_free(&r.body);
    r = call("GET", "/missing.css", NULL);
    CHECK(r.status == 404);
    buf_free(&r.body);
}

int main(void)
{
    test_json_parse();
    test_json_write();

    app.db_path = "shipbill_web_test.db";
    app.static_dir = "frontend/web/static";
    remove(app.db_path);
    store_init(&app.store);
    seed_store(&app.store);
    test_api();
    test_static_files();
    store_free(&app.store);
    remove(app.db_path);

    printf("%d web checks, %d failed\n", checks, failures);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
