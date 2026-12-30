/*
 * This runs for every byte that comes and goes, so it is written for the code that
 * cc65 makes of it: a parameter is slow to read, a local variable is not, and only a
 * plain variable as the index makes an array fast.
 */
#include "uci.h"

#include <string.h>
#include <time.h>

/* The firmware itself gives up on a silent server after 30 seconds. */
#define TIMEOUT_SECONDS 40

#define KERNAL_CLOCK ((volatile unsigned char *)0xA0) /* 3 bytes, highest first */

#define UCI_CONTROL (*(volatile unsigned char *)0xDF1C) /* write */
#define UCI_STATE (*(volatile unsigned char *)0xDF1C)   /* read */
#define UCI_ID (*(volatile unsigned char *)0xDF1D)      /* read; uci_byte() writes it */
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

unsigned char uci_reply[256];
unsigned char uci_reply_len;
char uci_status[40];
unsigned char uci_timed_out;

/* Waits until (state & mask) == value. */
static unsigned char wait_for(unsigned char mask, unsigned char value) {
    unsigned int start;

    if ((UCI_STATE & mask) == value) return 1; /* mostly */

    start = (unsigned int)clock();
    while ((UCI_STATE & mask) != value) {
        if ((unsigned int)clock() - start > TIMEOUT_SECONDS * TICKS_PER_SECOND) {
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
    KERNAL_CLOCK[2] = 0;
    KERNAL_CLOCK[1] = 0;
    KERNAL_CLOCK[0] = 0;
    uci_timed_out = 0;
    UCI_CONTROL = CTRL_CLR_ERR;
    if (UCI_STATE & STATE_MASK) UCI_CONTROL = CTRL_ABORT;
    return wait_for(STATE_MASK, STATE_IDLE);
}

void uci_begin(unsigned char target, unsigned char command) {
    uci_byte(target);
    uci_byte(command);
}

void uci_text(const char *text) {
    const char *next = text;
    unsigned char c;

    while ((c = *next) != 0) {
        TO_ASCII(c)
        uci_byte(c);
        ++next;
    }
}

/* The last place in both buffers takes everything that does not fit. */
unsigned char uci_run(void) {
    unsigned char state;
    unsigned char len = 0;
    unsigned char status_len = 0;

    uci_reply_len = 0;
    UCI_CONTROL = CTRL_PUSH_CMD;

    do {
        if (!wait_for(STATE_REPLY_READY, STATE_REPLY_READY)) return 0;
        state = UCI_STATE & STATE_MASK;

        while (UCI_STATE & STATE_REPLY_AV) {
            uci_reply[len] = UCI_REPLY_DATA;
            if (len != sizeof(uci_reply) - 1) ++len;
        }
        while (UCI_STATE & STATE_STATUS_AV) {
            uci_status[status_len] = UCI_STATUS_DATA;
            if (status_len != sizeof(uci_status) - 1) ++status_len;
        }

        UCI_CONTROL = CTRL_DATA_ACC;
        if (!wait_for(STATE_DATA_ACC, 0)) return 0;
    } while (state == STATE_MORE_DATA);

    uci_reply_len = len;
    uci_status[status_len] = 0;
    return wait_for(STATE_MASK, STATE_IDLE);
}
