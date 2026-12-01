#include "shipbill/flatfile.h"

#include <stdarg.h>
#include <string.h>

#include "shipbill/rules.h"
#include "shipbill/text.h"

#define CHA_ID "1000"
#define DEFAULT_PORT "INMUN1"

static const char *or_default(const char *value, const char *fallback)
{
    return text_is_blank(value) ? fallback : value;
}

/* '^' separates fields and line breaks separate records, so neither may appear inside a value. */
static void put_field(FILE *out, const char *value)
{
    bool in_run = false;
    for (; *value; value++) {
        bool separator = *value == '^' || *value == '\r' || *value == '\n';
        if (separator) {
            if (!in_run) fputc(' ', out);
        } else {
            fputc(*value, out);
        }
        in_run = separator;
    }
}

/* One "<R>a^b^c" record from `count` string values. */
static void put_record(FILE *out, int count, ...)
{
    va_list args;
    va_start(args, count);
    fputs("<R>", out);
    for (int i = 0; i < count; i++) {
        if (i) fputc('^', out);
        const char *value = va_arg(args, const char *);
        put_field(out, value ? value : "");
    }
    va_end(args);
    fputs("\r\n", out);
}

static void put_line(FILE *out, const char *text)
{
    fputs(text, out);
    fputs("\r\n", out);
}

static void dec_text(const OptDec *value, char *out, size_t size)
{
    if (value->set) {
        dec_to_text(value->value, out, size);
    } else {
        text_copy(out, size, "");
    }
}

static void int_text(int value, char *out, size_t size)
{
    if (value) {
        snprintf(out, size, "%d", value);
    } else {
        text_copy(out, size, "");
    }
}

static const char *job_number(const Bill *bill, char *buffer, size_t size)
{
    if (!text_is_blank(bill->job_number)) return bill->job_number;
    snprintf(buffer, size, "%d", bill->id);
    return buffer;
}

void flatfile_name(const Bill *bill, char *out, size_t size)
{
    char id[16];
    snprintf(out, size, "shipping_bill_%s.sb", job_number(bill, id, sizeof id));
}

static void write_header(const Bill *bill, FILE *out)
{
    char job[16], exporter[16], branch[16], consignee[16], gross[32], net[32], packages[32];
    int_text(bill->exporter_id, exporter, sizeof exporter);
    int_text(bill->exporter_branch_id, branch, sizeof branch);
    int_text(bill->consignee_id, consignee, sizeof consignee);
    dec_text(&bill->gross_weight, gross, sizeof gross);
    dec_text(&bill->net_weight, net, sizeof net);
    dec_text(&bill->total_packages, packages, sizeof packages);

    put_line(out, "<TABLE>SHIPPING_BILL");
    put_line(out, "<F>MESSAGE_TYPE^CHA_ID^JOB_NO^JOB_DATE^EXPORTER_ID^EXPORTER_BRANCH^CONSIGNEE_ID^LOADING_PORT"
                  "^DEST_PORT^DISCHARGE_PORT^SEAL_TYPE^NATURE_OF_CARGO^GROSS_WEIGHT^NET_WEIGHT^UOM^PACKAGES^MARKS");
    put_record(out, 17, "F", CHA_ID, job_number(bill, job, sizeof job), bill->job_date, exporter, branch, consignee,
               bill->loading_port, bill->destination_port, discharge_port_of(bill), bill->seal_type, bill->cargo_type,
               gross, net, or_default(bill->weight_unit, "KGS"), packages, bill->marks);
}

static void write_invoices(const Bill *bill, FILE *out)
{
    put_line(out, "<TABLE>INVOICE");
    put_line(out, "<F>INVOICE_SN^INVOICE_NO^INVOICE_DATE^CURRENCY^CONTRACT_TYPE^BUYER_ID^FREIGHT_AMOUNT"
                  "^INSURANCE_AMOUNT");
    for (size_t i = 0; i < bill->invoices.count; i++) {
        const Invoice *invoice = &bill->invoices.items[i];
        char serial[24], buyer[16], freight[32], insurance[32];
        int buyer_id, buyer_branch;
        invoice_buyer(bill, invoice, &buyer_id, &buyer_branch);
        snprintf(serial, sizeof serial, "%zu", i + 1);
        int_text(buyer_id, buyer, sizeof buyer);
        dec_text(&invoice->charges[CHARGE_FREIGHT].amount, freight, sizeof freight);
        dec_text(&invoice->charges[CHARGE_INSURANCE].amount, insurance, sizeof insurance);
        put_record(out, 8, serial, invoice->number, invoice->date, invoice->currency, invoice->contract_type, buyer,
                   or_default(freight, "0"), or_default(insurance, "0"));
    }

    put_line(out, "<TABLE>ITEM");
    put_line(out, "<F>INVOICE_SN^ITEM_SN^RITC_CODE^DESCRIPTION^QUANTITY^UOM^UNIT_PRICE^LINE_TOTAL^SCHEME_CODE");
    for (size_t i = 0; i < bill->invoices.count; i++) {
        const Invoice *invoice = &bill->invoices.items[i];
        for (size_t j = 0; j < invoice->items.count; j++) {
            const Item *item = &invoice->items.items[j];
            char invoice_serial[24], item_serial[24], quantity[32], price[32], total[40];
            snprintf(invoice_serial, sizeof invoice_serial, "%zu", i + 1);
            snprintf(item_serial, sizeof item_serial, "%zu", j + 1);
            dec_text(&item->quantity, quantity, sizeof quantity);
            dec_text(&item->unit_price, price, sizeof price);
            Dec line;
            if (!item_line_total(item, &line)) line = 0; /* validation reports the overflow */
            dec_format(line, 2, false, total, sizeof total);
            put_record(out, 9, invoice_serial, item_serial, item->ritc_code, item->description, quantity, item->unit,
                       price, total, item->scheme_code);
        }
    }
}

static void write_packing(const Bill *bill, FILE *out)
{
    put_line(out, "<TABLE>PACKING");
    put_line(out, "<F>FROM_PKG^TO_PKG^PKG_CODE");
    for (size_t i = 0; i < bill->packing.count; i++) {
        const PackingRange *range = &bill->packing.items[i];
        char from[32], to[32];
        dec_text(&range->from, from, sizeof from);
        dec_text(&range->to, to, sizeof to);
        put_record(out, 3, from, to, or_default(range->code, "CTN"));
    }
}

bool flatfile_write(const Bill *bill, FILE *out)
{
    char envelope[64];
    snprintf(envelope, sizeof envelope, "*ZZ*%s*ZZ*ICEGATE*01*SB*1.0*", or_default(bill->loading_port, DEFAULT_PORT));

    fprintf(out, "HREC%s\r\n", envelope);
    write_header(bill, out);
    if (bill->invoices.count > 0) write_invoices(bill, out);
    if (bill->packing.count > 0) write_packing(bill, out);
    fprintf(out, "TREC%s\r\n", envelope);
    return !ferror(out);
}
