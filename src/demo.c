#include <string.h>

#include "docker.h"
#include "text.h"

/* One for each of ten of the most downloaded official images on Docker Hub. */
static const struct {
    const char *name;
    unsigned char state;
    const char *status;
    const char *usage;
    const char *image;
} demo_containers[] = {
    {"node-frontend", RUNNING, "Up 4 minutes (healthy)", "12.4% 186M", "node:24"},
    {"python-api", UNHEALTHY, "Up 4 minutes (unhealthy)", "97.1% 412M", "python:3.14"},
    {"alpine-backup", EXITED, "Exited (0) 6 hours ago", " 3.2% 8.2M", "alpine"},
    {"nginx-proxy", RUNNING, "Up 3 days (healthy)", " 0.6%  14M", "nginx"},
    {"redis-cache", RUNNING, "Up 3 days", " 1.8%  38M", "redis"},
    {"memcached-sessions", RUNNING, "Up 3 days", " 0.2%  67M", "memcached"},
    {"busybox-cron", RESTARTING, "Restarting (1) 8 seconds ago", " 0.1% 1.1M", "busybox"},
    {"postgres-main", RUNNING, "Up 12 days (healthy)", " 8.3% 1.4G", "postgres:18"},
    {"mysql-wordpress", RUNNING, "Up 12 days", " 4.1% 523M", "mysql:9"},
    {"ubuntu-dev", PAUSED, "Up 2 weeks (Paused)", " 0.0%  92M", "ubuntu:26.04"},
};

void demo_load(struct container_list *list) {
    struct container *item = list->items;
    unsigned char i;

    for (i = 0; i != sizeof(demo_containers) / sizeof(demo_containers[0]); ++i) {
        strcpy(item->name, demo_containers[i].name);
        item->state = demo_containers[i].state;
        strcpy(item->status, demo_containers[i].status);
        strcpy(item->usage, demo_containers[i].usage);
        ++item;
    }
    list->count = i;
}

void demo_act(struct container *item, const char *action) {
    if (strcmp(action, "stop") == 0) {
        item->state = EXITED;
        strcpy(item->status, "Exited (0) 1 second ago");
    } else if (strcmp(action, "kill") == 0) {
        item->state = EXITED;
        strcpy(item->status, "Exited (137) 1 second ago");
    } else if (strcmp(action, "pause") == 0) {
        item->state = PAUSED;
        strcpy(item->status, "Up 5 minutes (Paused)");
        memcpy(item->usage, " 0.0%", 5);
    } else {
        item->state = RUNNING;
        strcpy(item->status, "Up 1 second");
    }
}

void demo_info(const struct container *item) {
    unsigned char i = 0;

    while (strcmp(demo_containers[i].name, item->name) != 0) ++i;
    text_add("Image\n ");
    text_add(demo_containers[i].image);
    text_add("\nCommand\n /entrypoint.sh\nStatus\n ");
    text_add(item->status);
    text_add("\nCreated\n 2026-12-24\nNetwork\n web 172.18.0.5\nPorts\n 8080 -> 80/tcp\n"
             "Mounts\n /srv/web/config -> /config\n web-data -> /data\n");
}

void demo_logs(void) {
    static char line[] = "12:00:00 GET /page/00 200 OK\n";
    unsigned char i;

    text_add("11:58:03 starting\n11:58:04 [warning] no config file found, using the defaults\n"
             "11:58:04 ready, listening on port 80\n");
    for (i = 0; i < 40; ++i) {
        line[3] = line[19] = '0' + i / 10;
        line[4] = line[20] = '0' + i % 10;
        text_add(line);
    }
}
