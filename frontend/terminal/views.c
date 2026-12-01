#include "views.h"

#include <stdio.h>
#include <string.h>

#include "console.h"
#include "shipbill/rules.h"
#include "shipbill/text.h"

/* ---- Names ----------------------------------------------------------------------------------------------------- */

const char *party_label(PartyKind kind, int id)
{
    static char unknown[32];
    if (id == 0) return "-";
    const PartyRef *party = party_find(kind, id);
    if (party) return party->name;
    snprintf(unknown, sizeof unknown, "(unknown %d)", id);
    return unknown;
}

const char *branch_label(PartyKind kind, int party_id, int branch_id)
{
    static char unknown[32];
    if (branch_id == 0) return "-";
    const BranchRef *branch = branch_find(party_find(kind, party_id), branch_id);
    if (branch) return branch->name;
    snprintf(unknown, sizeof unknown, "(unknown %d)", branch_id);
    return unknown;
}

/* "Mundra (INMUN1)" */
static void port_label(const CodeList *ports, const char *code, char *out, size_t size)
{
    if (!*code) {
        text_copy(out, size, "-");
        return;
    }
    const CodeRef *port = code_find(ports, code);
    if (port) {
        snprintf(out, size, "%s (%s)", port->label, code);
    } else {
        snprintf(out, size, "%s", code);
    }
}

/* Cuts long text to `width` characters with a trailing "~" so table columns stay aligned. */
static const char *fit(const char *text, size_t width, char *buffer, size_t size)
{
    text_copy(buffer, size, text);
    if (strlen(buffer) > width && width > 1 && width < size) {
        buffer[width - 1] = '~';
        buffer[width] = '\0';
    }
    return buffer;
}

/* ---- Bill list ------------------------------------------------------------------------------------------------- */

size_t view_bill_table(const BillStore *store, const char *query)
{
    size_t shown = 0;
    printf("\n%-5s %-6s %-10s %-24s %-24s %-14s %-24s %s\n", "ID", "Job", "Date", "Exporter", "Consignee", "Route",
           "Total", "Status");
    printf("%.*s\n", 120, "------------------------------------------------------------------------------------------"
                          "------------------------------");
    for (size_t i = 0; i < store->count; i++) {
        const Bill *bill = &store->items[i];
        if (!bill_matches(bill, query)) continue;
        shown++;

        char exporter[32], consignee[32], route[32], totals[96], total_cell[32], status[32];
        fit(party_label(PARTY_EXPORTER, bill->exporter_id), 24, exporter, sizeof exporter);
        fit(party_label(PARTY_BUSINESS, bill->consignee_id), 24, consignee, sizeof consignee);
        snprintf(route, sizeof route, "%s>%s", *bill->loading_port ? bill->loading_port : "?",
                 *bill->destination_port ? bill->destination_port : "?");
        bill_totals_text(bill, totals, sizeof totals);
        fit(totals, 24, total_cell, sizeof total_cell);

        IssueList issues = {0};
        validate_bill(bill, &issues);
        if (issues.errors) {
            snprintf(status, sizeof status, "%zu problem%s", issues.errors, issues.errors == 1 ? "" : "s");
        } else {
            text_copy(status, sizeof status, "ready");
        }
        issue_list_free(&issues);

        printf("%-5d %-6s %-10s %-24s %-24s %-14s %-24s %s\n", bill->id, *bill->job_number ? bill->job_number : "-",
               bill->job_date, exporter, consignee, route, total_cell, status);
    }
    if (shown == 0) puts(text_is_blank(query) ? "(no bills yet)" : "(no bills match)");
    return shown;
}

/* ---- One bill -------------------------------------------------------------------------------------------------- */

static void row(const char *label, const char *value)
{
    printf("  %-28s %s\n", label, *value ? value : "-");
}

static void row_dec(const char *label, const OptDec *value, const char *suffix)
{
    char text[48] = "-";
    if (value->set) {
        dec_to_text(value->value, text, sizeof text);
        if (suffix && *suffix) {
            size_t used = strlen(text);
            snprintf(text + used, sizeof text - used, " %s", suffix);
        }
    }
    row(label, text);
}

static void view_invoice(const Bill *bill, size_t index)
{
    static const char *const charge_names[CHARGE_COUNT] = {"Freight", "Insurance", "Commission", "Discount",
                                                           "Other deductions"};
    const Invoice *invoice = &bill->invoices.items[index];
    char line[160], amount[48];

    printf("\n  Invoice %zu: %s, dated %s, %s %s\n", index + 1, *invoice->number ? invoice->number : "(no number)",
           invoice->date, invoice->currency, invoice->contract_type);

    int buyer_id, buyer_branch;
    invoice_buyer(bill, invoice, &buyer_id, &buyer_branch);
    snprintf(line, sizeof line, "%s%s", party_label(PARTY_BUSINESS, buyer_id),
             invoice->buyer_is_consignee ? " (the consignee)" : "");
    row("  Buyer", line);

    for (int k = 0; k < CHARGE_COUNT; k++) {
        const Charge *charge = &invoice->charges[k];
        if (!charge->rate.set && !charge->amount.set) continue;
        const OptDec *value = charge->amount.set ? &charge->amount : &charge->rate;
        dec_to_text(value->value, amount, sizeof amount);
        if (charge->amount.set) {
            snprintf(line, sizeof line, "%s %s", *charge->currency ? charge->currency : invoice->currency, amount);
        } else {
            snprintf(line, sizeof line, "%s%%", amount);
        }
        char label[40];
        snprintf(label, sizeof label, "  %s", charge_names[k]);
        row(label, line);
    }

    printf("    %-3s %-9s %-30s %12s %-4s %12s %14s\n", "#", "ITC(HS)", "Description", "Quantity", "Unit", "Unit price",
           "Total");
    for (size_t j = 0; j < invoice->items.count; j++) {
        const Item *item = &invoice->items.items[j];
        char quantity[32] = "-", price[32] = "-", total[48] = "?", description[40];
        if (item->quantity.set) dec_to_text(item->quantity.value, quantity, sizeof quantity);
        if (item->unit_price.set) dec_to_text(item->unit_price.value, price, sizeof price);
        Dec line_total;
        if (item_line_total(item, &line_total)) dec_format(line_total, 2, true, total, sizeof total);
        printf("    %-3zu %-9s %-30s %12s %-4s %12s %14s%s\n", j + 1, *item->ritc_code ? item->ritc_code : "-",
               fit(item->description, 30, description, sizeof description), quantity, item->unit, price, total,
               item->line_total.set ? " *" : "");
    }
    if (invoice->items.count == 0) puts("    (no items)");

    Dec total;
    if (invoice_total(invoice, &total)) {
        dec_format(total, 2, true, amount, sizeof amount);
        printf("    %-3s %-9s %-30s %12s %-4s %12s %14s%s\n", "", "", "Invoice total", "", "", invoice->currency, amount,
               invoice->declared_total.set ? " (declared)" : "");
    }
}

void view_bill(const Bill *bill)
{
    char title[80], text[160], port[64];
    snprintf(title, sizeof title, "Bill %d, job %s", bill->id, *bill->job_number ? bill->job_number : "-");
    print_heading(title);

    row("Job date", bill->job_date);
    snprintf(text, sizeof text, "%s, %s", party_label(PARTY_EXPORTER, bill->exporter_id),
             branch_label(PARTY_EXPORTER, bill->exporter_id, bill->exporter_branch_id));
    row("Exporter", text);
    snprintf(text, sizeof text, "%s, %s", party_label(PARTY_BUSINESS, bill->consignee_id),
             branch_label(PARTY_BUSINESS, bill->consignee_id, bill->consignee_branch_id));
    row("Consignee", text);

    port_label(&LOADING_PORTS, bill->loading_port, port, sizeof port);
    row("Port of loading", port);
    port_label(&DESTINATION_PORTS, bill->destination_port, port, sizeof port);
    row("Final destination", port);
    if (*bill->discharge_port) {
        port_label(&DESTINATION_PORTS, bill->discharge_port, port, sizeof port);
        row("Port of discharge", port);
    }

    const CodeRef *cargo = code_find(&CARGO_TYPES, bill->cargo_type);
    row("Nature of cargo", cargo ? cargo->label : bill->cargo_type);
    snprintf(text, sizeof text, "%ld", container_count(bill));
    row("Containers", text);
    row_dec("Gross weight", &bill->gross_weight, bill->weight_unit);
    row_dec("Net weight", &bill->net_weight, bill->weight_unit);
    row_dec("Total packages", &bill->total_packages, NULL);
    row("Marks and numbers", bill->marks);
    if (*bill->rbi_waiver_number || *bill->rbi_waiver_date) {
        snprintf(text, sizeof text, "%s, %s", bill->rbi_waiver_number, bill->rbi_waiver_date);
        row("RBI waiver", text);
    }

    printf("\n  Invoices (%zu)\n", bill->invoices.count);
    for (size_t i = 0; i < bill->invoices.count; i++) view_invoice(bill, i);
    bill_totals_text(bill, text, sizeof text);
    printf("\n  %-28s %s\n", "Bill total", text);

    if (bill->containers.count) {
        printf("\n  Containers\n");
        for (size_t i = 0; i < bill->containers.count; i++) {
            const Container *c = &bill->containers.items[i];
            printf("    %zu. %-12s %3s ft  seal %s\n", i + 1, c->number, *c->size ? c->size : "?",
                   *c->seal_number ? c->seal_number : "-");
        }
    }
    if (bill->packing.count) {
        printf("\n  Packing ranges\n");
        for (size_t i = 0; i < bill->packing.count; i++) {
            const PackingRange *r = &bill->packing.items[i];
            char from[24] = "?", to[24] = "?";
            if (r->from.set) dec_to_text(r->from.value, from, sizeof from);
            if (r->to.set) dec_to_text(r->to.value, to, sizeof to);
            printf("    %zu. %s to %s  %s (%ld packages)\n", i + 1, from, to, *r->code ? r->code : "CTN",
                   packing_range_size(r));
        }
    }
    if (bill->documents.count) {
        printf("\n  Supporting documents\n");
        for (size_t i = 0; i < bill->documents.count; i++) {
            const Document *d = &bill->documents.items[i];
            const CodeRef *type = code_find(&DOCUMENT_TYPES, d->type_code);
            printf("    %zu. %s (%s), ref %s, issued %s\n", i + 1, type ? type->label : "?", d->type_code, d->reference,
                   *d->issue_date ? d->issue_date : "-");
        }
    }
    if (bill->licences.count) {
        printf("\n  Licences\n");
        for (size_t i = 0; i < bill->licences.count; i++) {
            const Licence *l = &bill->licences.items[i];
            printf("    %zu. %s, registered %s\n", i + 1, l->registration_number,
                   *l->registration_date ? l->registration_date : "-");
        }
    }

    IssueList issues = {0};
    validate_bill(bill, &issues);
    view_issues(&issues);
    issue_list_free(&issues);
}

void view_issues(const IssueList *issues)
{
    if (issues->count == 0) {
        puts("\n  No problems found: this bill is ready to file.");
        return;
    }
    printf("\n  %zu error%s, %zu warning%s\n", issues->errors, issues->errors == 1 ? "" : "s", issues->warnings,
           issues->warnings == 1 ? "" : "s");
    for (size_t i = 0; i < issues->count; i++) {
        const Issue *issue = &issues->items[i];
        printf("  %s %s: %s\n", issue->level == ISSUE_ERROR ? "[error]  " : "[warning]", issue->where, issue->message);
    }
}

/* ---- Reference data -------------------------------------------------------------------------------------------- */

void view_code_list(const CodeList *list)
{
    for (size_t i = 0; i < list->count; i++) printf("    %-7s %s\n", list->items[i].code, list->items[i].label);
}

void view_parties(PartyKind kind, unsigned role)
{
    size_t count;
    const PartyRef *parties = party_list(kind, &count);
    for (size_t i = 0; i < count; i++) {
        if (role && !(parties[i].roles & role)) continue;
        printf("    %-6d %s", parties[i].id, parties[i].name);
        if (parties[i].iec) printf("  (IEC %s)", parties[i].iec);
        putchar('\n');
    }
}

void view_branches(PartyKind kind, int party_id)
{
    const PartyRef *party = party_find(kind, party_id);
    if (!party) {
        puts("    (choose the party first)");
        return;
    }
    for (size_t i = 0; i < party->branch_count; i++) {
        const BranchRef *b = &party->branches[i];
        printf("    %-6d %s, %s %s\n", b->id, b->name, b->city, b->country);
    }
}

void view_reference(void)
{
    print_heading("Reference data");
    puts("\n  Exporters");
    view_parties(PARTY_EXPORTER, 0);
    puts("\n  Consignees and buyers");
    view_parties(PARTY_BUSINESS, ROLE_CONSIGNEE | ROLE_BUYER);
    puts("\n  Ports of loading (India)");
    view_code_list(&LOADING_PORTS);
    puts("\n  Destination ports");
    view_code_list(&DESTINATION_PORTS);
    puts("\n  Currencies");
    view_code_list(&CURRENCIES);
    puts("\n  Contract types");
    view_code_list(&CONTRACT_TYPES);
    puts("\n  Schemes");
    view_code_list(&SCHEMES);
    puts("\n  Document types");
    view_code_list(&DOCUMENT_TYPES);
}
