/* The containers on a Docker host. */
#ifndef DOCKER_H
#define DOCKER_H

#define DEFAULT_PORT 2375
#define HOST_LENGTH 32
#define ADDRESS_SIZE (HOST_LENGTH + 7) /* with ":65535" */

#define MAX_CONTAINERS 64

/* The state of a container. Docker has no "starting" and "unhealthy": it calls a
   container "running" even while its health check has not passed yet, or fails. */
enum {
    RUNNING,
    STARTING,
    UNHEALTHY,
    PAUSED,
    RESTARTING, /* up to here, a container can be stopped */
    EXITED,
    CREATED,
    DEAD,
    REMOVING,
    STOPPING,
    UNKNOWN
};
extern const char *const state_names[];

/* Texts are cut to fit. */
struct container {
    char name[27];
    unsigned char state;
    char status[41]; /* the longest: "Up Less than a second (health: starting)" */
    char id[13];     /* the short form, as "docker ps" shows, but in ASCII */
};

struct container_list {
    unsigned char count;
    unsigned char more; /* there are more than MAX_CONTAINERS */
    struct container items[MAX_CONTAINERS];
};

/* Why the last call failed, and what to do about it, or the rest of the reason if
   that is long. */
extern char docker_error[80];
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

/* Does "start", "stop", "restart", "pause", "unpause", "kill" or "remove", and waits
   until it is done. Returns 0 if that failed. */
unsigned char docker_act(const struct container *item, const char *action);

/* These add the details of a container, or the end of its logs, to the text in
   text.h. They return 0 if that failed. */
unsigned char docker_info(const struct container *item);
unsigned char docker_logs(const struct container *item);

/* The same with made-up containers, to work on the screen in VICE. */
void demo_load(struct container_list *list);
void demo_act(struct container *item, const char *action);
void demo_info(const struct container *item);
void demo_logs(void);

#endif
