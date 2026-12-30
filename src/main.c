/*
 * dockman64: a Docker manager for the Commodore 64 Ultimate.
 *
 * The "Command Interface" option must be enabled in the Ultimate's menu.
 * Without it, and in VICE, it shows made-up containers.
 */
#include <c64.h>
#include <conio.h>
#include <stddef.h>
#include <string.h>
#include <time.h>

#include "config.h"
#include "docker.h"
#include "screen.h"
#include "text.h"
#include "uci.h"
#include "view.h"

/* Screen layout, between the rows in screen.h */
#define LIST_ROW 2
#define LIST_HEIGHT 17
#define LINE_ROW 19
#define STATUS_ROW 20

/* The columns of the list: the name, the usage of the CPU and memory, and the state */
#define USAGE_COLUMN 19

/* The screen to change the address */
#define PROMPT_ROW 3
#define INPUT_ROW 5
#define HELP_ROW 7

static struct container_list list;

/* A refresh is loaded into the memory of the information and log pages, which are not
   open then. It is copied when it is complete, so that a failed one leaves the list as
   it was. */
#define NEW_LIST ((struct container_list *)text_rows)
typedef char new_list_fits[sizeof(list) <= sizeof(text_rows) ? 1 : -1]; /* or it won't compile */

static unsigned char outdated; /* the last refresh failed */
static unsigned char selected; /* index in the list */
static unsigned char top;      /* index of the container on the first row */
static unsigned char measured; /* index of the container whose usage is measured next */
static unsigned char demo;

/* In the order of the states in docker.h */
static const unsigned char state_colors[] = {
    COLOR_LIGHTGREEN, COLOR_YELLOW,   COLOR_LIGHTRED, COLOR_YELLOW, COLOR_YELLOW, COLOR_LIGHTRED,
    COLOR_YELLOW,     COLOR_LIGHTRED, COLOR_YELLOW,   COLOR_YELLOW, COLOR_YELLOW,
};

static void draw_title(void) {
    static char count[13];
    unsigned char i;
    unsigned char running = 0;

    for (i = 0; i < list.count; ++i) {
        if (list.items[i].state <= UNHEALTHY) ++running;
    }
    count[0] = 0;
    append_number(count, running);
    strcat(count, "/");
    append_number(count, list.count);
    strcat(count, " up ");
    show_title(" Docker ", demo ? "demo data" : docker_address, outdated ? "outdated " : count);
}

static unsigned char is_on_screen(unsigned char index) {
    return index >= top && index < top + LIST_HEIGHT && index < list.count;
}

static void draw_container(unsigned char index) {
    const struct container *item = &list.items[index];

    line_start(LIST_ROW + index - top, (index == selected && index < list.count) ? REVERSE : 0);
    if (index < list.count) {
        if (item->state <= PAUSED) {
            line_column(item->name, USAGE_COLUMN);
            line_add(item->usage);
        } else {
            line_add(item->name);
        }
        line_right(state_colors[item->state], state_names[item->state]);
    }
    line_end(COLOR_WHITE);
}

static void draw_status(void) {
    show_line(STATUS_ROW, COLOR_WHITE, list.count ? list.items[selected].status : "");
}

static void draw_list(void) {
    unsigned char row;

    for (row = 0; row < LIST_HEIGHT; ++row) draw_container(top + row);
    draw_status();
}

static void show_list_keys(void) {
    show_keys(" S start/stop I info  R refresh  Q quit", " T restart    L logs  A address  M more");
}

/* Draws the whole screen, except for the messages. */
static void draw_screen(void) {
    clrscr();
    draw_title();
    memset(SCREEN + LINE_ROW * SCREEN_WIDTH, LINE, SCREEN_WIDTH);
    memset(COLORS + LINE_ROW * SCREEN_WIDTH, COLOR_LIGHTBLUE, SCREEN_WIDTH);
    show_list_keys();
    draw_list();
}

/* What there is to say about the list, instead of the last message. */
static void show_note(void) {
    const char *note = "";

    if (demo) {
        note = "no command interface: this is demo data";
    } else if (list.more) {
        note = "there are more than fit in this list";
    } else if (!list.count) {
        note = "no containers";
    }
    show_message(COLOR_YELLOW, note, "");
}

static void show_error(void) {
    show_message(COLOR_LIGHTRED, docker_error, docker_hint);
}

static void scroll_to_selected(void) {
    if (selected < top) top = selected;
    if (selected >= top + LIST_HEIGHT) top = selected - LIST_HEIGHT + 1;
}

/* Selects the next or the previous container. */
static void select_container(unsigned char index) {
    unsigned char old_selected = selected;
    unsigned char old_top = top;
    unsigned int to, from;

    selected = index;
    scroll_to_selected();
    if (top != old_top) {
        /* The other rows move by one, which is much faster than drawing them all. */
        to = from = LIST_ROW * SCREEN_WIDTH;
        if (top > old_top) {
            from += SCREEN_WIDTH;
        } else {
            to += SCREEN_WIDTH;
        }
        memmove(SCREEN + to, SCREEN + from, (LIST_HEIGHT - 1) * SCREEN_WIDTH);
        memmove(COLORS + to, COLORS + from, (LIST_HEIGHT - 1) * SCREEN_WIDTH);
    }
    draw_container(old_selected);
    draw_container(selected);
    draw_status();
}

/* Selects the same container in the new list, where it may have moved. If it is gone,
   the selection stays in the same place. */
static void find_selected(void) {
    unsigned char i;

    for (i = 0; list.count && i < NEW_LIST->count; ++i) {
        if (strcmp(NEW_LIST->items[i].name, list.items[selected].name) == 0) {
            selected = i;
            return;
        }
    }
    if (selected >= NEW_LIST->count) selected = NEW_LIST->count ? NEW_LIST->count - 1 : 0;
}

/* The usage is the last part of a container. */
#define USAGE_SIZE (sizeof(struct container) - offsetof(struct container, usage))

/* Takes what is known about the usage over to the new list. Most containers are still in
   the same place there, so it looks there first. */
static void keep_usage(void) {
    struct container *item = NEW_LIST->items;
    const struct container *old;
    unsigned char i, j, left;

    for (i = 0; i < NEW_LIST->count; ++i, ++item) {
        if (item->state > PAUSED) continue;
        j = i;
        for (left = list.count; left; --left, ++j) {
            if (j >= list.count) j = 0;
            old = &list.items[j];
            if (memcmp(old->id, item->id, sizeof(item->id)) == 0) {
                memcpy(item->usage, old->usage, USAGE_SIZE);
                break;
            }
        }
    }
}

/* Shows the list after containers came or went. */
static void show_list(void) {
    if (top + LIST_HEIGHT > list.count) {
        top = (list.count > LIST_HEIGHT) ? list.count - LIST_HEIGHT : 0;
    }
    scroll_to_selected();
    draw_title();
    draw_list();
    show_note();
}

static void refresh(void) {
    if (!demo) {
        show_message(COLOR_LIGHTBLUE, "loading...", "");
        outdated = !docker_load(NEW_LIST);
        if (outdated) {
            draw_title();
            show_error();
            return;
        }
        find_selected();
        keep_usage();
        list.count = NEW_LIST->count;
        list.more = NEW_LIST->more;
        memcpy(list.items, NEW_LIST->items, list.count * sizeof(struct container));
    }
    show_list();
}

/* Fetches one container again. Returns 0 if it had to refresh the whole list: then the
   container is gone, or the message says what is wrong. */
static unsigned char update(unsigned char index) {
    if (!demo && !docker_update(&list.items[index])) {
        refresh();
        return 0;
    }
    if (is_on_screen(index)) draw_container(index);
    if (index == selected) draw_status();
    draw_title();
    return 1;
}

/* Updates the selected container, whose status says how long it has been up, and those that
   are starting or unhealthy, until a key is pressed. Docker calls a container unhealthy
   after a pause too, until its next health check. */
static void update_states(void) {
    unsigned char i, state;

    for (i = 0; i < list.count && !kbhit(); ++i) {
        state = list.items[i].state;
        if ((i == selected || state == STARTING || state == UNHEALTHY) && !update(i)) return;
    }
}

/* Measures what a container on the screen uses, if it is up. */
static void update_usage(unsigned char index) {
    struct container *item = &list.items[index];

    if (item->state > PAUSED) return;
    if (docker_usage(item)) {
        draw_container(index);
    } else {
        update(index); /* it has stopped, or there is something wrong with the server */
    }
}

/* Takes the selected container out of the list. */
static void remove_selected(void) {
    struct container *item = &list.items[selected];

    --list.count;
    memmove(item, item + 1, (list.count - selected) * sizeof(struct container));
    if (selected == list.count && selected > 0) --selected;
    show_list();
}

/* Asks whether to do this with the selected container. */
static unsigned char confirm(const char *action) {
    show_message(COLOR_YELLOW, "", "");
    line_start(MESSAGE_ROW, 0);
    line_add(action);
    line_add(" ");
    line_add(list.items[selected].name);
    line_add("? y/n");
    line_end(COLOR_YELLOW);
    if (cgetc() == 'y') return 1;
    show_note();
    return 0;
}

/* Does something with the selected container, which has the given state on the screen
   meanwhile. The actions are those of docker_act(). */
static void act(const char *action, unsigned char state) {
    struct container *item = &list.items[selected];
    unsigned char old_state = item->state;
    unsigned char done = 1;

    show_message(COLOR_LIGHTBLUE, "working...", "");
    item->state = state;
    draw_container(selected);
    if (demo) {
        demo_act(item, action);
    } else {
        done = docker_act(item, action);
        item->state = old_state;
    }

    if (!done) {
        draw_container(selected);
        show_error();
    } else if (state == REMOVING) {
        remove_selected();
    } else if (update(selected)) {
        show_note();
    } else if (outdated) {
        draw_container(selected); /* as it was: the new state is not known */
    }
}

/* The actions that have no key of their own. It shows only what is possible: Docker does not
   remove a container that is up. Every other key goes back. */
static void open_menu(void) {
    unsigned char state = list.items[selected].state;
    char key;

    if (state > RESTARTING) {
        show_keys(" D remove", " RUN/STOP back");
    } else if (state == PAUSED) {
        show_keys(" P resume   K kill", " RUN/STOP back");
    } else {
        show_keys(" P pause    K kill", " RUN/STOP back");
    }
    key = cgetc();
    show_list_keys();

    if (state > RESTARTING) {
        if (key == 'd' && confirm("remove")) act("remove", REMOVING);
    } else if (key == 'k') {
        if (confirm("kill")) act("kill", STOPPING);
    } else if (key == 'p') {
        if (state == PAUSED) {
            act("unpause", RUNNING);
        } else {
            act("pause", PAUSED);
        }
    }
}

/* Lets the user type the address. Returns 0 if they cancelled. */
static unsigned char edit_address(void) {
    static char text[ADDRESS_SIZE];
    unsigned char length;
    char key;

    strcpy(text, docker_address);
    length = strlen(text);

    clrscr();
    show_title(" dockman64", "", "");
    show_line(PROMPT_ROW, COLOR_WHITE, " Address of the Docker server:");
    show_line(HELP_ROW, COLOR_LIGHTBLUE, " For example 10.0.0.10:2375");
    show_line(HELP_ROW + 1, COLOR_LIGHTBLUE, " Without a port, 2375 is used.");
    show_keys(" RETURN save", " RUN/STOP cancel");
    textcolor(COLOR_LIGHTGREEN); /* of the cursor */

    for (;;) {
        line_start(INPUT_ROW, 0);
        line_add(" ");
        line_add(text);
        line_end(COLOR_LIGHTGREEN);
        gotoxy(1 + length, INPUT_ROW);
        cursor(1);
        key = cgetc();
        cursor(0);

        if (key == KEY_STOP) return 0;
        if (key == KEY_RETURN) {
            if (docker_set_address(text)) return 1;
            show_message(COLOR_LIGHTRED, "this is not a valid address", "");
        } else if (key == KEY_DELETE) {
            if (length) text[--length] = 0;
        } else if (length < ADDRESS_SIZE - 1 &&
                   ((key >= 'a' && key <= 'z') || (key >= '-' && key <= ':' && key != '/'))) {
            text[length++] = key; /* a letter, a digit, or one of - . : */
            text[length] = 0;
        }
    }
}

/* Asks for the address, saves it, and shows the containers there. Returns 0 if
   the user cancelled. */
static unsigned char change_address(void) {
    unsigned char saved;

    if (!edit_address()) return 0;
    show_message(COLOR_LIGHTBLUE, "saving...", "");
    saved = config_save(docker_address);

    list.count = 0; /* these are on the old server */
    selected = 0;
    draw_screen();
    refresh();
    if (!saved && !outdated) {
        show_message(COLOR_YELLOW, "the address was not saved:", config_error);
    }
    return 1;
}

static unsigned char load_address(void) {
    static char text[ADDRESS_SIZE];

    return config_load(text, sizeof(text)) && docker_set_address(text);
}

/* Waits for a key, and keeps the list up to date meanwhile: the states every second, and
   the usage in between. It starts with that after half a second, so that it is not in the
   way of someone who presses one key after another. */
static char wait_key(void) {
    unsigned int start = (unsigned int)clock() - TICKS_PER_SECOND / 2;
    unsigned char measuring = 0;

    while (!kbhit()) {
        if (outdated) continue;
        if ((unsigned int)clock() - start >= TICKS_PER_SECOND) {
            update_states();
            start = (unsigned int)clock();
            if (!is_on_screen(measured)) measured = top; /* all were, or the list has scrolled */
            measuring = !demo;
        } else if (measuring && is_on_screen(measured)) {
            update_usage(measured);
            ++measured;
        }
    }
    return cgetc();
}

int main(void) {
    char key;

    bordercolor(COLOR_BLACK);
    bgcolor(COLOR_BLACK);
    clrscr();

    demo = !uci_present();
    if (demo) demo_load(&list);
    if (demo || load_address()) {
        draw_screen();
        refresh();
    } else if (!change_address()) {
        clrscr();
        return 0;
    }

    for (;;) {
        key = wait_key();
        switch (key) {
            case KEY_DOWN:
                if (selected + 1 < list.count) select_container(selected + 1);
                break;
            case KEY_UP:
                if (selected > 0) select_container(selected - 1);
                break;
            case 's':
                if (!list.count) break;
                if (list.items[selected].state > RESTARTING) {
                    act("start", STARTING);
                } else if (confirm("stop")) {
                    act("stop", STOPPING);
                }
                break;
            case 't':
                if (list.count && confirm("restart")) act("restart", RESTARTING);
                break;
            case 'm':
                if (list.count) open_menu();
                break;
            case 'r':
                refresh();
                break;
            case 'i':
            case 'l':
                if (!list.count) break;
                view_container(&list.items[selected], key, demo);
                draw_screen();
                break;
            case 'a':
                if (demo) {
                    show_note(); /* there is no server */
                } else if (!change_address()) {
                    draw_screen();
                }
                break;
            case 'q':
                clrscr();
                return 0;
        }
    }
}
