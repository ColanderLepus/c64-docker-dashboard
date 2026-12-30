/*
 * dockman64: a Docker manager for the Commodore 64 Ultimate.
 *
 * The "Command Interface" option must be enabled in the Ultimate's menu.
 */
#include <c64.h>
#include <conio.h>
#include <stddef.h>
#include <string.h>

#include "address.h"
#include "config.h"
#include "docker.h"
#include "line.h"
#include "number.h"
#include "screen.h"
#include "text.h"
#include "uci.h"
#include "view.h"

#include <ascii_charmap.h>

/* Screen layout, between the rows in screen.h */
#define LIST_ROW 2
#define LIST_HEIGHT 17
#define LINE_ROW 19
#define STATUS_ROW 20

/* The columns of the list: the name, the usage of the CPU and memory, and the state */
#define USAGE_COLUMN 19

static struct container_list list;

/* A refresh is loaded into the memory of the information and log pages, which are not
   open then. It is copied when it is complete, so that a failed one leaves the list as
   it was. */
#define NEW_LIST ((struct container_list *)text_rows)
typedef char new_list_fits[sizeof(list) <= sizeof(text_rows) ? 1 : -1]; /* or it won't compile */

static unsigned char outdated;  /* the last refresh failed */
static unsigned char selected;  /* index in the list */
static unsigned char top;       /* index of the container on the first row */
static unsigned char measured;  /* index of the container whose usage is measured next */
static unsigned char more_keys; /* are the other keys shown? */

/* In the order of the states in docker.h */
static const unsigned char state_colors[] = {
    COLOR_LIGHTGREEN, COLOR_YELLOW,   COLOR_LIGHTRED, COLOR_YELLOW, COLOR_YELLOW, COLOR_LIGHTRED,
    COLOR_YELLOW,     COLOR_LIGHTRED, COLOR_YELLOW,   COLOR_YELLOW, COLOR_YELLOW,
};

/* Loops over many containers use a pointer instead, because this has to multiply. */
static struct container *item_at(unsigned char index) {
    return &list.items[index];
}

static void draw_title(void) {
    static char count[13];
    const struct container *item = list.items;
    unsigned char left;
    unsigned char running = 0;

    for (left = list.count; left; --left) {
        if (item->state <= UNHEALTHY) ++running;
        ++item;
    }
    strcpy(count, number_text(running));
    strcat(count, "/");
    strcat(count, number_text(list.count));
    strcat(count, " up ");
    show_title(" Docker ", docker_address, outdated ? "outdated " : count);
}

static unsigned char is_on_screen(unsigned char index) {
    return index >= top && index < top + LIST_HEIGHT && index < list.count;
}

static void draw_container(unsigned char index) {
    const struct container *item = item_at(index);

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
    show_line(STATUS_ROW, COLOR_WHITE, list.count ? item_at(selected)->status : "");
}

static void draw_list(void) {
    unsigned char row;

    for (row = 0; row < LIST_HEIGHT; ++row) draw_container(top + row);
    draw_status();
}

/* The keys don't fit on the screen together, but all of them work at any time. */
static void show_list_keys(void) {
    if (more_keys) {
        show_keys(" I info     L logs  R refresh", " A address  Q quit  M more");
    } else {
        show_keys(" S start/stop  P pause/resume  K kill", " T restart     D remove        M more");
    }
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

static void show_error(void) {
    show_message(COLOR_LIGHTRED, docker_error, docker_hint);
}

/* What there is to say about the list, instead of the last message. */
static void show_note(void) {
    const char *note = "";

    if (outdated) {
        show_error();
        return;
    }
    if (list.more) {
        note = "there are more than fit in this list";
    } else if (!list.count) {
        note = "no containers";
    }
    show_message(COLOR_YELLOW, note, "");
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

/* The usage is the last part of a container. */
#define USAGE_SIZE (sizeof(struct container) - offsetof(struct container, usage))

/* Finds the containers of the list in the new one, to keep their usage and the selection. They
   have the same order there, except that there may be others in between.
   If the selected one was created again, only its name is still the same. If it is gone, the
   selection stays in the same place. */
static void keep_known(void) {
    const struct container *old_selected = item_at(selected);
    const struct container *end = item_at(list.count);
    const struct container *next = list.items;
    const struct container *old;
    struct container *item = NEW_LIST->items;
    unsigned char found = !list.count;
    unsigned char i;

    for (i = 0; i != NEW_LIST->count; ++i) {
        if (!found && strcmp(item->name, old_selected->name) == 0) selected = i;
        for (old = next; old != end; ++old) {
            if (strcmp(item->id, old->id) != 0) continue;
            if (item->state <= PAUSED) memcpy(item->usage, old->usage, USAGE_SIZE);
            if (old == old_selected) {
                selected = i;
                found = 1;
            }
            next = old + 1;
            break;
        }
        ++item;
    }
    if (selected >= i) selected = i ? i - 1 : 0;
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
    show_message(COLOR_LIGHTBLUE, "loading...", "");
    outdated = !docker_load(NEW_LIST);
    if (outdated) {
        draw_title();
        show_note();
        return;
    }
    keep_known();
    list.count = NEW_LIST->count;
    list.more = NEW_LIST->more;
    memcpy(list.items, NEW_LIST->items, list.count * sizeof(struct container));
    show_list();
}

/* Fetches one container again. Returns 0 if it had to refresh the whole list: then the
   container is gone, or the message says what is wrong. */
static unsigned char update(unsigned char index) {
    struct container *item = item_at(index);
    unsigned char old_state = item->state;

    if (outdated || !docker_update(item)) {
        refresh();
        return 0;
    }
    if (item->state != old_state) {
        if (is_on_screen(index)) draw_container(index);
        draw_title();
    }
    if (index == selected) draw_status();
    return 1;
}

/* Updates the selected container, whose status says how long it has been up, and those that
   are starting or unhealthy, until a key is pressed. Docker calls a container unhealthy
   after a pause too, until its next health check. */
static void update_states(void) {
    const struct container *item = list.items;
    unsigned char i;

    for (i = 0; i < list.count && !kbhit(); ++i) {
        if ((i == selected || item->state == STARTING || item->state == UNHEALTHY) && !update(i)) {
            return;
        }
        ++item;
    }
}

/* Measures what a container on the screen uses, if it is up. */
static void update_usage(unsigned char index) {
    struct container *item = item_at(index);

    if (item->state > PAUSED) return;
    if (docker_usage(item)) {
        draw_container(index);
    } else {
        update(index); /* it has stopped, or there is something wrong with the server */
    }
}

/* Takes the selected container out of the list. */
static void remove_selected(void) {
    struct container *item = item_at(selected);

    --list.count;
    memmove(item, item + 1, (list.count - selected) * sizeof(struct container));
    if (selected == list.count && selected > 0) --selected;
    show_list();
}

/* Asks whether to do this with the selected container. */
static unsigned char confirm(const char *action) {
    line_start(MESSAGE_ROW, 0);
    line_add(action);
    line_add(" ");
    line_add(item_at(selected)->name);
    line_add("? y/n");
    line_end(COLOR_YELLOW);
    show_line(MESSAGE_ROW + 1, COLOR_YELLOW, "");
    if (read_key() == 'y') return 1;
    show_note();
    return 0;
}

/* Does something with the selected container, which has the given state on the screen
   meanwhile. It asks first if the container does not stay up. The actions are those of
   docker_act(). */
static void act(const char *action, unsigned char state) {
    struct container *item = item_at(selected);
    unsigned char old_state = item->state;

    if (state > PAUSED && !confirm(action)) return;
    show_message(COLOR_LIGHTBLUE, "working...", "");
    item->state = state;
    draw_container(selected);

    if (!docker_act(item, action)) {
        item->state = old_state;
        draw_container(selected);
        show_error();
    } else if (state == REMOVING) {
        remove_selected();
    } else if (update(selected)) {
        draw_title(); /* it may have had the new state already */
        show_note();
    } else if (outdated) {
        item->state = old_state; /* the new one is not known */
        draw_container(selected);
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

/* Waits for a key, and keeps the list up to date meanwhile: the states every second, and
   the usage in between. It starts with that after half a second, so that it is not in the
   way of someone who presses one key after another. */
static char wait_key(void) {
    unsigned int start = ticks() - TICKS_PER_SECOND / 2;
    unsigned char measuring = 0;

    while (!kbhit()) {
        if (outdated) continue;
        if (ticks() - start >= TICKS_PER_SECOND) {
            update_states();
            start = ticks();
            if (!is_on_screen(measured)) measured = top; /* all were, or the list has scrolled */
            measuring = 1;
        } else if (measuring && is_on_screen(measured)) {
            update_usage(measured);
            ++measured;
        }
    }
    return read_key();
}

/* Handles the keys that do something with the selected container. */
static void handle_container_key(char key) {
    struct container *item = item_at(selected);
    unsigned char is_up = item->state <= RESTARTING;

    switch (key) {
        case 's':
            if (is_up) {
                act("stop", STOPPING);
            } else {
                act("start", STARTING);
            }
            break;
        case 't':
            act("restart", RESTARTING);
            break;
        case 'p':
            if (item->state == PAUSED) {
                act("unpause", RUNNING);
            } else if (is_up) {
                act("pause", PAUSED);
            }
            break;
        case 'k':
            if (is_up) act("kill", STOPPING);
            break;
        case 'd':
            act("remove", REMOVING);
            break;
        case 'i':
        case 'l':
            view_container(item, key);
            draw_screen();
            show_note();
            break;
    }
}

int main(void) {
    char key;

    VIC.bordercolor = COLOR_BLACK;
    VIC.bgcolor0 = COLOR_BLACK;
    clrscr();

    if (!uci_present()) {
        show_line(0, COLOR_WHITE, "Enable the Ultimate's Command Interface");
        return 0;
    }
    if (load_address()) {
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
            case 'm':
                more_keys = !more_keys;
                show_list_keys();
                break;
            case 'r':
                refresh();
                break;
            case 'a':
                if (!change_address()) {
                    draw_screen();
                    show_note();
                }
                break;
            case 'q':
                clrscr();
                return 0;
            default:
                if (list.count) handle_container_key(key);
        }
    }
}
