#include "address.h"

#include <c64.h>
#include <conio.h>
#include <string.h>

#include "config.h"
#include "docker.h"
#include "line.h"
#include "screen.h"

#include <ascii_charmap.h>

#define PROMPT_ROW 3
#define INPUT_ROW 5
#define HELP_ROW 7

unsigned char load_address(void) {
    return config_load(docker_address, ADDRESS_SIZE) && docker_use_address();
}

unsigned char edit_address(void) {
    static char old_address[ADDRESS_SIZE];
    unsigned char length = strlen(docker_address);
    char key;

    strcpy(old_address, docker_address);

    clrscr();
    show_title(" dockman64", "", "");
    show_line(PROMPT_ROW, COLOR_WHITE, " Address of the Docker server:");
    show_line(HELP_ROW, COLOR_LIGHTBLUE, " For example 10.0.0.10:2375");
    show_line(HELP_ROW + 1, COLOR_LIGHTBLUE, " Without a port, 2375 is used.");
    show_keys(" RETURN save", " RUN/STOP cancel");

    for (;;) {
        line_start(INPUT_ROW, 0);
        line_add(" ");
        line_add(docker_address);
        line_add("_"); /* the cursor */
        line_end(COLOR_LIGHTGREEN);

        key = read_key();
        if (key == KEY_STOP) {
            strcpy(docker_address, old_address);
            return 0;
        }
        if (key == KEY_RETURN) {
            if (docker_use_address()) return 1;
            show_message(COLOR_LIGHTRED, "this is not a valid address", "");
        } else if (key == KEY_DELETE) {
            if (length) --length;
        } else if (length != ADDRESS_SIZE - 1 &&
                   ((key >= 'a' && key <= 'z') || (key >= '-' && key <= ':' && key != '/'))) {
            docker_address[length] = key; /* a letter, a digit, or one of - . : */
            ++length;
        }
        docker_address[length] = 0;
    }
}
