/* The parts that all screens have in common. */
#ifndef SCREEN_H
#define SCREEN_H

/* All texts in the program are in ASCII, like those from Docker. Only the screen, the keyboard
   and the disk have codes of their own. That is why every file that has texts in it includes
   ascii_charmap.h: without it, the compiler would turn them into PETSCII. */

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

/* Waits for a key. */
char read_key(void);

void show_line(unsigned char row, unsigned char color, const char *text);
void show_title(const char *heading, const char *name, const char *right);
/* A text that is too long for one row takes the place of the hint too. */
void show_message(unsigned char color, const char *text, const char *hint);
void show_keys(const char *first, const char *second);

#endif
