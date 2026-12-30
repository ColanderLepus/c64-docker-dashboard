/* Ultimate Command Interface: how a C64 program talks to the Ultimate. */
#ifndef UCI_H
#define UCI_H

#include <time.h>

/* The time, to wait for something: use only the difference between two of these. */
#define TICKS_PER_SECOND 60
#define ticks() ((unsigned int)clock())

/* The reply to the last uci_run(), with a 0 after it. What does not fit is left out: the
   length is at most 255. */
extern unsigned char uci_reply[256];
extern unsigned char uci_reply_len;

/* How it went, e.g. "000 OK". */
extern char uci_status[40];

/* Set when the Ultimate stopped answering. Do not send anything until uci_reset() has
   cleared it. */
extern unsigned char uci_timed_out;

/* Is there a command interface at all? Not in VICE, or when it is disabled. */
unsigned char uci_present(void);

/* The functions below return 0 if the Ultimate does not answer. */

/* Call this first in everything that takes one or more commands. It also keeps the clock
   of the C64 from jumping back to 0 after a day, without a change of ticks(). */
unsigned char uci_reset(void);

/* To send a command: uci_begin(), its arguments, then uci_run(). */
#define uci_byte(value) (*(volatile unsigned char *)0xDF1D = (value))
#define uci_begin(target, command) (uci_byte(target), uci_byte(command))
void uci_text(const char *text);
unsigned char uci_run(void);

/* Returns the first place in uci_reply[], from the given one on, that has this character. If
   there is none, returns the length. This replaces the 0 after the reply. */
unsigned char uci_find(unsigned char from, unsigned char c);

#endif
