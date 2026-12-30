#include "uci.h"

#include <string.h>
#include <time.h>

/* The firmware itself gives up on a silent server after 30 seconds. */
#define TIMEOUT_SECONDS 40

#define UCI_CONTROL (*(volatile unsigned char *)0xDF1C) /* write */
#define UCI_STATE (*(volatile unsigned char *)0xDF1C)   /* read */
#define UCI_COMMAND (*(volatile unsigned char *)0xDF1D) /* write */
#define UCI_ID (*(volatile unsigned char *)0xDF1D)      /* read */
#define UCI_REPLY_DATA (*(volatile unsigned char *)0xDF1E)
#define UCI_STATUS_DATA (*(volatile unsigned char *)0xDF1F)

#define ID_VALUE 0xC9
#define ID_IRQ_BIT 0x80 /* low while an interrupt is pending */

#define CTRL_PUSH_CMD 0x01
#define CTRL_DATA_ACC 0x02
#define CTRL_ABORT 0x04
#define CTRL_CLR_ERR 0x08

#define STATE_DATA_ACC 0x02
#define STATE_MASK 0x30
#define STATE_IDLE 0x00
#define STATE_MORE_DATA 0x30
#define STATE_REPLY_READY 0x20 /* set in both "data" states */
#define STATE_STATUS_AV 0x40
#define STATE_REPLY_AV 0x80

unsigned char uci_reply[255];
unsigned char uci_reply_len;
char uci_status[40];
unsigned char uci_timed_out;

unsigned char to_ascii(unsigned char c) {
    if (c >= 0x41 && c <= 0x5A) return c + 0x20; /* a-z */
    if (c >= 0xC1 && c <= 0xDA) return c - 0x80; /* A-Z */
    if (c == '_') return 0x5F;
    return c;
}

unsigned char to_petscii(unsigned char c) {
    if (c >= 0x61 && c <= 0x7A) return c - 0x20;
    if (c >= 0x41 && c <= 0x5A) return c + 0x80;
    if (c == 0x5F) return '_';
    if (c < 0x20 || c > 0x5D) return '?';
    return c;
}

/* Waits until (state & mask) == value. */
static unsigned char wait_for(unsigned char mask, unsigned char value) {
    clock_t start = clock();

    while ((UCI_STATE & mask) != value) {
        if (clock() - start > (clock_t)TIMEOUT_SECONDS * TICKS_PER_SECOND) {
            UCI_CONTROL = CTRL_ABORT;
            strcpy(uci_status, "no answer from the ultimate");
            uci_timed_out = 1;
            return 0;
        }
    }
    return 1;
}

unsigned char uci_present(void) {
    return (UCI_ID | ID_IRQ_BIT) == ID_VALUE;
}

unsigned char uci_reset(void) {
    uci_timed_out = 0;
    UCI_CONTROL = CTRL_CLR_ERR;
    if (UCI_STATE & STATE_MASK) UCI_CONTROL = CTRL_ABORT;
    return wait_for(STATE_MASK, STATE_IDLE);
}

void uci_begin(unsigned char target, unsigned char command) {
    UCI_COMMAND = target;
    UCI_COMMAND = command;
}

void uci_byte(unsigned char value) {
    UCI_COMMAND = value;
}

void uci_text(const char *text) {
    while (*text) {
        UCI_COMMAND = to_ascii(*text);
        ++text;
    }
}

unsigned char uci_run(void) {
    unsigned char c, state;
    unsigned char status_len = 0;

    uci_reply_len = 0;
    uci_status[0] = 0;
    UCI_CONTROL = CTRL_PUSH_CMD;

    do {
        if (!wait_for(STATE_REPLY_READY, STATE_REPLY_READY)) return 0;
        state = UCI_STATE & STATE_MASK;

        while (UCI_STATE & STATE_REPLY_AV) {
            c = UCI_REPLY_DATA;
            if (uci_reply_len < sizeof(uci_reply)) uci_reply[uci_reply_len++] = c;
        }
        while (UCI_STATE & STATE_STATUS_AV) {
            c = UCI_STATUS_DATA;
            if (status_len < sizeof(uci_status) - 1) uci_status[status_len++] = to_petscii(c);
        }
        uci_status[status_len] = 0;

        UCI_CONTROL = CTRL_DATA_ACC;
        if (!wait_for(STATE_DATA_ACC, 0)) return 0;
    } while (state == STATE_MORE_DATA);

    return wait_for(STATE_MASK, STATE_IDLE);
}
