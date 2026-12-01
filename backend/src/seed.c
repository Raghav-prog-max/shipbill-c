#include "shipbill/seed.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Sample bills, written as key/value pairs through the same field tables the database uses. A NULL key ends a
   record. A typo in a key or value here is a programming error, so it aborts loudly rather than seeding bad data. */

typedef struct {
    const char *key;
    const char *value;
} Pair;

static void apply(const FieldSet *set, void *record, const Pair *pairs)
{
    for (; pairs->key; pairs++) {
        const FieldDesc *field = field_find(set, pairs->key);
        char error[96] = "unknown key";
        if (!field || !field_set(field, record, pairs->value, error, sizeof error)) {
            fprintf(stderr, "seed: %s.%s: %s\n", set->name, pairs->key, error);
            abort();
        }
    }
}

static Bill *add_bill(BillStore *store, int id, const char *created, const char *updated, const Pair *pairs)
{
    store->next_id = id;
    Bill *bill = store_add(store);
    if (!bill) return NULL;
    snprintf(bill->created, sizeof bill->created, "%s", created);
    snprintf(bill->updated, sizeof bill->updated, "%s", updated);
    apply(&BILL_FIELDS, bill, pairs);
    return bill;
}

static Invoice *add_invoice(Bill *bill, const Pair *pairs)
{
    Invoice *invoice = invoice_list_push(&bill->invoices);
    if (!invoice) return NULL;
    invoice_init(invoice);
    apply(&INVOICE_FIELDS, invoice, pairs);
    return invoice;
}

static bool add_item(Invoice *invoice, const Pair *pairs)
{
    Item *item = item_list_push(&invoice->items);
    if (!item) return false;
    item_init(item);
    apply(&ITEM_FIELDS, item, pairs);
    return true;
}

static bool seed_cotton_tshirts(BillStore *store)
{
    Bill *bill = add_bill(store, 3000, "2026-09-18T08:00:00Z", "2026-09-18T08:00:00Z",
                          (const Pair[]){{"job_number", "2081"},
                                         {"job_date", "2026-09-18"},
                                         {"exporter_id", "1000"},
                                         {"exporter_branch_id", "1001"},
                                         {"consignee_id", "2002"},
                                         {"consignee_branch_id", "2003"},
                                         {"loading_port", "INMUN1"},
                                         {"destination_port", "USMSY"},
                                         {"cargo_type", "P"},
                                         {"gross_weight", "34.6"},
                                         {"net_weight", "23.5"},
                                         {"weight_unit", "KG"},
                                         {"total_packages", "12"},
                                         {NULL, NULL}});
    if (!bill) return false;
    Invoice *invoice = add_invoice(bill, (const Pair[]){{"number", "EX/2081/2026"},
                                                        {"date", "2026-09-17"},
                                                        {"currency", "USD"},
                                                        {"contract_type", "FOB"},
                                                        {NULL, NULL}});
    return invoice && add_item(invoice, (const Pair[]){{"ritc_code", "61091000"},
                                                       {"description", "Cotton T-shirts"},
                                                       {"quantity", "51"},
                                                       {"unit", "PCS"},
                                                       {"unit_price", "3.831"},
                                                       {"igst_status", "LUT"},
                                                       {NULL, NULL}});
}

static bool seed_basmati_rice(BillStore *store)
{
    Bill *bill = add_bill(store, 3001, "2026-10-02T06:30:00Z", "2026-10-06T11:15:00Z",
                          (const Pair[]){{"job_number", "2094"},
                                         {"job_date", "2026-10-02"},
                                         {"exporter_id", "1002"},
                                         {"exporter_branch_id", "1005"},
                                         {"consignee_id", "2030"},
                                         {"consignee_branch_id", "2031"},
                                         {"loading_port", "INMUN1"},
                                         {"destination_port", "AEJEA"},
                                         {"cargo_type", "C"},
                                         {"gross_weight", "18450"},
                                         {"net_weight", "17900"},
                                         {"weight_unit", "KG"},
                                         {"total_packages", "640"},
                                         {"marks", "BLUE HARBOR EXPORTS / INDIA"},
                                         {NULL, NULL}});
    if (!bill) return false;
    Invoice *invoice = add_invoice(bill, (const Pair[]){{"number", "BHE/EXP/0412"},
                                                        {"date", "2026-10-01"},
                                                        {"currency", "USD"},
                                                        {"contract_type", "CF"},
                                                        {"freight_amount", "1850"},
                                                        {NULL, NULL}});
    if (!invoice || !add_item(invoice, (const Pair[]){{"ritc_code", "10063020"},
                                                      {"description", "Basmati rice, 25 kg bags"},
                                                      {"quantity", "16000"},
                                                      {"unit", "KGS"},
                                                      {"unit_price", "1.12"},
                                                      {"scheme_code", "19"},
                                                      {"igst_status", "LUT"},
                                                      {NULL, NULL}})) {
        return false;
    }
    /* The web app's sample used MSKU4471023, whose ISO 6346 check digit is wrong; 5 is the correct digit. */
    Container *container = container_list_push(&bill->containers);
    if (!container) return false;
    apply(&CONTAINER_FIELDS, container,
          (const Pair[]){{"number", "MSKU4471025"}, {"size", "40"}, {"seal_number", "SL-88213"}, {NULL, NULL}});
    PackingRange *range = packing_list_push(&bill->packing);
    if (!range) return false;
    apply(&PACKING_FIELDS, range, (const Pair[]){{"from", "1"}, {"to", "640"}, {"code", "BAG"}, {NULL, NULL}});
    return true;
}

static bool seed_dresses_and_scarves(BillStore *store)
{
    Bill *bill = add_bill(store, 3002, "2026-10-09T09:00:00Z", "2026-10-12T14:40:00Z",
                          (const Pair[]){{"job_number", "2101"},
                                         {"job_date", "2026-10-09"},
                                         {"exporter_id", "1010"},
                                         {"exporter_branch_id", "1011"},
                                         {"consignee_id", "2010"},
                                         {"consignee_branch_id", "2011"},
                                         {"loading_port", "INNSA1"},
                                         {"destination_port", "DEHAM"},
                                         {"cargo_type", "P"},
                                         {"gross_weight", "820"},
                                         {"net_weight", "760"},
                                         {"weight_unit", "KG"},
                                         {"total_packages", "42"},
                                         {NULL, NULL}});
    if (!bill) return false;
    Invoice *invoice = add_invoice(bill, (const Pair[]){{"number", "AGF/26/1187"},
                                                        {"date", "2026-10-08"},
                                                        {"currency", "EUR"},
                                                        {"contract_type", "CIF"},
                                                        {"freight_amount", "640"},
                                                        {"insurance_amount", "85"},
                                                        {NULL, NULL}});
    return invoice &&
           add_item(invoice, (const Pair[]){{"ritc_code", "62044200"},
                                            {"description", "Women's cotton dresses"},
                                            {"quantity", "1200"},
                                            {"unit", "PCS"},
                                            {"unit_price", "9.5"},
                                            {"igst_status", "LUT"},
                                            {NULL, NULL}}) &&
           add_item(invoice, (const Pair[]){{"ritc_code", "62141090"},
                                            {"description", "Printed silk scarves"},
                                            {"quantity", "800"},
                                            {"unit", "PCS"},
                                            {"unit_price", "4.25"},
                                            {"igst_status", "LUT"},
                                            {NULL, NULL}});
}

bool seed_store(BillStore *store)
{
    int next_id = store->next_id;
    bool ok = seed_cotton_tshirts(store) && seed_basmati_rice(store) && seed_dresses_and_scarves(store);
    if (store->next_id < next_id) store->next_id = next_id;
    return ok;
}
