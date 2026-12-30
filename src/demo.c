#include <string.h>

#include "docker.h"

/* One for each of ten of the most downloaded official images on Docker Hub. */
static struct container demo_containers[] = {
    {"node-frontend", "running", "Up 4 minutes (healthy)"},
    {"python-api", "running", "Up 4 minutes (unhealthy)"},
    {"alpine-backup", "exited", "Exited (0) 6 hours ago"},
    {"nginx-proxy", "running", "Up 3 days (healthy)"},
    {"redis-cache", "running", "Up 3 days"},
    {"memcached-sessions", "running", "Up 3 days"},
    {"busybox-cron", "restarting", "Restarting (1) 8 seconds ago"},
    {"postgres-main", "running", "Up 12 days (healthy)"},
    {"mysql-wordpress", "running", "Up 12 days"},
    {"ubuntu-dev", "paused", "Up 2 weeks (Paused)"},
};

void demo_load(struct container_list *list) {
    list->count = sizeof(demo_containers) / sizeof(demo_containers[0]);
    list->more = 0;
    memcpy(list->items, demo_containers, sizeof(demo_containers));
}

void demo_act(unsigned char index, const char *action) {
    struct container *item = &demo_containers[index];

    if (strcmp(action, "stop") == 0) {
        strcpy(item->state, "exited");
        strcpy(item->status, "Exited (0) 1 second ago");
    } else {
        strcpy(item->state, "running");
        strcpy(item->status, "Up 1 second");
    }
}
