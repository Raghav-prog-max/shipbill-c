/* Unit tests for the backend library. No framework: each CHECK records a failure and the run continues. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shipbill/dec.h"
#include "shipbill/flatfile.h"
#include "shipbill/rules.h"
#include "shipbill/seed.h"
#include "shipbill/store.h"
#include "shipbill/text.h"
#include "shipbill/validate.h"

static int checks, failures;

#define CHECK(cond)                                                                                                  \
    do {                                                                                                             \
        checks++;                                                                                                    \
        if (!(cond)) {                                                                                               \
            failures++;                                                                                              \
            fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond);                                 \
        }                                                                                                            \
    } while (0)

#define CHECK_STR(actual, expected)                                                                                  \
    do {                                                                                                             \
        checks++;                                                                                                    \
        const char *a_ = (actual), *e_ = (expected);                                                                 \
        if (strcmp(a_, e_) != 0) {                                                                                   \
            failures++;                                                                                              \
            fprintf(stderr, "%s:%d: got \"%s\", expected \"%s\"\n", __FILE__, __LINE__, a_, e_);                     \
        }                                                                                                            \
    } while (0)

/* ---- Helpers --------------------------------------------------------------------------------------------------- */

static Dec D(const char *text)
{
    Dec value = 0;
    if (dec_parse(text, &value) != DEC_OK) {
        fprintf(stderr, "test setup: bad number %s\n", text);
        abort();
    }
    return value;
}

static void set(const FieldSet *fields, void *record, const char *key, const char *value)
{
    char error[96];
    const FieldDesc *f = field_find(fields, key);
    if (!f || !field_set(f, record, value, error, sizeof error)) {
        fprintf(stderr, "test setup: %s.%s=%s failed\n", fields->name, key, value);
        abort();
    }
}

/* True when validation reports an issue of `level` whose location contains `where` and message contains `text`. */
static bool has_issue(const Bill *bill, IssueLevel level, const char *where, const char *text)
{
    IssueList issues = {0};
    validate_bill(bill, &issues);
    bool found = false;
    for (size_t i = 0; i < issues.count && !found; i++) {
        const Issue *issue = &issues.items[i];
        found = issue->level == level && strstr(issue->where, where) && strstr(issue->message, text);
    }
    if (!found) {
        fprintf(stderr, "  expected %s at '%s' containing '%s'; got:\n", level == ISSUE_ERROR ? "error" : "warning",
                where, text);
        for (size_t i = 0; i < issues.count; i++) {
            fprintf(stderr, "    %s: %s\n", issues.items[i].where, issues.items[i].message);
        }
    }
    issue_list_free(&issues);
    return found;
}

static size_t error_count(const Bill *bill)
{
    IssueList issues = {0};
    size_t errors = validate_bill(bill, &issues);
    issue_list_free(&issues);
    return errors;
}

/* A fresh store holding the three sample bills. */
static BillStore seeded(void)
{
    BillStore store;
    store_init(&store);
    if (!seed_store(&store)) abort();
    return store;
}

/* ---- Decimal numbers ------------------------------------------------------------------------------------------- */

static void test_dec_parse(void)
{
    Dec v;
    CHECK(dec_parse("3.831", &v) == DEC_OK && v == 38310);
    CHECK(dec_parse("-0.5", &v) == DEC_OK && v == -5000);
    CHECK(dec_parse(".25", &v) == DEC_OK && v == 2500);
    CHECK(dec_parse(" 16000 ", &v) == DEC_OK && v == dec_from_int(16000));
    CHECK(dec_parse("1.50000", &v) == DEC_OK && v == 15000);
    CHECK(dec_parse("", &v) == DEC_EMPTY);
    CHECK(dec_parse("1,000", &v) == DEC_INVALID);
    CHECK(dec_parse("1e3", &v) == DEC_INVALID);
    CHECK(dec_parse("-", &v) == DEC_INVALID);
    CHECK(dec_parse("1.23456", &v) == DEC_TOO_PRECISE);
    CHECK(dec_parse("100000000000000", &v) == DEC_TOO_LARGE);
    CHECK(dec_parse("99999999999999.9999", &v) == DEC_OK && v == DEC_MAX);
}

static void test_dec_format(void)
{
    char out[48];
    dec_to_text(D("34.6"), out, sizeof out);
    CHECK_STR(out, "34.6");
    dec_to_text(D("16000"), out, sizeof out);
    CHECK_STR(out, "16000");
    dec_to_text(D("-0.0005"), out, sizeof out);
    CHECK_STR(out, "-0.0005");

    dec_format(D("16875"), 2, true, out, sizeof out);
    CHECK_STR(out, "16,875.00");
    dec_format(D("1234567.891"), 2, true, out, sizeof out);
    CHECK_STR(out, "1,234,567.89");
    dec_format(D("0.125"), 2, false, out, sizeof out);
    CHECK_STR(out, "0.13"); /* half away from zero */
    dec_format(D("-0.125"), 2, false, out, sizeof out);
    CHECK_STR(out, "-0.13");
    dec_format(D("-0.001"), 2, false, out, sizeof out);
    CHECK_STR(out, "0.00"); /* no "-0.00" */
    dec_format(D("999.5"), 0, true, out, sizeof out);
    CHECK_STR(out, "1,000");
}

static void test_dec_arithmetic(void)
{
    Dec v;
    CHECK(dec_mul(D("51"), D("3.831"), &v) && v == D("195.381"));
    CHECK(dec_mul(D("16000"), D("1.12"), &v) && v == D("17920"));
    CHECK(dec_mul(D("0.0001"), D("0.5"), &v) && v == D("0.0001")); /* 0.00005 rounds up */
    CHECK(dec_mul(D("-2.5"), D("4"), &v) && v == D("-10"));
    CHECK(dec_mul(D("0.1"), D("0.2"), &v) && v == D("0.02")); /* exact, unlike binary floating point */
    CHECK(!dec_mul(D("99999999"), D("99999999"), &v));           /* overflow is reported, not wrapped */
    CHECK(dec_add(D("0.1"), D("0.2"), &v) && v == D("0.3"));
    CHECK(!dec_add(DEC_MAX, D("1"), &v));
}

/* ---- Text and dates -------------------------------------------------------------------------------------------- */

static void test_text(void)
{
    CHECK(date_is_valid("2024-02-29"));
    CHECK(!date_is_valid("2026-02-29"));
    CHECK(!date_is_valid("2026-13-01"));
    CHECK(!date_is_valid("2026-1-01"));
    CHECK(!date_is_valid("01-01-2026"));
    CHECK(date_is_valid("2000-02-29") && !date_is_valid("1900-02-29"));

    char buffer[8];
    CHECK(!text_copy(buffer, sizeof buffer, "too long for it"));
    CHECK_STR(buffer, "too lon");
    CHECK(text_contains_ci("Aarav Textiles", "TEXT"));
    CHECK(!text_contains_ci("Aarav", "Blue"));
}

/* ---- Domain rules ---------------------------------------------------------------------------------------------- */

static void test_rules(void)
{
    char country[3];
    port_country("INMUN1", country);
    CHECK_STR(country, "IN");
    port_country("x", country);
    CHECK_STR(country, "");

    Bill bill;
    bill_init(&bill);
    set(&BILL_FIELDS, &bill, "destination_port", "USMSY");
    CHECK_STR(discharge_port_of(&bill), "USMSY");
    set(&BILL_FIELDS, &bill, "discharge_port", "USLAX");
    CHECK_STR(discharge_port_of(&bill), "USLAX");

    /* An entered item total wins over quantity x price; a declared invoice total wins over the items. */
    Invoice *usd = invoice_list_push(&bill.invoices);
    invoice_init(usd);
    Item *item = item_list_push(&usd->items);
    item_init(item);
    set(&ITEM_FIELDS, item, "quantity", "51");
    set(&ITEM_FIELDS, item, "unit_price", "3.831");
    Dec total;
    CHECK(item_line_total(item, &total) && total == D("195.381"));
    set(&ITEM_FIELDS, item, "line_total", "200");
    CHECK(item_line_total(item, &total) && total == D("200"));
    set(&INVOICE_FIELDS, usd, "declared_total", "250");
    CHECK(invoice_total(usd, &total) && total == D("250"));

    /* Totals are only added up per currency. */
    Invoice *eur = invoice_list_push(&bill.invoices);
    invoice_init(eur);
    set(&INVOICE_FIELDS, eur, "currency", "EUR");
    set(&INVOICE_FIELDS, eur, "declared_total", "1280");
    Invoice *usd2 = invoice_list_push(&bill.invoices);
    invoice_init(usd2);
    set(&INVOICE_FIELDS, usd2, "declared_total", "16625");
    char text[96];
    bill_totals_text(&bill, text, sizeof text);
    CHECK_STR(text, "USD 16,875.00 + EUR 1,280.00");

    /* Listed containers win over the typed count. */
    set(&BILL_FIELDS, &bill, "container_count", "3");
    CHECK(container_count(&bill) == 3);
    Container *container = container_list_push(&bill.containers);
    set(&CONTAINER_FIELDS, container, "number", "CSQU3054383");
    CHECK(container_count(&bill) == 1);

    CHECK(scheme_needs_incentive_details("19"));
    CHECK(scheme_needs_incentive_details("RD"));
    CHECK(!scheme_needs_incentive_details("00"));
    bill_free(&bill);
}

static void test_container_numbers(void)
{
    CHECK(container_number_is_valid("CSQU3054383")); /* the ISO 6346 worked example */
    CHECK(container_number_is_valid("MSKU4471025"));
    CHECK(!container_number_is_valid("MSKU4471023")); /* the web app's sample: wrong check digit */
    CHECK(container_check_digit("MSKU4471023") == 5);
    CHECK(!container_number_is_valid("MSKA4471025")); /* category must be U, J or Z */
    CHECK(!container_number_is_valid("MSKU447102"));
    CHECK(container_check_digit("12345") == -1);
}

/* ---- Field parsing --------------------------------------------------------------------------------------------- */

static void test_fields(void)
{
    Bill bill;
    bill_init(&bill);
    char error[96];
    const FieldDesc *packages = field_find(&BILL_FIELDS, "total_packages");
    CHECK(!field_set(packages, &bill, "12.5", error, sizeof error));
    CHECK_STR(error, "Use a whole number");
    CHECK(!field_set(packages, &bill, "-1", error, sizeof error));
    CHECK(field_set(packages, &bill, "12", error, sizeof error) && bill.total_packages.set);
    CHECK(field_set(packages, &bill, "  ", error, sizeof error) && !bill.total_packages.set);

    const FieldDesc *job = field_find(&BILL_FIELDS, "job_number");
    CHECK(!field_set(job, &bill, "20A1", error, sizeof error));
    const FieldDesc *date = field_find(&BILL_FIELDS, "job_date");
    CHECK(!field_set(date, &bill, "2026-02-30", error, sizeof error));
    const FieldDesc *port = field_find(&BILL_FIELDS, "loading_port");
    CHECK(field_set(port, &bill, " inmun1 ", error, sizeof error));
    CHECK_STR(bill.loading_port, "INMUN1"); /* codes are trimmed and upper-cased */
    CHECK(!field_set(port, &bill, "TOOLONGCODE", error, sizeof error));
    CHECK_STR(bill.loading_port, "INMUN1"); /* a rejected value leaves the old one */

    Item item;
    item_init(&item);
    const FieldDesc *quantity = field_find(&ITEM_FIELDS, "quantity");
    CHECK(!field_set(quantity, &item, "0", error, sizeof error));
    CHECK_STR(error, "Enter a number above zero");

    char out[32];
    field_get(field_find(&INVOICE_FIELDS, "buyer_is_consignee"), &(Invoice){.buyer_is_consignee = true}, out,
              sizeof out);
    CHECK_STR(out, "yes");
    bill_free(&bill);
}

/* ---- Validation ------------------------------------------------------------------------------------------------ */

static void test_sample_bills_are_valid(void)
{
    BillStore store = seeded();
    CHECK(store.count == 3);
    for (size_t i = 0; i < store.count; i++) {
        IssueList issues = {0};
        validate_bill(&store.items[i], &issues);
        CHECK(issues.count == 0);
        for (size_t j = 0; j < issues.count; j++) {
            fprintf(stderr, "  bill %d: %s: %s\n", store.items[i].id, issues.items[j].where, issues.items[j].message);
        }
        issue_list_free(&issues);
    }
    store_free(&store);
}

static void test_validation_rules(void)
{
    BillStore store = seeded();
    Bill *bill = store_find(&store, 3000);
    Invoice *invoice = &bill->invoices.items[0];
    Item *item = &invoice->items.items[0];

    set(&BILL_FIELDS, bill, "net_weight", "40");
    CHECK(has_issue(bill, ISSUE_ERROR, "Net weight", "more than the gross"));
    set(&BILL_FIELDS, bill, "net_weight", "23.5");

    set(&BILL_FIELDS, bill, "rbi_waiver_number", "RBI/1");
    CHECK(has_issue(bill, ISSUE_ERROR, "RBI waiver date", "Enter the date"));
    set(&BILL_FIELDS, bill, "rbi_waiver_number", "");

    set(&BILL_FIELDS, bill, "exporter_branch_id", "2003");
    CHECK(has_issue(bill, ISSUE_ERROR, "Exporter branch", "does not belong"));
    set(&BILL_FIELDS, bill, "exporter_branch_id", "1001");

    set(&BILL_FIELDS, bill, "loading_port", "USMSY"); /* a foreign port cannot be the Indian port of loading */
    CHECK(has_issue(bill, ISSUE_ERROR, "Port of loading", "not a known port of loading"));
    set(&BILL_FIELDS, bill, "loading_port", "INMUN1");

    set(&INVOICE_FIELDS, invoice, "freight_rate", "2");
    set(&INVOICE_FIELDS, invoice, "freight_amount", "100");
    CHECK(has_issue(bill, ISSUE_ERROR, "Freight", "rate or an amount, not both"));
    set(&INVOICE_FIELDS, invoice, "freight_amount", "");

    set(&INVOICE_FIELDS, invoice, "buyer_is_consignee", "no");
    CHECK(has_issue(bill, ISSUE_ERROR, "Invoice 1 > Buyer", "Choose the buyer"));
    set(&INVOICE_FIELDS, invoice, "buyer_id", "1000");
    set(&INVOICE_FIELDS, invoice, "buyer_branch_id", "2004");
    CHECK(error_count(bill) == 0);
    set(&INVOICE_FIELDS, invoice, "buyer_is_consignee", "yes");

    set(&ITEM_FIELDS, item, "ritc_code", "6109100");
    CHECK(has_issue(bill, ISSUE_ERROR, "Item 1 > ITC(HS) code", "8-digit"));
    set(&ITEM_FIELDS, item, "ritc_code", "61091000");

    set(&ITEM_FIELDS, item, "igst_status", "P");
    CHECK(has_issue(bill, ISSUE_ERROR, "Taxable value", "Required when IGST is paid"));
    set(&ITEM_FIELDS, item, "igst_status", "LUT");
    set(&ITEM_FIELDS, item, "igst_amount", "10");
    CHECK(has_issue(bill, ISSUE_ERROR, "IGST amount", "Only applies"));
    set(&ITEM_FIELDS, item, "igst_amount", "");

    Invoice *second = invoice_list_push(&bill->invoices);
    invoice_init(second);
    set(&INVOICE_FIELDS, second, "number", "ex/2081/2026");
    CHECK(has_issue(bill, ISSUE_ERROR, "Invoice 2 > Invoice number", "already used by invoice 1"));
    CHECK(has_issue(bill, ISSUE_ERROR, "Invoice 2 > Items", "at least one item"));
    invoice_list_remove(&bill->invoices, 1);

    set(&INVOICE_FIELDS, &bill->invoices.items[0], "declared_total", "100");
    CHECK(has_issue(bill, ISSUE_WARNING, "Invoice total", "items add up to 195.38"));
    set(&INVOICE_FIELDS, &bill->invoices.items[0], "declared_total", "");

    CHECK(error_count(bill) == 0);
    store_free(&store);
}

static void test_container_and_packing_rules(void)
{
    BillStore store = seeded();
    Bill *bill = store_find(&store, 3001);

    set(&CONTAINER_FIELDS, &bill->containers.items[0], "number", "MSKU4471023");
    CHECK(has_issue(bill, ISSUE_ERROR, "Container 1 > Container number", "Check digit should be 5"));
    set(&CONTAINER_FIELDS, &bill->containers.items[0], "number", "MSKU4471025");

    Container *twin = container_list_push(&bill->containers);
    set(&CONTAINER_FIELDS, twin, "number", "MSKU4471025");
    CHECK(has_issue(bill, ISSUE_ERROR, "Container 2", "Already listed"));
    container_list_remove(&bill->containers, 1);

    PackingRange *overlap = packing_list_push(&bill->packing);
    set(&PACKING_FIELDS, overlap, "from", "600");
    set(&PACKING_FIELDS, overlap, "to", "700");
    CHECK(has_issue(bill, ISSUE_ERROR, "Packing range 2", "Overlaps packing range 1"));
    set(&PACKING_FIELDS, overlap, "from", "641");
    CHECK(has_issue(bill, ISSUE_WARNING, "Total packages", "cover 700 package(s)"));
    set(&PACKING_FIELDS, overlap, "from", "800");
    CHECK(has_issue(bill, ISSUE_ERROR, "Package to", "Cannot be lower"));
    packing_list_remove(&bill->packing, 1);

    container_list_remove(&bill->containers, 0);
    CHECK(has_issue(bill, ISSUE_WARNING, "Containers", "containerised but no containers"));

    CHECK(store_delete(&store, 3001) && !store_find(&store, 3001) && store.count == 2);
    store_free(&store);
}

static void test_empty_bill(void)
{
    BillStore store;
    store_init(&store);
    Bill *bill = store_add(&store);
    CHECK(bill->id == STORE_FIRST_ID);
    CHECK(has_issue(bill, ISSUE_ERROR, "Exporter", "Required"));
    CHECK(has_issue(bill, ISSUE_ERROR, "Port of loading", "Required"));
    CHECK(has_issue(bill, ISSUE_ERROR, "Invoices", "at least one invoice"));
    store_free(&store);
}

/* ---- Storage --------------------------------------------------------------------------------------------------- */

/* Writes a store to a temporary stream and returns the text (caller frees). */
static char *serialize(const BillStore *store)
{
    FILE *file = tmpfile();
    if (!file) abort();
    store_write(store, file);
    long size = ftell(file);
    rewind(file);
    char *text = calloc((size_t)size + 1, 1);
    if (!text || fread(text, 1, (size_t)size, file) != (size_t)size) abort();
    fclose(file);
    return text;
}

static bool deserialize(BillStore *store, const char *text, char *error, size_t error_size)
{
    FILE *file = tmpfile();
    if (!file) abort();
    fputs(text, file);
    rewind(file);
    store_init(store);
    bool ok = store_read(store, file, error, error_size);
    fclose(file);
    return ok;
}

static void test_store_round_trip(void)
{
    BillStore store = seeded();
    /* A value with characters the file format must escape or could misread. */
    Bill *bill = store_find(&store, 3000);
    text_copy(bill->marks, sizeof bill->marks, "LINE ONE\nLINE TWO \\ [x] a=b");

    char *first = serialize(&store);
    BillStore loaded;
    char error[200] = "";
    CHECK(deserialize(&loaded, first, error, sizeof error));
    CHECK_STR(error, "");
    CHECK(loaded.count == 3 && loaded.next_id == store.next_id);
    CHECK_STR(store_find(&loaded, 3000)->marks, "LINE ONE\nLINE TWO \\ [x] a=b");
    CHECK(store_find(&loaded, 3002)->invoices.items[0].items.count == 2);
    CHECK(store_find(&loaded, 3001)->packing.items[0].to.value == D("640"));

    char *second = serialize(&loaded);
    CHECK_STR(second, first); /* write -> read -> write is stable */

    free(first);
    free(second);
    store_free(&loaded);
    store_free(&store);
}

static void test_store_errors(void)
{
    BillStore store;
    char error[200];

    CHECK(!deserialize(&store, "version=1\n[bill]\nid=1\ncolour=red\n", error, sizeof error));
    CHECK_STR(error, "Line 4: Unknown key");
    store_free(&store);

    CHECK(!deserialize(&store, "version=1\n[bill]\nid=1\ngross_weight=-3\n", error, sizeof error));
    CHECK_STR(error, "Line 4: Cannot be negative");
    store_free(&store);

    CHECK(!deserialize(&store, "version=1\n[item]\n", error, sizeof error));
    CHECK_STR(error, "Line 2: A [bill] section must come first");
    store_free(&store);

    CHECK(!deserialize(&store, "version=1\n[bill]\nid=7\n[bill]\nid=7\n", error, sizeof error));
    CHECK_STR(error, "Bill id 7 appears twice");
    store_free(&store);

    CHECK(!deserialize(&store, "[bill]\nid=1\n", error, sizeof error));
    store_free(&store);

    /* next_id never falls behind the ids already used. */
    CHECK(deserialize(&store, "version=1\nnext_id=5\n[bill]\nid=40\n", error, sizeof error));
    CHECK(store.next_id == 41);
    store_free(&store);
}

static void test_store_files(void)
{
    const char *path = "shipbill_test.db";
    remove(path);
    BillStore store;
    bool missing = false;
    char error[256];
    CHECK(store_load(&store, path, &missing, error, sizeof error) && missing && store.count == 0);

    seed_store(&store);
    CHECK(store_save(&store, path, error, sizeof error));
    CHECK(store_save(&store, path, error, sizeof error)); /* replacing an existing file works too */
    store_free(&store);

    CHECK(store_load(&store, path, &missing, error, sizeof error) && !missing && store.count == 3);
    store_free(&store);
    remove(path);
}

/* ---- Flat file ------------------------------------------------------------------------------------------------- */

static char *flat_file_text(const Bill *bill)
{
    FILE *file = tmpfile();
    if (!file) abort();
    flatfile_write(bill, file);
    long size = ftell(file);
    rewind(file);
    char *text = calloc((size_t)size + 1, 1);
    if (!text || fread(text, 1, (size_t)size, file) != (size_t)size) abort();
    fclose(file);
    return text;
}

static void test_flat_file(void)
{
    BillStore store = seeded();
    Bill *bill = store_find(&store, 3000);

    char name[64];
    flatfile_name(bill, name, sizeof name);
    CHECK_STR(name, "shipping_bill_2081.sb");

    char *text = flat_file_text(bill);
    CHECK(strncmp(text, "HREC*ZZ*INMUN1*ZZ*ICEGATE*01*SB*1.0*\r\n", 38) == 0);
    CHECK(strstr(text, "<R>F^1000^2081^2026-09-18^1000^1001^2002^INMUN1^USMSY^USMSY^^P^34.6^23.5^KG^12^\r\n"));
    CHECK(strstr(text, "<R>1^EX/2081/2026^2026-09-17^USD^FOB^2002^0^0\r\n"));
    CHECK(strstr(text, "<R>1^1^61091000^Cotton T-shirts^51^PCS^3.831^195.38^\r\n"));
    CHECK(!strstr(text, "<TABLE>PACKING")); /* no packing ranges, no table */
    CHECK(strstr(text, "TREC*ZZ*INMUN1*ZZ*ICEGATE*01*SB*1.0*\r\n"));
    free(text);

    /* '^' and line breaks inside values would break the format, so they become spaces. */
    text_copy(bill->marks, sizeof bill->marks, "A^B\r\nC");
    text = flat_file_text(bill);
    CHECK(strstr(text, "^KG^12^A B C\r\n"));
    free(text);

    text = flat_file_text(store_find(&store, 3001));
    CHECK(strstr(text, "<R>1^BHE/EXP/0412^2026-10-01^USD^CF^2030^1850^0\r\n"));
    CHECK(strstr(text, "<TABLE>PACKING\r\n<F>FROM_PKG^TO_PKG^PKG_CODE\r\n<R>1^640^BAG\r\n"));
    free(text);
    store_free(&store);
}

static void test_search(void)
{
    BillStore store = seeded();
    Bill *rice = store_find(&store, 3001);
    CHECK(bill_matches(rice, ""));
    CHECK(bill_matches(rice, "blue harbor"));
    CHECK(bill_matches(rice, "bhe/exp"));
    CHECK(bill_matches(rice, "AEJEA"));
    CHECK(bill_matches(rice, "3001"));
    CHECK(!bill_matches(rice, "Aarav"));
    store_free(&store);
}

int main(void)
{
    test_dec_parse();
    test_dec_format();
    test_dec_arithmetic();
    test_text();
    test_rules();
    test_container_numbers();
    test_fields();
    test_sample_bills_are_valid();
    test_validation_rules();
    test_container_and_packing_rules();
    test_empty_bill();
    test_store_round_trip();
    test_store_errors();
    test_store_files();
    test_flat_file();
    test_search();

    printf("%d checks, %d failed\n", checks, failures);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
