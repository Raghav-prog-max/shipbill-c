#ifndef SHIPBILL_API_H
#define SHIPBILL_API_H

/*
 * JSON API over the backend, plus the static browser files.
 *
 *   GET    /api/reference              field tables, code lists and parties (the UI builds its forms from these)
 *   GET    /api/bills?q=QUERY          bill summaries
 *   POST   /api/bills                  create a bill with defaults
 *   GET    /api/bills/ID               one bill, its problems and totals
 *   PUT    /api/bills/ID               replace a bill; 422 with per-field errors when a value is malformed
 *   DELETE /api/bills/ID
 *   GET    /api/bills/ID/flatfile      the ICEGATE .sb file as a download
 *   GET    /anything-else              files from the static directory
 */

#include "http.h"
#include "shipbill/store.h"

typedef struct {
    BillStore store;
    const char *db_path;
    const char *static_dir;
} WebApp;

void api_handle(const HttpRequest *request, HttpResponse *response, void *web_app);

#endif
