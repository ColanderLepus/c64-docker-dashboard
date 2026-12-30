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
    PAUSED, /* up to here, a container uses the CPU and memory */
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

    char usage[11];            /* CPU and memory, e.g. "12.3% 310M", or "" if not known */
    unsigned long cpu_time;    /* of the container so far, in 0.1 ms */
    unsigned long system_time; /* of all CPUs, also when they had nothing to do, or 0 */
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

/* Fetches one container again, except for its usage. Returns 0, and leaves it as it was,
   if that failed or if the container is gone. */
unsigned char docker_update(struct container *item);

/* Measures what a container uses. The share of the CPU is that since the last time, so it
   takes two calls. Returns 0 if that failed, or if the container is not up any more. Any
   key stops it: then it returns 1, and nothing has changed. */
unsigned char docker_usage(struct container *item);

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
