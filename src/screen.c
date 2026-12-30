#include "screen.h"

#include <c64.h>
#include <conio.h>
#include <string.h>

void clear_to(unsigned char column) {
    cclear(column - wherex());
}

void put_right(unsigned char color, const char *text) {
    clear_to(SCREEN_WIDTH - 1 - strlen(text));
    textcolor(color);
    cputs(text);
    cputc(' ');
}

void show_line(unsigned char row, unsigned char color, const char *text) {
    textcolor(color);
    cputsxy(0, row, text);
    if (strlen(text) < SCREEN_WIDTH) clear_to(SCREEN_WIDTH); /* else already on the next row */
}

void show_message(unsigned char color, const char *text, const char *hint) {
    show_line(MESSAGE_ROW, color, text);
    show_line(MESSAGE_ROW + 1, COLOR_YELLOW, hint);
}

void draw_keys(const char *first, const char *second) {
    revers(1);
    show_line(KEYS_ROW, COLOR_LIGHTBLUE, first);
    show_line(KEYS_ROW + 1, COLOR_LIGHTBLUE, second);
    revers(0);
}
