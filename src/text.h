/* A text of any length, broken into rows that fit the screen. If it gets too
   long, only the last rows are kept. */
#ifndef TEXT_H
#define TEXT_H

#define TEXT_ROWS 200

extern unsigned char text_count; /* rows */

/* Starts a new text. With an indent, long lines continue that far to the right,
   and lines that start in the first column are shown as headings. */
void text_clear(unsigned char indent);

void text_put(unsigned char ascii);
void text_add(const char *text); /* in PETSCII, like all strings in the program */

/* Shows a row of the text, or an empty one after the end. */
void text_show(unsigned char index, unsigned char screen_row);

#endif
