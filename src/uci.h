/* Ultimate Command Interface: how a C64 program talks to the Ultimate. */
#ifndef UCI_H
#define UCI_H

#define TICKS_PER_SECOND 60 /* of clock(), on the C64 */

/* The answer to the last uci_run(). A longer reply is cut to fit. */
extern unsigned char uci_reply[255];
extern unsigned char uci_reply_len;
extern char uci_status[40]; /* in PETSCII */

/* Set when the Ultimate stopped answering; cleared by uci_reset(). */
extern unsigned char uci_timed_out;

/* cc65 stores strings as PETSCII, but the network speaks ASCII. */
unsigned char to_petscii(unsigned char ascii);
unsigned char to_ascii(unsigned char petscii);

/* Is there a command interface at all? Not in VICE, or when it is disabled. */
unsigned char uci_present(void);

/* The functions below return 0 if the Ultimate does not answer. */

unsigned char uci_reset(void);

/* To send a command: uci_begin(), its arguments, then uci_run(). */
void uci_begin(unsigned char target, unsigned char command);
void uci_byte(unsigned char value);
void uci_text(const char *text); /* sent as ASCII */
unsigned char uci_run(void);

#endif
