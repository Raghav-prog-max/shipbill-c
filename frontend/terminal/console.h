#ifndef SHIPBILL_CONSOLE_H
#define SHIPBILL_CONSOLE_H

/* Line-based terminal input. Every prompt returns false at end of input, so piped scripts end cleanly. */

#include <stdbool.h>
#include <stddef.h>

/* Prints the prompt and reads one trimmed line. */
bool ask_line(const char *prompt, char *out, size_t size);

/* Reads a whole number between min and max. Re-asks on bad input. Blank input returns `fallback`. */
bool ask_number(const char *prompt, int min, int max, int fallback, int *out);

/* y/n question; blank input means `fallback`. */
bool ask_yes_no(const char *prompt, bool fallback, bool *out);

void print_heading(const char *title);
void pause_for_enter(void);

/* Set once the input stream has ended; menus unwind when they see it. */
bool input_ended(void);

#endif
