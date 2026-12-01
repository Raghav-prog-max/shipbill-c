#include "shipbill/rules.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "shipbill/text.h"

void port_country(const char *port_code, char out[3])
{
    out[0] = '\0';
    if (port_code && isupper((unsigned char)port_code[0]) && isupper((unsigned char)port_code[1])) {
        out[0] = port_code[0];
        out[1] = port_code[1];
        out[2] = '\0';
    }
}

const char *discharge_port_of(const Bill *bill)
{
    return text_is_blank(bill->discharge_port) ? bill->destination_port : bill->discharge_port;
}

void invoice_buyer(const Bill *bill, const Invoice *invoice, int *party_id, int *branch_id)
{
    if (invoice->buyer_is_consignee) {
        *party_id = bill->consignee_id;
        *branch_id = bill->consignee_branch_id;
    } else {
        *party_id = invoice->buyer_id;
        *branch_id = invoice->buyer_branch_id;
    }
}

long container_count(const Bill *bill)
{
    if (bill->containers.count > 0) return (long)bill->containers.count;
    return bill->container_count.set ? (long)(bill->container_count.value / DEC_SCALE) : 0;
}

bool item_line_total(const Item *item, Dec *out)
{
    if (item->line_total.set) {
        *out = item->line_total.value;
        return true;
    }
    if (!item->quantity.set || !item->unit_price.set) {
        *out = 0;
        return true;
    }
    return dec_mul(item->quantity.value, item->unit_price.value, out);
}

bool invoice_items_total(const Invoice *invoice, Dec *out)
{
    Dec sum = 0;
    for (size_t i = 0; i < invoice->items.count; i++) {
        Dec line;
        if (!item_line_total(&invoice->items.items[i], &line) || !dec_add(sum, line, &sum)) return false;
    }
    *out = sum;
    return true;
}

bool invoice_total(const Invoice *invoice, Dec *out)
{
    if (invoice->declared_total.set) {
        *out = invoice->declared_total.value;
        return true;
    }
    return invoice_items_total(invoice, out);
}

size_t bill_totals(const Bill *bill, MoneyTotal *out, size_t max, bool *ok)
{
    size_t used = 0;
    *ok = true;
    for (size_t i = 0; i < bill->invoices.count; i++) {
        const Invoice *invoice = &bill->invoices.items[i];
        Dec amount;
        if (!invoice_total(invoice, &amount)) {
            *ok = false;
            return 0;
        }
        size_t slot = 0;
        while (slot < used && strcmp(out[slot].currency, invoice->currency) != 0) slot++;
        if (slot == used) {
            if (used == max) continue; /* more currencies than the caller has room for */
            text_copy(out[slot].currency, sizeof out[slot].currency, invoice->currency);
            out[slot].amount = 0;
            used++;
        }
        if (!dec_add(out[slot].amount, amount, &out[slot].amount)) {
            *ok = false;
            return 0;
        }
    }
    return used;
}

void bill_totals_text(const Bill *bill, char *out, size_t size)
{
    MoneyTotal totals[8];
    bool ok;
    size_t count = bill_totals(bill, totals, 8, &ok);
    if (!ok) {
        text_copy(out, size, "(too large)");
        return;
    }
    if (count == 0) {
        text_copy(out, size, "-");
        return;
    }
    out[0] = '\0';
    size_t used = 0;
    for (size_t i = 0; i < count && used < size; i++) {
        char amount[40];
        dec_format(totals[i].amount, 2, true, amount, sizeof amount);
        int written = snprintf(out + used, size - used, "%s%s %s", i ? " + " : "", totals[i].currency, amount);
        if (written < 0) break;
        used += (size_t)written;
    }
}

bool scheme_needs_incentive_details(const char *scheme_code)
{
    const CodeRef *scheme = code_find(&SCHEMES, scheme_code);
    return scheme && (scheme->flags & (SCHEME_DRAWBACK | SCHEME_RODTEP | SCHEME_ROSCTL)) != 0;
}

bool item_needs_igst_details(const Item *item)
{
    return strcmp(item->igst_status, IGST_AGAINST_PAYMENT) == 0;
}

/* ISO 6346 letter values run from A=10 and skip multiples of 11 (11, 22, 33). */
static int letter_value(char c)
{
    int value = 10;
    for (char letter = 'A'; letter < c; letter++) {
        value++;
        if (value % 11 == 0) value++;
    }
    return value;
}

int container_check_digit(const char *number)
{
    if (!number || strlen(number) < 10) return -1;
    long sum = 0;
    for (int i = 0; i < 10; i++) {
        char c = number[i];
        int value;
        if (i < 4) {
            if (!isupper((unsigned char)c)) return -1;
            if (i == 3 && c != 'U' && c != 'J' && c != 'Z') return -1;
            value = letter_value(c);
        } else {
            if (!isdigit((unsigned char)c)) return -1;
            value = c - '0';
        }
        sum += (long)value << i; /* weight 2^position */
    }
    return (int)(sum % 11 % 10); /* a remainder of 10 is written as 0 */
}

bool container_number_is_valid(const char *number)
{
    if (!number || strlen(number) != 11 || !isdigit((unsigned char)number[10])) return false;
    int digit = container_check_digit(number);
    return digit >= 0 && digit == number[10] - '0';
}

long packing_range_size(const PackingRange *range)
{
    if (!range->from.set || !range->to.set || range->to.value < range->from.value) return 0;
    return (long)((range->to.value - range->from.value) / DEC_SCALE) + 1;
}
