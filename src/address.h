/* The address of the Docker server, which the user can change. */
#ifndef ADDRESS_H
#define ADDRESS_H

/* Takes the address from the disk. Returns 0 if there is none. */
unsigned char load_address(void);

/* Lets the user type the address. Returns 0 if they cancelled. */
unsigned char edit_address(void);

#endif
