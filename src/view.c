#include "view.h"

#include <c64.h>
#include <conio.h>
#include <string.h>

#include "screen.h"
#include "text.h"

#define TEXT_ROW 2
#define TEXT_HEIGHT 20

static unsigned char top; /* row of the text at the top of the screen */

static unsigned char last_top(void) {
    return (text_count > TEXT_HEIGHT) ? text_count - TEXT_HEIGHT : 0;
}

static void draw_title(const struct container *item, char page) {
    static char position[13];

    position[0] = 0;
    if (text_count) {
        append_number(position, top + 1);
        strcat(position, "-");
        append_number(position, (text_count > TEXT_HEIGHT) ? top + TEXT_HEIGHT : text_count);
        strcat(position, "/");
        append_number(position, text_count);
        strcat(position, " ");
    }
    show_title(page == 'l' ? " Logs " : " Info ", item->name, position);
}


static unsigned char load(const struct container *item, char page, unsigned char demo) {
    text_clear(page == 'i');
    if (page == 'l') {
        if (!demo) return docker_logs(item);
        demo_logs();
    } else {
        if (!demo) return docker_info(item);
        demo_info(item);
    }
    return 1;
}

static void open_page(const struct container *item, char page, unsigned char demo) {
    text_clear(0);
    clrscr();
    draw_title(item, page);
    show_keys(" CRSR up/down  F1/F7 page  R refresh", " I info  L logs  RUN/STOP back");
    show_message(COLOR_LIGHTBLUE, "loading...", "");

    if (!load(item, page, demo)) {
        text_clear(0);
        show_message(COLOR_LIGHTRED, docker_error, docker_hint);
        return;
    }
    show_message(COLOR_WHITE, "", "");
    if (!text_count) text_add("(empty)");
    top = (page == 'l') ? last_top() : 0; /* the end of a log is the newest */
    draw_title(item, page);
    text_show(top, TEXT_ROW, TEXT_HEIGHT);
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
                /* fall through */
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
            text_show(top, TEXT_ROW, TEXT_HEIGHT);
        }
        key = cgetc();
    }
}
