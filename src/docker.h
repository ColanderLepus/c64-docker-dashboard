/* The containers on a Docker host. */
#ifndef DOCKER_H
#define DOCKER_H

#define DEFAULT_PORT 2375
#define HOST_LENGTH 32
#define ADDRESS_SIZE (HOST_LENGTH + 7) /* with ":65535" */

#define MAX_CONTAINERS 64

/* Texts are cut to fit. */
struct container {
    char name[28];   /* 26 characters, and room for the "/" that Docker puts first */
    char state[11];  /* "running", "exited", "restarting", ... */
    char status[41]; /* the longest: "Up Less than a second (health: starting)" */
    char id[13];     /* the short form, as "docker ps" shows */
};

struct container_list {
    unsigned char count;
    unsigned char more; /* there are more than MAX_CONTAINERS */
    struct container items[MAX_CONTAINERS];
};

/* Why the last call failed, and what to do about it. */
extern char docker_error[40];
extern const char *docker_hint;

/* The server, as "10.0.0.10:2375". */
extern char docker_address[ADDRESS_SIZE];

/* Sets the server. The port may be left out. Returns 0 if this can't be an address. */
unsigned char docker_set_address(const char *address);

/* Fetches all containers, newest first. Returns 0 if that failed; the list is
   not complete then. */
unsigned char docker_load(struct container_list *list);

/* Fetches one container again. Returns 0, and leaves it as it was, if that failed
   or if the container is gone. */
unsigned char docker_update(struct container *item);

/* Does "start", "stop" or "restart", and waits until it is done. Returns 0 if
   that failed. */
unsigned char docker_act(const struct container *item, const char *action);

/* These add the details of a container, or the end of its logs, to the text in
   text.h. They return 0 if that failed. */
unsigned char docker_info(const struct container *item);
unsigned char docker_logs(const struct container *item);

/* The same with made-up containers, to work on the screen in VICE. */
void demo_load(struct container_list *list);
void demo_act(unsigned char index, const char *action);
unsigned char demo_info(const struct container *item);
unsigned char demo_logs(void);

#endif
