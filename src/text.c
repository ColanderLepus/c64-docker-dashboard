#include "text.h"

#include <c64.h>
#include <string.h>

#include "screen.h"
#include "uci.h"

#define SCREEN ((unsigned char *)0x0400)
#define COLORS ((unsigned char *)0xD800)

#define BLANK 0x20
#define NO_COLUMN 0xFF /* the next character starts a new row */

unsigned char text_count;

static unsigned char rows[TEXT_ROWS][SCREEN_WIDTH]; /* in screen codes */
static unsigned char next;                          /* the oldest row, once all are in use */
static unsigned char *current;
static unsigned char column;
static unsigned char wrap_indent;

/* Logs can have color codes: ESC [ numbers letter */
static enum { NO_ESCAPE, ESCAPE_START, ESCAPE_CODE } escape;

/* The C64 lacks some characters, which get the closest one that it has. */
static unsigned char to_screen_code(unsigned char ascii) {
    if (ascii >= 0x61 && ascii <= 0x7A) return ascii - 0x60; /* a-z */
    if (ascii >= 0x20 && ascii <= 0x5A && ascii != 0x40) return ascii;
    switch (ascii) {
        case 0x40: return 0x00; /* @ */
        case 0x5B:              /* [ */
        case 0x7B: return 0x1B; /* { */
        case 0x5C: return 0x2F; /* \ */
        case 0x5D:              /* ] */
        case 0x7D: return 0x1D; /* } */
        case 0x5E: return 0x1E; /* ^ */
        case 0x5F: return 0x64; /* _ */
        case 0x60: return 0x27; /* ` */
        case 0x7C: return 0x5D; /* | */
        case 0x7E: return 0x2D; /* ~ */
    }
    return 0x3F; /* ? */
}

static void new_row(unsigned char indent) {
    current = rows[next];
    memset(current, BLANK, SCREEN_WIDTH);
    if (++next == TEXT_ROWS) next = 0;
    if (text_count < TEXT_ROWS) ++text_count;
    column = indent;
}

void text_clear(unsigned char indent) {
    text_count = 0;
    next = 0;
    column = NO_COLUMN;
    wrap_indent = indent;
    escape = NO_ESCAPE;
}

void text_put(unsigned char ascii) {
    if (escape == ESCAPE_START) {
        escape = (ascii == 0x5B) ? ESCAPE_CODE : NO_ESCAPE;
        return;
    }
    if (escape == ESCAPE_CODE) {
        if (ascii >= 0x40) escape = NO_ESCAPE;
        return;
    }
    if (ascii == 0x0A) {
        if (column == NO_COLUMN) new_row(0); /* an empty line */
        column = NO_COLUMN;
        return;
    }
    if (ascii == 0x1B) {
        escape = ESCAPE_START;
        return;
    }
    if (ascii == 0x09) ascii = 0x20;                              /* tab */
    if (ascii < 0x20 || (ascii >= 0x7F && ascii < 0xC0)) return; /* also the rest of a UTF-8 character */

    if (column == NO_COLUMN) {
        new_row(0);
    } else if (column == SCREEN_WIDTH) {
        new_row(wrap_indent);
    }
    current[column] = to_screen_code(ascii);
    ++column;
}

void text_add(const char *text) {
    for (; *text; ++text) text_put(*text == '\n' ? 0x0A : to_ascii(*text));
}

void text_show(unsigned char index, unsigned char screen_row) {
    unsigned int offset = screen_row * SCREEN_WIDTH;
    unsigned int row = index;
    unsigned char color = COLOR_WHITE;

    if (index >= text_count) {
        memset(SCREEN + offset, BLANK, SCREEN_WIDTH);
        return;
    }
    if (text_count == TEXT_ROWS) row += next;
    if (row >= TEXT_ROWS) row -= TEXT_ROWS;
    if (wrap_indent && rows[row][0] != BLANK) color = COLOR_LIGHTBLUE;
    memcpy(SCREEN + offset, rows[row], SCREEN_WIDTH);
    memset(COLORS + offset, color, SCREEN_WIDTH);
}
