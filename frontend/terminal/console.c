#include "console.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shipbill/text.h"

static bool ended = false;

bool input_ended(void)
{
    return ended;
}

bool ask_line(const char *prompt, char *out, size_t size)
{
    if (ended) return false;
    fputs(prompt, stdout);
    fflush(stdout);

    char line[512];
    if (!fgets(line, sizeof line, stdin)) {
        ended = true;
        putchar('\n');
        return false;
    }
    if (!strchr(line, '\n')) {
        /* Longer than the buffer: drop the rest of the line so it is not read as the next answer. */
        int c;
        while ((c = getchar()) != '\n' && c != EOF) {}
    }
    line[strcspn(line, "\r\n")] = '\0';
    text_copy(out, size, text_trim(line));
    return true;
}

bool ask_number(const char *prompt, int min, int max, int fallback, int *out)
{
    char answer[32];
    for (;;) {
        if (!ask_line(prompt, answer, sizeof answer)) return false;
        if (*answer == '\0') {
            *out = fallback;
            return true;
        }
        if (text_is_digits(answer) && strlen(answer) < 10) {
            int value = atoi(answer);
            if (value >= min && value <= max) {
                *out = value;
                return true;
            }
        }
        printf("  Enter a number from %d to %d.\n", min, max);
    }
}

bool ask_yes_no(const char *prompt, bool fallback, bool *out)
{
    char answer[16];
    for (;;) {
        if (!ask_line(prompt, answer, sizeof answer)) return false;
        if (*answer == '\0') {
            *out = fallback;
            return true;
        }
        if (text_equals_ci(answer, "y") || text_equals_ci(answer, "yes")) return *out = true, true;
        if (text_equals_ci(answer, "n") || text_equals_ci(answer, "no")) return *out = false, true;
        puts("  Answer y or n.");
    }
}

void print_heading(const char *title)
{
    printf("\n== %s ", title);
    for (size_t i = strlen(title); i < 70; i++) putchar('=');
    putchar('\n');
}

void pause_for_enter(void)
{
    char ignored[8];
    ask_line("\nPress Enter to continue...", ignored, sizeof ignored);
}
