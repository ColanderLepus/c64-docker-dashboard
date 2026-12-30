#include "config.h"

#include <cbm.h>
#include <device.h>
#include <string.h>

/* What the drive gets is in PETSCII. */
#include <cbm_petscii_charmap.h>
#define FILE_NAME "dockman64.cfg"
static const char to_read[] = FILE_NAME ",s,r";
static const char to_write[] = FILE_NAME ",s,w";
static const char to_delete[] = "s0:" FILE_NAME;
#include <ascii_charmap.h>

#define FIRST_DRIVE 8

/* Logical file numbers, also used as the channels of the drive */
#define DATA_FILE 2
#define COMMAND_FILE 15

char config_error[40];

/* Opens a file on the drive that the program was started from. */
static unsigned char open_file(unsigned char file, const char *name) {
    unsigned char drive = getcurrentdevice();

    if (drive < FIRST_DRIVE) drive = FIRST_DRIVE; /* started without a drive */
    if (cbm_open(file, drive, file, name) == 0) return 1;
    strcpy(config_error, "no disk drive");
    return 0;
}

/* Cuts the text at the end of its first line. */
static void cut_line(char *text) {
    text = strchr(text, '\r');
    if (text) *text = 0;
}

/* Asks the drive how the last command went: "00, ok,00,00" if it went well. */
static unsigned char drive_ok(void) {
    int length = cbm_read(COMMAND_FILE, config_error, sizeof(config_error) - 1);

    if (length <= 0) {
        strcpy(config_error, "no answer from the disk drive");
        return 0;
    }
    config_error[length] = 0;
    cut_line(config_error);
    if (config_error[0] == '7' && config_error[1] == '4') {
        strcpy(config_error, "there is no disk in the drive");
    }
    return config_error[0] == '0';
}

unsigned char config_load(char *text, unsigned char size) {
    int length = 0;

    if (open_file(COMMAND_FILE, "") && open_file(DATA_FILE, to_read) && drive_ok()) {
        length = cbm_read(DATA_FILE, text, size - 1);
    }
    cbm_close(DATA_FILE);
    cbm_close(COMMAND_FILE);

    if (length <= 0) return 0;
    text[length] = 0;
    cut_line(text);
    return 1;
}

unsigned char config_save(const char *text) {
    unsigned char saved = 0;

    /* Drives do not overwrite a file, so delete the old one first. */
    if (open_file(COMMAND_FILE, to_delete) && drive_ok() && open_file(DATA_FILE, to_write) &&
        drive_ok()) {
        cbm_write(DATA_FILE, text, strlen(text));
        cbm_write(DATA_FILE, "\r", 1);
        cbm_close(DATA_FILE);
        saved = drive_ok();
    }
    cbm_close(DATA_FILE);
    cbm_close(COMMAND_FILE);
    return saved;
}
