/* The parts that all screens have in common. */
#ifndef SCREEN_H
#define SCREEN_H

#define SCREEN_WIDTH 40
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

/* Clears the rest of the line, up to the given column. */
void clear_to(unsigned char column);

/* Puts the text at the right edge, with one space after it, and clears the gap
   before it. */
void put_right(unsigned char color, const char *text);

void show_line(unsigned char row, unsigned char color, const char *text);
void show_message(unsigned char color, const char *text, const char *hint);
void draw_keys(const char *first, const char *second);

#endif
