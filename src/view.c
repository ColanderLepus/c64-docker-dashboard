#include "view.h"

#include <c64.h>
#include <conio.h>
#include <stdio.h>

#include "screen.h"
#include "text.h"

#define TEXT_ROW 2
#define TEXT_HEIGHT 20

static unsigned char top; /* row of the text at the top of the screen */

static unsigned char last_top(void) {
    return (text_count > TEXT_HEIGHT) ? text_count - TEXT_HEIGHT : 0;
}

static void draw_title(const struct container *item, char page) {
    static char position[12];
    unsigned char bottom = (text_count > TEXT_HEIGHT) ? top + TEXT_HEIGHT : text_count;

    revers(1);
    textcolor(COLOR_LIGHTBLUE);
    gotoxy(0, TITLE_ROW);
    cprintf(" %s %.21s", page == 'l' ? "Logs" : "Info", item->name); /* what fits */
    sprintf(position, "%u-%u/%u", text_count ? top + 1 : 0, bottom, text_count);
    put_right(COLOR_LIGHTBLUE, position);
    revers(0);
}

static void draw_text(void) {
    unsigned char row;

    for (row = 0; row < TEXT_HEIGHT; ++row) text_show(top + row, TEXT_ROW + row);
}

static unsigned char load(const struct container *item, char page, unsigned char demo) {
    if (page == 'l') {
        text_clear(0);
        return demo ? demo_logs() : docker_logs(item);
    }
    text_clear(1);
    return demo ? demo_info(item) : docker_info(item);
}

static void open_page(const struct container *item, char page, unsigned char demo) {
    text_clear(0);
    clrscr();
    draw_title(item, page);
    draw_keys(" CRSR up/down  F1/F7 page  R refresh", " I info  L logs  RUN/STOP back");
    show_message(COLOR_LIGHTBLUE, "loading...", "");

    if (!load(item, page, demo)) {
        text_clear(0);
        show_message(COLOR_LIGHTRED, docker_error, "press r to try again");
        return;
    }
    show_message(COLOR_WHITE, "", "");
    if (!text_count) text_add("(empty)");
    top = (page == 'l') ? last_top() : 0; /* the end of a log is the newest */
    draw_title(item, page);
    draw_text();
}

void view_container(const struct container *item, char page, unsigned char demo) {
    char key = page;
    int new_top;

    for (;;) {
        new_top = top;
        switch (key) {
            case 'i':
            case 'l':
                page = key;
                open_page(item, page, demo);
                new_top = top;
                break;
            case 'r':
                open_page(item, page, demo);
                new_top = top;
                break;
            case KEY_UP:
                --new_top;
                break;
            case KEY_DOWN:
                ++new_top;
                break;
            case KEY_F1:
                new_top -= TEXT_HEIGHT;
                break;
            case KEY_F7:
                new_top += TEXT_HEIGHT;
                break;
            case KEY_STOP:
                return;
        }

        if (new_top > last_top()) new_top = last_top();
        if (new_top < 0) new_top = 0;
        if (new_top != top) {
            top = (unsigned char)new_top;
            draw_title(item, page);
            draw_text();
        }
        key = cgetc();
    }
}
