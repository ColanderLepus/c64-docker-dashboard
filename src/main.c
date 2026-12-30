/*
 * dockman64: a Docker manager for the Commodore 64 Ultimate.
 *
 * The "Command Interface" option must be enabled in the Ultimate's menu.
 * Without it, and in VICE, it shows made-up containers.
 */
#include <c64.h>
#include <conio.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "docker.h"
#include "uci.h"

/* Screen layout */
#define SCREEN_WIDTH 40
#define TITLE_ROW 0
#define LIST_ROW 2
#define LIST_HEIGHT 17
#define LINE_ROW 19
#define STATUS_ROW 20
#define MESSAGE_ROW 21 /* and the one below */
#define KEYS_ROW 24

/* How often to look again at containers that are starting */
#define UPDATE_SECONDS 5

#define KEY_DOWN 17
#define KEY_UP 145

/* A refresh fills the list that is not shown, so that a failed one leaves the
   screen as it was. */
static struct container_list lists[2];
static struct container_list *shown = &lists[0];
static unsigned char outdated; /* the last refresh failed */

static unsigned char selected; /* index in the list */
static unsigned char top;      /* index of the container on the first row */
static unsigned char demo;

static void clear_to(unsigned char column) {
    cclear(column - wherex());
}

/* Puts the text at the right edge, with one space after it, and clears the gap
   before it. */
static void put_right(unsigned char color, const char *text) {
    clear_to(SCREEN_WIDTH - 1 - strlen(text));
    textcolor(color);
    cputs(text);
    cputc(' ');
}

static void show_line(unsigned char row, unsigned char color, const char *text) {
    textcolor(color);
    cputsxy(0, row, text);
    if (strlen(text) < SCREEN_WIDTH) clear_to(SCREEN_WIDTH); /* else already on the next row */
}

static void show_message(unsigned char color, const char *text, const char *hint) {
    show_line(MESSAGE_ROW, color, text);
    show_line(MESSAGE_ROW + 1, COLOR_YELLOW, hint);
}

/* What the list says about a container. Docker calls it "running" even while its
   health check has not passed yet, or fails. */
static const char *state_text(const struct container *item) {
    if (strstr(item->status, "(health: starting)")) return "starting";
    if (strstr(item->status, "(unhealthy)")) return "unhealthy";
    return item->state;
}

static unsigned char state_color(const char *state) {
    if (strcmp(state, "running") == 0) return COLOR_LIGHTGREEN;
    if (strcmp(state, "exited") == 0 || strcmp(state, "dead") == 0 ||
        strcmp(state, "unhealthy") == 0) {
        return COLOR_LIGHTRED;
    }
    return COLOR_YELLOW;
}

static void draw_title(void) {
    static char count[12];
    unsigned char i;
    unsigned char running = 0;

    for (i = 0; i < shown->count; ++i) {
        if (strcmp(shown->items[i].state, "running") == 0) ++running;
    }

    revers(1);
    textcolor(COLOR_LIGHTBLUE);
    cputsxy(0, TITLE_ROW, demo ? " Docker demo data" : " Docker " DOCKER_HOST);
    sprintf(count, "%u/%u up", running, shown->count);
    put_right(COLOR_LIGHTBLUE, outdated ? "not updated" : count);
    revers(0);
}

static void draw_row(unsigned char index, const char *state) {
    gotoxy(0, LIST_ROW + index - top);
    if (index >= shown->count) {
        cclear(SCREEN_WIDTH);
        return;
    }
    revers(index == selected);
    textcolor(COLOR_WHITE);
    cputc(' ');
    cputs(shown->items[index].name);
    put_right(state_color(state), state);
    revers(0);
}

static void draw_container(unsigned char index) {
    draw_row(index, state_text(&shown->items[index]));
}

static void draw_status(void) {
    show_line(STATUS_ROW, COLOR_WHITE,
              shown->count ? shown->items[selected].status : "no containers");
}

static void draw_list(void) {
    unsigned char row;

    for (row = 0; row < LIST_HEIGHT; ++row) draw_container(top + row);
    draw_status();
}

static void scroll_to_selected(void) {
    if (selected < top) top = selected;
    if (selected >= top + LIST_HEIGHT) top = selected - LIST_HEIGHT + 1;
}

static void select_container(unsigned char index) {
    unsigned char old_selected = selected;
    unsigned char old_top = top;

    selected = index;
    scroll_to_selected();
    if (top != old_top) {
        draw_list();
        return;
    }
    draw_container(old_selected);
    draw_container(selected);
    draw_status();
}

/* Finds the selected container in a new list, where it may have moved. If it is
   gone, the selection stays in the same place. */
static unsigned char find_selected(const struct container_list *list) {
    const char *name = shown->items[selected].name;
    unsigned char i;

    for (i = 0; i < list->count; ++i) {
        if (strcmp(list->items[i].name, name) == 0) return i;
    }
    if (selected < list->count) return selected;
    return list->count ? list->count - 1 : 0;
}

static void refresh(void) {
    struct container_list *next = (shown == &lists[0]) ? &lists[1] : &lists[0];

    show_message(COLOR_LIGHTBLUE, "loading...", "");
    if (demo) {
        demo_load(next);
    } else if (!docker_load(next)) {
        outdated = 1;
        draw_title();
        show_message(COLOR_LIGHTRED, docker_error, docker_hint);
        return;
    }

    outdated = 0;
    selected = find_selected(next);
    shown = next;
    if (top + LIST_HEIGHT > shown->count) {
        top = (shown->count > LIST_HEIGHT) ? shown->count - LIST_HEIGHT : 0;
    }
    scroll_to_selected();
    draw_title();
    draw_list();

    if (demo) {
        show_message(COLOR_YELLOW, "no command interface: this is demo data", "");
    } else {
        show_message(COLOR_YELLOW, shown->more ? "there are more than fit in this list" : "", "");
    }
}

/* Fetches the containers that are starting again, until a key is pressed. */
static void update_starting(void) {
    unsigned char i;

    for (i = 0; i < shown->count && !kbhit(); ++i) {
        if (strcmp(state_text(&shown->items[i]), "starting") != 0) continue;
        if (!docker_update(&shown->items[i])) {
            refresh(); /* the container is gone, or this shows what is wrong */
            return;
        }
        if (i >= top && i < top + LIST_HEIGHT) draw_container(i);
        if (i == selected) draw_status();
        draw_title();
    }
}

static unsigned char is_up(const char *state) {
    return strcmp(state, "running") == 0 || strcmp(state, "paused") == 0 ||
           strcmp(state, "restarting") == 0;
}

/* Does "start", "stop" or "restart" with the selected container, which has the
   given state on the screen meanwhile. */
static void act(const char *action, const char *state) {
    static char question[SCREEN_WIDTH];
    const struct container *item = &shown->items[selected];

    if (strcmp(action, "start") != 0) {
        strcpy(question, action);
        strcat(question, " ");
        strcat(question, item->name);
        strcat(question, "? y/n");
        show_message(COLOR_YELLOW, question, "");
        if (cgetc() != 'y') {
            show_message(COLOR_YELLOW, "", "");
            return;
        }
    }

    show_message(COLOR_LIGHTBLUE, "working...", "");
    draw_row(selected, state);
    if (demo) {
        demo_act(selected, action);
    } else if (!docker_act(item, action)) {
        draw_container(selected);
        show_message(COLOR_LIGHTRED, docker_error, docker_hint);
        return;
    }
    refresh();
}

static void draw_screen(void) {
    bordercolor(COLOR_BLACK);
    bgcolor(COLOR_BLACK);
    clrscr();
    textcolor(COLOR_LIGHTBLUE);
    chlinexy(0, LINE_ROW, SCREEN_WIDTH);
    revers(1);
    show_line(KEYS_ROW, COLOR_LIGHTBLUE, "S start/stop T restart R refresh Q quit");
    revers(0);
}

/* Waits for a key, and keeps an eye on starting containers meanwhile. */
static char wait_key(void) {
    clock_t start = clock();

    while (!kbhit()) {
        if (!outdated && clock() - start >= UPDATE_SECONDS * TICKS_PER_SECOND) {
            update_starting();
            start = clock();
        }
    }
    return cgetc();
}

int main(void) {
    demo = !uci_present();
    draw_screen();
    draw_title();
    refresh();

    for (;;) {
        switch (wait_key()) {
            case KEY_DOWN:
                if (selected + 1 < shown->count) select_container(selected + 1);
                break;
            case KEY_UP:
                if (selected > 0) select_container(selected - 1);
                break;
            case 's':
                if (!shown->count) break;
                if (is_up(shown->items[selected].state)) {
                    act("stop", "stopping");
                } else {
                    act("start", "starting");
                }
                break;
            case 't':
                if (shown->count) act("restart", "restarting");
                break;
            case 'r':
                refresh();
                break;
            case 'q':
                clrscr();
                return 0;
        }
    }
}
