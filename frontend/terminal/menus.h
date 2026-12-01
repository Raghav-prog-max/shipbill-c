#ifndef SHIPBILL_MENUS_H
#define SHIPBILL_MENUS_H

#include <stdbool.h>

#include "shipbill/store.h"

typedef struct {
    BillStore store;
    const char *db_path;
} App;

/* Saves the store, printing what went wrong if it could not. */
bool app_save(App *app);

/* The interactive program. Returns when the user quits or input ends. */
void run_menus(App *app);

#endif
