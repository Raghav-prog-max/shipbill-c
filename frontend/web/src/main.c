/*
 * shipbill-web: the shipping bill app in a browser.
 *
 *   shipbill-web [--port N] [--db FILE] [--static DIR]
 *
 * Serves the JSON API and the browser UI at http://localhost:8080. Uses the same database file as the terminal
 * app (run one of the two at a time: each keeps the bills in memory and writes the whole file on every change).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "api.h"
#include "http.h"
#include "shipbill/seed.h"
#include "shipbill/text.h"

static void usage(FILE *out)
{
    fputs("Usage: shipbill-web [--port N] [--db FILE] [--static DIR]\n"
          "\n"
          "  --port N       port to listen on (default 8080); only this computer can connect\n"
          "  --db FILE      database file (default shipbill.db; created with sample bills if missing)\n"
          "  --static DIR   folder with the browser files (default frontend/web/static)\n",
          out);
}

int main(int argc, char **argv)
{
    WebApp app = {.db_path = "shipbill.db", .static_dir = "frontend/web/static"};
    int port = 8080;

    for (int i = 1; i < argc; i++) {
        const char *value = i + 1 < argc ? argv[i + 1] : NULL;
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            usage(stdout);
            return EXIT_SUCCESS;
        } else if (strcmp(argv[i], "--port") == 0 && value && text_is_digits(value) && atoi(value) > 0 &&
                   atoi(value) < 65536) {
            port = atoi(value);
        } else if (strcmp(argv[i], "--db") == 0 && value) {
            app.db_path = value;
        } else if (strcmp(argv[i], "--static") == 0 && value) {
            app.static_dir = value;
        } else {
            fprintf(stderr, "shipbill-web: bad option '%s'\n\n", argv[i]);
            usage(stderr);
            return 2;
        }
        i++;
    }

    char probe[1024];
    snprintf(probe, sizeof probe, "%s/index.html", app.static_dir);
    FILE *index = fopen(probe, "rb");
    if (!index) {
        fprintf(stderr, "shipbill-web: cannot find %s (run from the project folder, or pass --static)\n", probe);
        return EXIT_FAILURE;
    }
    fclose(index);

    char error[256];
    bool missing;
    if (!store_load(&app.store, app.db_path, &missing, error, sizeof error)) {
        fprintf(stderr, "shipbill-web: %s\n", error);
        return EXIT_FAILURE;
    }
    if (missing) {
        if (!seed_store(&app.store) || !store_save(&app.store, app.db_path, error, sizeof error)) {
            fprintf(stderr, "shipbill-web: cannot create %s\n", app.db_path);
            return EXIT_FAILURE;
        }
        printf("Created %s with %zu sample bills.\n", app.db_path, app.store.count);
    }
    printf("Using %s (%zu bills)\n", app.db_path, app.store.count);

    bool ok = http_serve(port, api_handle, &app);
    store_free(&app.store);
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
