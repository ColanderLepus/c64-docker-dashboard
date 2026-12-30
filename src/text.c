#include "text.h"

#include <c64.h>
#include <string.h>

#include "line.h"
#include "uci.h"

#include <ascii_charmap.h>

#define NO_COLUMN 0xFF /* the next character starts a new row */

unsigned char text_count;
unsigned char text_rows[TEXT_ROWS][SCREEN_WIDTH];

static unsigned char next; /* the oldest row, once all are in use */
static unsigned char *current;
static unsigned char column;
static unsigned char wrap_indent;

/* Logs can have color codes: ESC [ numbers letter */
static enum { NO_ESCAPE, ESCAPE_START, ESCAPE_CODE } escape;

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

/* Adds a character. Logs have thousands of them, so it is in a variable: a parameter would
   take almost as long as all of this. */
static unsigned char c;

static void add_character(void) {
    if (escape != NO_ESCAPE) {
        if (escape == ESCAPE_START) {
            escape = (c == '[') ? ESCAPE_CODE : NO_ESCAPE;
        } else if (c >= 0x40) {
            escape = NO_ESCAPE;
        }
        return;
    }

    if (c >= 0x40) {
        if (c < 0x80) {
            c = screen_codes[c];
        } else if (c < 0xC0) {
            return; /* the rest of a UTF-8 character */
        } else {
            c = '?'; /* its first byte */
        }
    } else if (c < 0x20) {
        if (c == '\n') {
            if (column == NO_COLUMN) new_row(0); /* an empty line */
            column = NO_COLUMN;
            return;
        }
        if (c == 0x1B) escape = ESCAPE_START;
        if (c != '\t') return;
        c = BLANK;
    }

    if (column >= SCREEN_WIDTH) new_row(column == NO_COLUMN ? 0 : wrap_indent);
    current[column] = c;
    ++column;
}

void text_add(const char *text) {
    const char *from = text;

    while ((c = *from) != 0) {
        add_character();
        ++from;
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

void text_show(unsigned char index) {
    unsigned char left = text_count - index;
    unsigned char row = TEXT_ROW;
    unsigned char color = COLOR_WHITE;
    unsigned int first = index;
    const unsigned char *from;

    if (left > TEXT_HEIGHT) left = TEXT_HEIGHT;
    if (text_count == TEXT_ROWS) first += next;
    if (first >= TEXT_ROWS) first -= TEXT_ROWS;
    from = text_rows[first];

    for (; left; --left) {
        if (wrap_indent) color = (*from == BLANK) ? COLOR_WHITE : COLOR_LIGHTBLUE;
        line_start(row, 0);
        line_codes(from);
        line_end(color);
        ++row;
        from += SCREEN_WIDTH;
        if (from == text_rows[0] + sizeof(text_rows)) from = text_rows[0];
    }
}
