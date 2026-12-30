#include "text.h"

#include <c64.h>
#include <string.h>

#include "uci.h"

#define NO_COLUMN 0xFF /* the next character starts a new row */

unsigned char text_count;
unsigned char text_rows[TEXT_ROWS][SCREEN_WIDTH];

static unsigned char next; /* the oldest row, once all are in use */
static unsigned char *current;
static unsigned char column;
static unsigned char wrap_indent;

/* Logs can have color codes: ESC [ numbers letter */
static enum { NO_ESCAPE, ESCAPE_START, ESCAPE_CODE } escape;

/* The screen codes of [ \ ] ^ _ ` and of { | } ~, or of the closest character that
   the C64 has. */
static const unsigned char codes_5b[] = {0x1B, 0x2F, 0x1D, 0x1E, 0x64, 0x27};
static const unsigned char codes_7b[] = {0x1B, 0x5D, 0x1D, 0x2D};

static void new_row(unsigned char indent) {
    current = text_rows[next];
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

/* Adds an ASCII character. Logs have thousands of them, so it is in a variable: a
   parameter would take almost as long as all of this. */
static unsigned char c;

static void add_character(void) {
    if (escape != NO_ESCAPE) {
        if (escape == ESCAPE_START) {
            escape = (c == 0x5B) ? ESCAPE_CODE : NO_ESCAPE;
        } else if (c >= 0x40) {
            escape = NO_ESCAPE;
        }
        return;
    }

    if (c < 0x20) {
        if (c == 0x0A) {
            if (column == NO_COLUMN) new_row(0); /* an empty line */
            column = NO_COLUMN;
            return;
        }
        if (c == 0x1B) escape = ESCAPE_START;
        if (c != 0x09) return;
        c = BLANK; /* tab */
    } else if (c >= 0x5B) {
        if (c <= 0x60) {
            c = codes_5b[c - 0x5B];
        } else if (c <= 0x7A) {
            c -= 0x60; /* a-z */
        } else if (c <= 0x7E) {
            c = codes_7b[c - 0x7B];
        } else if (c < 0xC0) {
            return; /* the rest of a UTF-8 character */
        } else {
            c = 0x3F; /* its first byte, as "?" */
        }
    } else if (c == 0x40) {
        c = 0x00; /* @ */
    }

    if (column >= SCREEN_WIDTH) new_row(column == NO_COLUMN ? 0 : wrap_indent);
    current[column] = c;
    ++column;
}

void text_add(const char *text) {
    for (; *text; ++text) {
        c = *text;
        TO_ASCII(c)
        if (c == '\n') c = 0x0A;
        add_character();
    }
}

void text_add_reply(unsigned char start, unsigned char end) {
    unsigned char i = start;
    unsigned char last = end; /* faster to read than a parameter */

    for (; i != last; ++i) {
        c = uci_reply[i];
        add_character();
    }
}

void text_show(unsigned char index, unsigned char screen_row, unsigned char height) {
    unsigned char *screen = SCREEN + screen_row * SCREEN_WIDTH;
    unsigned char *from;
    unsigned int row = index;
    unsigned char i;
    unsigned char color = COLOR_WHITE;

    if (text_count == TEXT_ROWS) row += next;
    if (row >= TEXT_ROWS) row -= TEXT_ROWS;
    from = text_rows[row];

    for (i = 0; i != height && index + i != text_count; ++i) {
        if (wrap_indent) color = (*from == BLANK) ? COLOR_WHITE : COLOR_LIGHTBLUE;
        memcpy(screen, from, SCREEN_WIDTH);
        memset(screen + (COLORS - SCREEN), color, SCREEN_WIDTH);
        screen += SCREEN_WIDTH;
        from += SCREEN_WIDTH;
        if (from == text_rows[TEXT_ROWS]) from = text_rows[0];
    }
}
