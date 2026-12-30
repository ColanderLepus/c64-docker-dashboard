/* The parts that all screens have in common. */
#ifndef SCREEN_H
#define SCREEN_H

#define SCREEN ((unsigned char *)0x0400)
#define COLORS ((unsigned char *)0xD800)
#define SCREEN_WIDTH 40

/* Screen codes */
#define BLANK 0x20
#define LINE 0x40

#define TITLE_ROW 0
#define MESSAGE_ROW 21 /* and the one below */
#define KEYS_ROW 23    /* and the one below */

#define KEY_STOP 3
#define KEY_RETURN 13
#define KEY_DOWN 17
#define KEY_DELETE 20
#define KEY_F1 133
#define KEY_F7 136
#define KEY_UP 145

/* To draw a row of the screen: line_start(), line_add() or line_column() for each part,
   perhaps line_right(), and line_end(). What does not fit is cut. This is faster than
   conio, and does not flicker, because every character is written only once. */
#define REVERSE 0x80
void line_start(unsigned char row, unsigned char reverse); /* REVERSE or 0 */
void line_add(const char *text);
void line_column(const char *text, unsigned char next); /* up to the column of the next part */
void line_right(unsigned char color, const char *text); /* at the right */
void line_end(unsigned char color);

void show_line(unsigned char row, unsigned char color, const char *text);
void show_title(const char *heading, const char *name, const char *right);
void show_message(unsigned char color, const char *text, const char *hint);
void show_keys(const char *first, const char *second);

/* Writes a number after the text that is there. */
void append_number(char *text, unsigned int number);

#endif
