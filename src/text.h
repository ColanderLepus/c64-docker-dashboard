/* A text of any length, broken into rows that fit the screen. If it gets too
   long, only the last rows are kept. */
#ifndef TEXT_H
#define TEXT_H

#include "screen.h"

#define TEXT_ROWS 200

extern unsigned char text_count; /* rows */

/* The rows, in screen codes. The list of containers borrows this memory. */
extern unsigned char text_rows[TEXT_ROWS][SCREEN_WIDTH];

/* Starts a new text. With an indent, long lines continue that far to the right,
   and lines that start in the first column are shown as headings. */
void text_clear(unsigned char indent);

void text_add(const char *text); /* in PETSCII, like all strings in the program */

/* Adds a part of uci_reply[], which is ASCII, up to but not including "end". */
void text_add_reply(unsigned char start, unsigned char end);

/* Shows the text from the given row, up to its end or the given number of rows. */
void text_show(unsigned char index, unsigned char screen_row, unsigned char height);

#endif
