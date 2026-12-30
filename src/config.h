/* The address of the Docker server, kept in a file on the disk that the program
   was started from. Each disk can have its own. */
#ifndef CONFIG_H
#define CONFIG_H

/* Why the last call failed, mostly in the words of the disk drive. */
extern char config_error[40];

/* These return 0 if that failed. */
unsigned char config_load(char *text, unsigned char size);
unsigned char config_save(const char *text);

#endif
