#include <string.h>

#include "docker.h"
#include "text.h"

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

static const char *const demo_images[] = {
    "node:24",   "python:3.14", "alpine",      "nginx",   "redis",
    "memcached", "busybox",     "postgres:18", "mysql:9", "ubuntu:26.04",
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

unsigned char demo_info(const struct container *item) {
    unsigned char i = 0;

    while (strcmp(demo_containers[i].name, item->name) != 0) ++i;
    text_add("Image\n ");
    text_add(demo_images[i]);
    text_add("\nCommand\n /entrypoint.sh\nStatus\n ");
    text_add(item->status);
    text_add("\nCreated\n 2026-12-24\nNetwork\n web 172.18.0.5\nPorts\n 8080 -> 80/tcp\n"
             "Mounts\n /srv/web/config -> /config\n web-data -> /data\n");
    return 1;
}

unsigned char demo_logs(void) {
    static char line[] = "12:00:00 GET /page/00 200 OK\n";
    unsigned char i;

    text_add("11:58:03 starting\n11:58:04 [warning] no config file found, using the defaults\n"
             "11:58:04 ready, listening on port 80\n");
    for (i = 0; i < 40; ++i) {
        line[3] = line[19] = '0' + i / 10;
        line[4] = line[20] = '0' + i % 10;
        text_add(line);
    }
    return 1;
}
