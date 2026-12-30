/* The containers on a Docker host. */
#ifndef DOCKER_H
#define DOCKER_H

#define DOCKER_ADDRESS "10.0.0.10"
#define DOCKER_PORT 2375

#define TO_TEXT(value) #value
#define NUMBER_TEXT(macro) TO_TEXT(macro)
#define DOCKER_HOST DOCKER_ADDRESS ":" NUMBER_TEXT(DOCKER_PORT)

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

/* Fetches all containers, newest first. Returns 0 if that failed; the list is
   not complete then. */
unsigned char docker_load(struct container_list *list);

/* Fetches one container again. Returns 0, and leaves it as it was, if that failed
   or if the container is gone. */
unsigned char docker_update(struct container *item);

/* Does "start", "stop" or "restart", and waits until it is done. Returns 0 if
   that failed. */
unsigned char docker_act(const struct container *item, const char *action);

/* The same with made-up containers, to work on the screen in VICE. */
void demo_load(struct container_list *list);
void demo_act(unsigned char index, const char *action);

#endif
