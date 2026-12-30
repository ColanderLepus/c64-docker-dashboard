#include "screen.h"

#include <c64.h>
#include <stdlib.h>
#include <string.h>

/* The row that is being drawn */
static unsigned char *line;
static unsigned char length;  /* what is drawn so far */
static unsigned char limit = SCREEN_WIDTH;
static unsigned char reverse; /* added to each screen code */
static unsigned char right;   /* where the part at the right starts */
static unsigned char right_color;

void line_start(unsigned char row, unsigned char reverse_or_0) {
    line = SCREEN + row * SCREEN_WIDTH;
    length = 0;
    reverse = reverse_or_0;
    right = SCREEN_WIDTH;
}

void line_add(const char *text) {
    const char *next = text; /* a local variable is faster to read than a parameter */
    unsigned char c;

    while (length != limit && (c = *next) != 0) {
        if (c >= 0x40) c -= 0x40; /* PETSCII to screen code */
        if (c >= 0x80) c -= 0x40;
        c |= reverse;
        line[length] = c;
        ++length;
        ++next;
    }
}

static void fill_to(unsigned char column) {
    memset(line + length, BLANK | reverse, column - length);
    length = column;
}

/* There is always a space before the next part. */
void line_column(const char *text, unsigned char next) {
    limit = next - 1;
    line_add(text);
    limit = SCREEN_WIDTH;
    fill_to(next);
}

void line_right(unsigned char color, const char *text) {
    right = SCREEN_WIDTH - strlen(text);
    right_color = color;
    if (length >= right) length = right - 1;
    fill_to(right);
    line_add(text);
}

void line_end(unsigned char color) {
    fill_to(SCREEN_WIDTH);
    line += COLORS - SCREEN;
    memset(line, color, right);
    memset(line + right, right_color, SCREEN_WIDTH - right);
}

static void draw_line(unsigned char row, unsigned char reverse_or_0, unsigned char color,
                      const char *text) {
    line_start(row, reverse_or_0);
    line_add(text);
    line_end(color);
}

void show_line(unsigned char row, unsigned char color, const char *text) {
    draw_line(row, 0, color, text);
}

void show_title(const char *heading, const char *name, const char *right_text) {
    line_start(TITLE_ROW, REVERSE);
    line_add(heading);
    line_add(name);
    line_right(COLOR_LIGHTBLUE, right_text);
    line_end(COLOR_LIGHTBLUE);
}

void show_message(unsigned char color, const char *text, const char *hint) {
    show_line(MESSAGE_ROW, color, text);
    show_line(MESSAGE_ROW + 1, COLOR_YELLOW, hint);
}

void show_keys(const char *first, const char *second) {
    draw_line(KEYS_ROW, REVERSE, COLOR_LIGHTBLUE, first);
    draw_line(KEYS_ROW + 1, REVERSE, COLOR_LIGHTBLUE, second);
}

void append_number(char *text, unsigned int number) {
    utoa(number, text + strlen(text), 10);
}
