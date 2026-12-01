#include "shipbill/refdata.h"

#include "shipbill/text.h"

#define COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))
#define CODE_LIST(name, items) {name, items, COUNT_OF(items)}

static const CodeRef currencies[] = {
    {"USD", "US dollar", 0}, {"EUR", "Euro", 0},          {"INR", "Indian rupee", 0},
    {"AED", "UAE dirham", 0}, {"GBP", "Pound sterling", 0}, {"SGD", "Singapore dollar", 0},
};

static const CodeRef contract_types[] = {
    {"FOB", "Free on board", 0},
    {"CF", "Cost and freight", 0},
    {"CIF", "Cost, insurance and freight", 0},
    {"CI", "Cost and insurance", 0},
};

static const CodeRef seal_types[] = {
    {"S", "Self sealed", 0},
    {"A", "Agency / customs sealed", 0},
    {"W", "Warehouse / port sealed", 0},
};

static const CodeRef cargo_types[] = {
    {"P", "Packaged cargo", 0},  {"C", "Containerised", 0}, {"CP", "Containerised packages", 0},
    {"LB", "Liquid bulk", 0},    {"DB", "Dry bulk", 0},
};

static const CodeRef weight_units[] = {
    {"KG", "Kilogram", 0},
    {"G", "Gram", 0},
    {"MT", "Metric ton", 0},
    {"LB", "Pound", 0},
};

static const CodeRef quantity_units[] = {
    {"BAG", "Bags", 0},   {"BOX", "Box", 0},     {"CTN", "Cartons", 0}, {"DOZ", "Dozens", 0},
    {"KGS", "Kilograms", 0}, {"LTR", "Litres", 0}, {"MTR", "Metres", 0}, {"NOS", "Numbers", 0},
    {"PCS", "Pieces", 0}, {"PRS", "Pairs", 0},   {"SET", "Sets", 0},    {"SQM", "Square metres", 0},
    {"TON", "Tonnes", 0},
};

static const CodeRef igst_statuses[] = {
    {"NA", "Not applicable", 0},
    {"LUT", "Under LUT / bond", 0},
    {"P", "Against payment", 0},
};

static const CodeRef container_sizes[] = {
    {"20", "20 ft", 0},
    {"40", "40 ft", 0},
    {"45", "45 ft", 0},
};

static const CodeRef document_types[] = {
    {"380000", "Commercial invoice", 0},
    {"331000", "Commercial invoice with packing list", 0},
    {"271000", "Packing list", 0},
    {"861000", "Certificate of origin", 0},
    {"865000", "Certificate of origin, form GSP", 0},
    {"705000", "Bill of lading", 0},
    {"740000", "Air waybill", 0},
    {"2670PQ", "Fumigation certificate", 0},
    {"856000", "Inspection certificate", 0},
    {"001000", "Certificate of analysis", 0},
    {"003000", "Certificate of quality (ISO)", 0},
    {"430000", "Banker's guarantee", 0},
    {"165000", "Bond", 0},
    {"955000", "ATA carnet", 0},
};

/* Source: https://www.icegate.gov.in/Webappl/SCHEME_ENQ (most-used subset). */
static const CodeRef schemes[] = {
    {"00", "Free SB involving remittance of foreign exchange", 0},
    {"03", "Advance licence", 0},
    {"12", "Zero duty EPCG", 0},
    {"19", "Drawback", SCHEME_DRAWBACK},
    {"21", "EOU / EPZ / SEZ / EHTP / STP", 0},
    {"43", "Drawback and zero duty EPCG", SCHEME_DRAWBACK},
    {"60", "Drawback and ROSCTL", SCHEME_DRAWBACK | SCHEME_ROSCTL},
    {"61", "EPCG, drawback and ROSCTL", SCHEME_DRAWBACK | SCHEME_ROSCTL},
    {"RD", "RoDTEP", SCHEME_RODTEP},
};

static const CodeRef loading_ports[] = {
    {"INNSA1", "Nhava Sheva", 0},
    {"INMUN1", "Mundra", 0},
    {"INMAA1", "Chennai", 0},
    {"INBOM4", "Mumbai Air Cargo", 0},
};

static const CodeRef destination_ports[] = {
    {"USMSY", "New Orleans", 0}, {"USLAX", "Los Angeles", 0}, {"DEHAM", "Hamburg", 0},
    {"AEJEA", "Jebel Ali", 0},   {"SGSIN", "Singapore", 0},   {"GBLGP", "London Gateway", 0},
};

const CodeList CURRENCIES = CODE_LIST("currency", currencies);
const CodeList CONTRACT_TYPES = CODE_LIST("contract type", contract_types);
const CodeList SEAL_TYPES = CODE_LIST("seal type", seal_types);
const CodeList CARGO_TYPES = CODE_LIST("cargo type", cargo_types);
const CodeList WEIGHT_UNITS = CODE_LIST("weight unit", weight_units);
const CodeList QUANTITY_UNITS = CODE_LIST("unit", quantity_units);
const CodeList IGST_STATUSES = CODE_LIST("IGST status", igst_statuses);
const CodeList CONTAINER_SIZES = CODE_LIST("container size", container_sizes);
const CodeList DOCUMENT_TYPES = CODE_LIST("document type", document_types);
const CodeList SCHEMES = CODE_LIST("scheme", schemes);
const CodeList LOADING_PORTS = CODE_LIST("port of loading", loading_ports);
const CodeList DESTINATION_PORTS = CODE_LIST("destination port", destination_ports);

const CodeRef *code_find(const CodeList *list, const char *code)
{
    for (size_t i = 0; i < list->count; i++) {
        if (text_equals_ci(list->items[i].code, code)) return &list->items[i];
    }
    return NULL;
}

/* ---- Party master ---------------------------------------------------------------------------------------------- */

#define PARTY(id, name, iec, roles, branches) {id, name, iec, roles, branches, COUNT_OF(branches)}

static const BranchRef aarav_branches[] = {
    {1000, "Ludhiana factory", "Ludhiana", "IN"},
    {1001, "Tirupur processing unit", "Tirupur", "IN"},
};
static const BranchRef blue_harbor_branches[] = {
    {1003, "Mumbai office", "Mumbai", "IN"},
    {1005, "Mundra port logistics hub", "Mundra", "IN"},
};
static const BranchRef apex_garments_branches[] = {
    {1011, "Surat apparel park", "Surat", "IN"},
    {1012, "Ahmedabad central warehouse", "Ahmedabad", "IN"},
};
static const BranchRef zenith_branches[] = {
    {1021, "Kochi export hub", "Kochi", "IN"},
    {1022, "Guntur spice processing centre", "Guntur", "IN"},
};
static const BranchRef titanium_branches[] = {
    {1031, "Pune auto cluster plant", "Pune", "IN"},
    {1032, "Chennai Guindy depot", "Chennai", "IN"},
};

static const PartyRef exporters[] = {
    PARTY(1000, "Aarav Textiles Pvt Ltd", "AAECA1234F", 0, aarav_branches),
    PARTY(1002, "Blue Harbor Exports", "AABCB5678G", 0, blue_harbor_branches),
    PARTY(1010, "Apex Garments & Fashion Pvt Ltd", "AAACG9876K", 0, apex_garments_branches),
    PARTY(1020, "Zenith Spices & Agri Corp", "AADCZ3456M", 0, zenith_branches),
    PARTY(1030, "Titanium Engineering Works", "AAEET7788P", 0, titanium_branches),
};

static const BranchRef gulf_retail_branches[] = {
    {1000, "Dubai head office", "Dubai", "AE"},
    {2004, "Abu Dhabi distribution hub", "Abu Dhabi", "AE"},
};
static const BranchRef northstar_branches[] = {
    {2003, "New Orleans warehouse", "New Orleans", "US"},
    {2005, "Houston fulfilment centre", "Houston", "US"},
};
static const BranchRef euroglobal_branches[] = {
    {2011, "Hamburg central hub", "Hamburg", "DE"},
    {2012, "Frankfurt distribution depot", "Frankfurt", "DE"},
};
static const BranchRef pacific_rim_branches[] = {
    {2021, "Los Angeles port terminal", "Los Angeles", "US"},
    {2022, "Seattle gateway warehouse", "Seattle", "US"},
};
static const BranchRef al_mansoor_branches[] = {
    {2031, "Jebel Ali free zone office", "Dubai", "AE"},
    {2032, "Sharjah industrial depot", "Sharjah", "AE"},
};
static const BranchRef apex_overseas_branches[] = {
    {2041, "Singapore tech park", "Singapore", "SG"},
    {2042, "Changi air freight centre", "Singapore", "SG"},
};
static const BranchRef british_heritage_branches[] = {
    {2051, "London Gateway terminal", "London", "GB"},
    {2052, "Manchester regional depot", "Manchester", "GB"},
};

static const PartyRef businesses[] = {
    PARTY(1000, "Gulf Retail LLC", NULL, ROLE_CONSIGNEE | ROLE_BUYER, gulf_retail_branches),
    PARTY(2002, "Northstar Trading Inc", NULL, ROLE_CONSIGNEE | ROLE_BUYER, northstar_branches),
    PARTY(2010, "EuroGlobal Fashion GmbH", NULL, ROLE_CONSIGNEE | ROLE_BUYER, euroglobal_branches),
    PARTY(2020, "Pacific Rim Import Co.", NULL, ROLE_CONSIGNEE | ROLE_BUYER, pacific_rim_branches),
    PARTY(2030, "Al-Mansoor Trading FZE", NULL, ROLE_CONSIGNEE | ROLE_BUYER | ROLE_THIRD_PARTY, al_mansoor_branches),
    PARTY(2040, "Apex Overseas Pte Ltd", NULL, ROLE_CONSIGNEE | ROLE_BUYER | ROLE_THIRD_PARTY, apex_overseas_branches),
    PARTY(2050, "British Heritage Imports Ltd", NULL, ROLE_CONSIGNEE | ROLE_BUYER, british_heritage_branches),
};

const PartyRef *party_list(PartyKind kind, size_t *count)
{
    if (kind == PARTY_EXPORTER) {
        *count = COUNT_OF(exporters);
        return exporters;
    }
    *count = COUNT_OF(businesses);
    return businesses;
}

const PartyRef *party_find(PartyKind kind, int id)
{
    size_t count;
    const PartyRef *parties = party_list(kind, &count);
    for (size_t i = 0; i < count; i++) {
        if (parties[i].id == id) return &parties[i];
    }
    return NULL;
}

const BranchRef *branch_find(const PartyRef *party, int branch_id)
{
    if (!party) return NULL;
    for (size_t i = 0; i < party->branch_count; i++) {
        if (party->branches[i].id == branch_id) return &party->branches[i];
    }
    return NULL;
}
