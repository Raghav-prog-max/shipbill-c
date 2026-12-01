/*
 * shipbill: create, check and export Indian export shipping bills from the terminal.
 *
 *   shipbill [--db FILE]                    interactive menus
 *   shipbill [--db FILE] list [QUERY]       table of bills
 *   shipbill [--db FILE] show ID            one bill in full, with its problems
 *   shipbill [--db FILE] check ID           exit status 0 when the bill has no errors, 1 when it does
 *   shipbill [--db FILE] export ID [FILE]   write the ICEGATE flat file
 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "menus.h"
#include "shipbill/flatfile.h"
#include "shipbill/seed.h"
#include "shipbill/text.h"
#include "shipbill/validate.h"
#include "views.h"

#define DEFAULT_DB "shipbill.db"

enum { EXIT_PROBLEMS = 1, EXIT_USAGE = 2 };

static void usage(FILE *out)
{
    fputs("Usage: shipbill [--db FILE] [COMMAND]\n"
          "\n"
          "Without a command, opens the interactive menus.\n"
          "\n"
          "Commands:\n"
          "  list [QUERY]       list bills, optionally only those matching QUERY\n"
          "  show ID            print one bill and its problems\n"
          "  check ID           exit 0 if the bill has no errors, 1 if it has\n"
          "  export ID [FILE]   write the ICEGATE flat file (default shipping_bill_<job>.sb)\n"
          "\n"
          "Options:\n"
          "  --db FILE          database file (default " DEFAULT_DB "; created with sample bills if missing)\n"
          "  -h, --help         show this help\n",
          out);
}

static Bill *find_bill_arg(App *app, const char *arg)
{
    if (!arg || !text_is_digits(arg)) {
        fprintf(stderr, "shipbill: expected a bill id, got '%s'\n", arg ? arg : "");
        return NULL;
    }
    Bill *bill = store_find(&app->store, atoi(arg));
    if (!bill) fprintf(stderr, "shipbill: no bill %s\n", arg);
    return bill;
}

static int command_check(App *app, const char *id)
{
    Bill *bill = find_bill_arg(app, id);
    if (!bill) return EXIT_USAGE;
    IssueList issues = {0};
    size_t errors = validate_bill(bill, &issues);
    printf("Bill %d", bill->id);
    view_issues(&issues);
    issue_list_free(&issues);
    return errors ? EXIT_PROBLEMS : EXIT_SUCCESS;
}

static int command_export(App *app, const char *id, const char *path)
{
    Bill *bill = find_bill_arg(app, id);
    if (!bill) return EXIT_USAGE;
    char name[64];
    flatfile_name(bill, name, sizeof name);
    if (!path) path = name;

    FILE *out = fopen(path, "wb");
    if (!out) {
        fprintf(stderr, "shipbill: cannot write %s: %s\n", path, strerror(errno));
        return EXIT_FAILURE;
    }
    bool ok = flatfile_write(bill, out);
    if (fclose(out) != 0) ok = false;
    if (!ok) {
        fprintf(stderr, "shipbill: writing %s failed\n", path);
        return EXIT_FAILURE;
    }
    printf("Wrote %s\n", path);
    return EXIT_SUCCESS;
}

static bool open_database(App *app)
{
    char error[256];
    bool missing;
    if (!store_load(&app->store, app->db_path, &missing, error, sizeof error)) {
        fprintf(stderr, "shipbill: %s\n", error);
        return false;
    }
    if (missing) {
        if (!seed_store(&app->store)) {
            fprintf(stderr, "shipbill: out of memory\n");
            return false;
        }
        if (!store_save(&app->store, app->db_path, error, sizeof error)) {
            fprintf(stderr, "shipbill: %s\n", error);
            return false;
        }
        fprintf(stderr, "Created %s with %zu sample bills.\n", app->db_path, app->store.count);
    }
    return true;
}

int main(int argc, char **argv)
{
    App app = {.db_path = DEFAULT_DB};
    store_init(&app.store);

    int arg = 1;
    while (arg < argc && argv[arg][0] == '-') {
        if (strcmp(argv[arg], "-h") == 0 || strcmp(argv[arg], "--help") == 0) {
            usage(stdout);
            return EXIT_SUCCESS;
        }
        if (strcmp(argv[arg], "--db") == 0 && arg + 1 < argc) {
            app.db_path = argv[arg + 1];
            arg += 2;
            continue;
        }
        fprintf(stderr, "shipbill: unknown option '%s'\n\n", argv[arg]);
        usage(stderr);
        return EXIT_USAGE;
    }

    if (!open_database(&app)) return EXIT_FAILURE;

    const char *command = arg < argc ? argv[arg] : NULL;
    const char *first = arg + 1 < argc ? argv[arg + 1] : NULL;
    const char *second = arg + 2 < argc ? argv[arg + 2] : NULL;
    int status = EXIT_SUCCESS;

    if (!command) {
        run_menus(&app);
    } else if (strcmp(command, "list") == 0) {
        view_bill_table(&app.store, first ? first : "");
    } else if (strcmp(command, "show") == 0) {
        Bill *bill = find_bill_arg(&app, first);
        if (bill) {
            view_bill(bill);
        } else {
            status = EXIT_USAGE;
        }
    } else if (strcmp(command, "check") == 0) {
        status = command_check(&app, first);
    } else if (strcmp(command, "export") == 0) {
        status = command_export(&app, first, second);
    } else {
        fprintf(stderr, "shipbill: unknown command '%s'\n\n", command);
        usage(stderr);
        status = EXIT_USAGE;
    }

    store_free(&app.store);
    return status;
}
