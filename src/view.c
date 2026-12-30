#include "view.h"

#include <c64.h>
#include <conio.h>
#include <string.h>

#include "number.h"
#include "screen.h"
#include "text.h"

#include <ascii_charmap.h>

static const struct container *item;
static char page;         /* the key that opened it */
static unsigned char top; /* row of the text at the top of the screen */

static unsigned char last_top(void) {
    return (text_count > TEXT_HEIGHT) ? text_count - TEXT_HEIGHT : 0;
}

static void draw_title(void) {
    static char position[13]; /* e.g. "181-200/200 " */

    position[0] = 0;
    if (text_count) {
        strcpy(position, number_text(top + 1));
        strcat(position, "-");
        strcat(position, number_text(text_count - last_top() + top));
        strcat(position, "/");
        strcat(position, number_text(text_count));
        strcat(position, " ");
    }
    show_title(page == 'l' ? " Logs " : " Info ", item->name, position);
}

static void draw_text(void) {
    draw_title();
    text_show(top);
}

static void open_page(void) {
    unsigned char done;

    text_clear(0);
    clrscr();
    draw_title();
    show_keys(" CRSR up/down  F1/F7 page  R refresh", " I info  L logs  RUN/STOP back");
    show_message(COLOR_LIGHTBLUE, "loading...", "");

    text_clear(page == 'i');
    done = (page == 'l') ? docker_logs(item) : docker_info(item);
    if (!done) {
        text_clear(0);
        show_message(COLOR_LIGHTRED, docker_error, docker_hint);
        return;
    }
    show_message(COLOR_WHITE, "", "");
    if (!text_count) text_add("(empty)");
    top = (page == 'l') ? last_top() : 0; /* the end of a log is the newest */
    draw_text();
}

/* Shows the text from another row, as far as that is possible. */
static void scroll_to(unsigned char row) {
    if (row > TEXT_ROWS) row = 0; /* it was less than 0 */
    if (row > last_top()) row = last_top();
    if (row == top) return;
    top = row;
    draw_text();
}

void view_container(const struct container *container, char key) {
    item = container;
    for (;;) {
        switch (key) {
            case 'i':
            case 'l':
                page = key;
                /* fall through */
            case 'r':
                open_page();
                break;
            case KEY_UP:
                scroll_to(top - 1);
                break;
            case KEY_DOWN:
                scroll_to(top + 1);
                break;
            case KEY_F1:
                scroll_to(top - TEXT_HEIGHT);
                break;
            case KEY_F7:
                scroll_to(top + TEXT_HEIGHT);
                break;
            case KEY_STOP:
                return;
        }
        key = read_key();
    }
}
