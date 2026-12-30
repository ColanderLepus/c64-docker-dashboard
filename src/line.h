/* To draw a row of the screen: line_start(), line_add() or line_column() for each part,
   perhaps line_right(), and line_end(). What does not fit is cut. This is faster than conio,
   and does not flicker, because every character is written only once. */
#ifndef LINE_H
#define LINE_H

#define REVERSE 0x80
void line_start(unsigned char row, unsigned char reverse); /* REVERSE or 0 */

/* Adds a text in ASCII. */
void line_add(const char *text);

/* The same, but the next part starts at the given column, with a space or more before it. */
void line_column(const char *text, unsigned char next);

/* A short text at the right, which has its own color. */
void line_right(unsigned char color, const char *text);

/* Fills the whole row, with screen codes. */
void line_codes(const unsigned char *codes);

/* The color is for everything but the part at the right. */
void line_end(unsigned char color);

/* The screen codes of the characters from 0x40 to 0x7F. Those from 0x20 on are the same as in
   ASCII. */
extern const unsigned char screen_codes[0x80];

#endif
