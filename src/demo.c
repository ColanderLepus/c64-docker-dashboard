#include <string.h>

#include "docker.h"

/* Enough to need scrolling, with every state that Docker knows. */
static struct container demo_containers[] = {
    {"dashboard", "running", "Up 4 minutes"},
    {"web-frontend", "running", "Up 3 hours (healthy)"},
    {"web-backend", "running", "Up 3 hours (unhealthy)"},
    {"database", "running", "Up 12 days (healthy)"},
    {"database-backup", "exited", "Exited (0) 6 hours ago"},
    {"cache", "running", "Up 12 days"},
    {"queue", "paused", "Up 2 days (Paused)"},
    {"worker-1", "running", "Up 2 days"},
    {"worker-2", "restarting", "Restarting (1) 8 seconds ago"},
    {"worker-3", "exited", "Exited (137) 2 days ago"},
    {"mail_server", "running", "Up 5 weeks"},
    {"a-name-of-26-characters-ok", "running", "Up 5 weeks"},
    {"media-player", "running", "Up 9 days (healthy)"},
    {"photo-library", "running", "Up 9 days"},
    {"home-automation", "running", "Up 9 days"},
    {"game-server", "created", "Created"},
    {"wiki", "running", "Up 7 weeks"},
    {"git", "running", "Up 7 weeks (healthy)"},
    {"build-runner", "dead", "Dead"},
    {"old-website", "removing", "Removal In Progress"},
    {"monitoring", "running", "Up 7 weeks"},
    {"reverse-proxy", "running", "Up 7 weeks (healthy)"},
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
