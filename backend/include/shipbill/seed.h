#ifndef SHIPBILL_SEED_H
#define SHIPBILL_SEED_H

#include <stdbool.h>

#include "shipbill/store.h"

/* Adds the three sample bills (ids 3000-3002) the web app also starts with. False when out of memory. */
bool seed_store(BillStore *store);

#endif
