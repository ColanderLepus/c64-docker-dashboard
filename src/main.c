/*
 * dockman64: a Docker manager for the Commodore 64 Ultimate.
 *
 * The "Command Interface" option must be enabled in the Ultimate's menu.
 * Without it, and in VICE, it shows made-up containers.
 */
#include <c64.h>
#include <conio.h>
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "config.h"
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
#define KEYS_ROW 23    /* and the one below */

/* The screen to change the address */
#define PROMPT_ROW 3
#define INPUT_ROW 5
#define HELP_ROW 7

/* How often to look again at containers that are starting */
#define UPDATE_SECONDS 5

#define KEY_STOP 3
#define KEY_RETURN 13
#define KEY_DOWN 17
#define KEY_DELETE 20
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

static void draw_keys(const char *first, const char *second) {
    revers(1);
    show_line(KEYS_ROW, COLOR_LIGHTBLUE, first);
    show_line(KEYS_ROW + 1, COLOR_LIGHTBLUE, second);
    revers(0);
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
    gotoxy(0, TITLE_ROW);
    cprintf(" Docker %.22s", demo ? "demo data" : docker_address); /* what fits */
    sprintf(count, "%u/%u up", running, shown->count);
    put_right(COLOR_LIGHTBLUE, outdated ? "outdated" : count);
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

/* Draws everything around the list. */
static void draw_screen(void) {
    clrscr();
    draw_title();
    textcolor(COLOR_LIGHTBLUE);
    chlinexy(0, LINE_ROW, SCREEN_WIDTH);
    draw_keys(" S start/stop   T restart   R refresh", " A address      Q quit");
}

/* Lets the user type the address. Returns 0 if they cancelled. */
static unsigned char edit_address(void) {
    static char text[ADDRESS_SIZE];
    unsigned char length;
    char key;

    strcpy(text, docker_address);
    length = strlen(text);

    clrscr();
    revers(1);
    show_line(TITLE_ROW, COLOR_LIGHTBLUE, " dockman64");
    revers(0);
    show_line(PROMPT_ROW, COLOR_WHITE, " Address of the Docker server:");
    show_line(HELP_ROW, COLOR_LIGHTBLUE, " For example 10.0.0.10:2375");
    show_line(HELP_ROW + 1, COLOR_LIGHTBLUE, " Without a port, 2375 is used.");
    draw_keys(" RETURN save", " RUN/STOP cancel");

    for (;;) {
        textcolor(COLOR_LIGHTGREEN);
        cputsxy(1, INPUT_ROW, text);
        clear_to(SCREEN_WIDTH);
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
        } else if (length < ADDRESS_SIZE - 1 && (isalnum(key) || strchr(".:-", key))) {
            text[length++] = key;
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

    shown->count = 0; /* these are on the old server */
    selected = 0;
    top = 0;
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
    bordercolor(COLOR_BLACK);
    bgcolor(COLOR_BLACK);
    clrscr();

    demo = !uci_present();
    if (demo || load_address()) {
        draw_screen();
        refresh();
    } else if (!change_address()) {
        clrscr();
        return 0;
    }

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
            case 'a':
                if (!demo && !change_address()) {
                    draw_screen();
                    draw_list();
                }
                break;
            case 'q':
                clrscr();
                return 0;
        }
    }
}
