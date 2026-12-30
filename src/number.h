/* Numbers as text, and the other way around. */
#ifndef NUMBER_H
#define NUMBER_H

/* Returns the text of a number, which is there until the next call. */
const char *number_text(unsigned int number);

/* The same text, at the right of 5 places. It has spaces before it, and a 0 after it. */
extern char number_places[6];

/* Returns the value of the first digits here, which are from 0 to 9. If it is too big for a
   long, it loses its highest bits. */
extern unsigned char digits[20];
unsigned long digits_value(unsigned char count);

#endif
