/* Ultimate Command Interface: how a C64 program talks to the Ultimate. */
#ifndef UCI_H
#define UCI_H

#define TICKS_PER_SECOND 60 /* of clock(), on the C64 */

/* The reply to the last uci_run(), in ASCII. What does not fit is left out: the
   length is at most 255. */
extern unsigned char uci_reply[256];
extern unsigned char uci_reply_len;

/* How it went, e.g. "000 OK". ASCII capitals have the codes of PETSCII's lower
   case letters, so this can be shown as it is. */
extern char uci_status[40];

/* Set when the Ultimate stopped answering. Do not send anything until uci_reset()
   has cleared it. */
extern unsigned char uci_timed_out;

/* cc65 stores strings as PETSCII, but the network speaks ASCII. This changes the
   character in a variable. It is not a function, because calling one would take several
   times longer than the work itself. */
#define TO_ASCII(c)                      \
    if (c >= 0x41 && c <= 0x5A) {        \
        c += 0x20; /* a-z */             \
    } else if (c >= 0xC1 && c <= 0xDA) { \
        c -= 0x80; /* A-Z */             \
    } else if (c == '_') {               \
        c = 0x5F;                        \
    }

/* Is there a command interface at all? Not in VICE, or when it is disabled. */
unsigned char uci_present(void);

/* The functions below return 0 if the Ultimate does not answer. */

/* Call this first in everything that takes one or more commands. It also keeps the clock
   of the C64 from jumping back to 0 after a day, without changing the lowest 16 bits of
   clock(): use only those to wait for something. */
unsigned char uci_reset(void);

/* To send a command: uci_begin(), its arguments, then uci_run(). */
#define uci_byte(value) (*(volatile unsigned char *)0xDF1D = (value))
void uci_begin(unsigned char target, unsigned char command);
void uci_text(const char *text); /* sent as ASCII */
unsigned char uci_run(void);

#endif
