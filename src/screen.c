#include "screen.h"

#include <c64.h>
#include <cbm.h>
#include <string.h>

#include "line.h"

#include <ascii_charmap.h>

char read_key(void) {
    char key;

    do {
        key = cbm_k_getin();
    } while (!key);
    if (key >= 'A' && key <= 'Z') key += 'a' - 'A'; /* the letters without SHIFT */
    return key;
}

static void draw_line(unsigned char row, unsigned char reverse, unsigned char color,
                      const char *text) {
    line_start(row, reverse);
    line_add(text);
    line_end(color);
}

void show_line(unsigned char row, unsigned char color, const char *text) {
    draw_line(row, 0, color, text);
}

void show_title(const char *heading, const char *name, const char *right) {
    line_start(TITLE_ROW, REVERSE);
    line_add(heading);
    line_add(name);
    line_right(COLOR_LIGHTBLUE, right);
    line_end(COLOR_LIGHTBLUE);
}

void show_message(unsigned char color, const char *text, const char *hint) {
    show_line(MESSAGE_ROW, color, text);
    if (strlen(text) > SCREEN_WIDTH) {
        show_line(MESSAGE_ROW + 1, color, text + SCREEN_WIDTH);
    } else {
        show_line(MESSAGE_ROW + 1, COLOR_YELLOW, hint);
    }
}

void show_keys(const char *first, const char *second) {
    draw_line(KEYS_ROW, REVERSE, COLOR_LIGHTBLUE, first);
    draw_line(KEYS_ROW + 1, REVERSE, COLOR_LIGHTBLUE, second);
}
