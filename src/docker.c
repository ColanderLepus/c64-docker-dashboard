/*
 * Talks straight to the Docker Engine API through the Ultimate's HTTP target
 * (Commodore firmware 1.2 or later). The firmware does the networking and
 * parses the JSON; this code only asks for the fields it wants.
 */
#include "docker.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "uci.h"

/* The firmware accepts at most 16 KB and 1000 JSON values per response, which
   is not enough for a dozen containers, so the list is fetched in pages. */
#define PAGE_SIZE 4
#define PAGE_SIZE_TEXT "4"

#define TARGET_HTTP 0x06
#define HTTP_IDENTIFY 0x01
#define HTTP_FREE_ALL 0x10
#define HTTP_HEADER_CREATE 0x11
#define HTTP_BODY_QUERY 0x2A
#define HTTP_EXCHANGE_OBJ 0x31

#define TARGET_NETWORK 0x03
#define NET_OPEN_TCP 0x07
#define NET_CLOSE 0x09
#define NET_READ 0x10
#define NET_WRITE 0x11

/* Docker gives a container 10 seconds to stop, unless it is set up otherwise. */
#define ACTION_TIMEOUT_SECONDS 60

#define VERB_GET 0x01
#define NO_BODY 0xFF
#define TYPE_STRING 0x03

#define ID_LENGTH 64 /* of a full container ID; Docker does not page by short IDs */

char docker_address[ADDRESS_SIZE];
char docker_error[40];
const char *docker_hint;

static char host[HOST_LENGTH + 1];
static unsigned int port;

static unsigned char body;   /* handle of the last JSON response */
static unsigned char socket; /* handle of the connection for an action */
static char url[176];
static char path[24];
static char last_id[ID_LENGTH + 1];

static unsigned char fail(const char *reason, const char *hint) {
    strcpy(docker_error, reason);
    docker_hint = hint;
    return 0;
}

unsigned char docker_set_address(const char *address) {
    const char *colon = strchr(address, ':');
    unsigned char length = colon ? colon - address : strlen(address);
    unsigned long number = DEFAULT_PORT;
    char *end;

    if (length == 0 || length > HOST_LENGTH) return 0;
    if (colon) {
        number = strtoul(colon + 1, &end, 10);
        if (*end || number == 0 || number > 65535UL) return 0;
    }
    memcpy(host, address, length);
    host[length] = 0;
    port = (unsigned int)number;
    sprintf(docker_address, "%s:%u", host, port);
    return 1;
}

/* GETs url[] and leaves the parsed response in "body", replacing the previous
   one. On failure returns 0, with the reason in uci_status[]. */
static unsigned char http_get(void) {
    uci_begin(TARGET_HTTP, HTTP_FREE_ALL);
    if (!uci_run()) return 0;

    uci_begin(TARGET_HTTP, HTTP_HEADER_CREATE);
    uci_byte(VERB_GET);
    uci_text(url);
    if (!uci_run() || uci_reply_len != 1) return 0;

    uci_begin(TARGET_HTTP, HTTP_EXCHANGE_OBJ);
    uci_byte(uci_reply[0]); /* the request just created */
    uci_byte(NO_BODY);
    if (!uci_run() || uci_reply_len != 2) return 0;
    body = uci_reply[1];
    return 1;
}

/* Reads the string at a JSON path, cut to fit "size". Returns 0, and an empty
   string, if there is none. */
static unsigned char query_string(const char *json_path, char *target, unsigned char size) {
    unsigned char i, len;

    target[0] = 0;
    if (uci_timed_out) return 0;

    uci_begin(TARGET_HTTP, HTTP_BODY_QUERY);
    uci_byte(body);
    uci_text(json_path);
    if (!uci_run() || uci_reply_len < 2 || uci_reply[0] != TYPE_STRING) return 0;

    len = uci_reply[1];
    if (len > uci_reply_len - 2) len = uci_reply_len - 2;
    if (len > size - 1) len = size - 1;
    for (i = 0; i < len; ++i) target[i] = to_petscii(uci_reply[i + 2]);
    target[len] = 0;
    return 1;
}

/* Reads a field of one container on the current page, e.g. "%2/State". */
static unsigned char query_field(unsigned char index, const char *field, char *target,
                                 unsigned char size) {
    path[0] = '%';
    path[1] = '0' + index;
    path[2] = '/';
    strcpy(path + 3, field);
    return query_string(path, target, size);
}

/* GETs url[], which asks for containers. */
static unsigned char get_containers(void) {
    if (!http_get()) return fail(uci_status, "press a to change the address");

    /* Docker reports errors this way */
    if (query_string("message", docker_error, sizeof(docker_error))) {
        docker_hint = "docker refused the request";
        return 0;
    }
    return 1;
}

/* GETs the page after the container last_id[], or the first page. */
static unsigned char get_page(void) {
    strcpy(url, docker_address);
    strcat(url, "/containers/json?limit=" PAGE_SIZE_TEXT);
    if (last_id[0]) {
        /* filters={"before":["<id>"]} */
        strcat(url, "&filters=%7B%22before%22%3A%5B%22");
        strcat(url, last_id);
        strcat(url, "%22%5D%7D");
    }
    return get_containers();
}

/* Reads a container on the current page, of which last_id[] has the ID. */
static void read_container(unsigned char index, struct container *item) {
    query_field(index, "Names%0", item->name, sizeof(item->name));
    if (item->name[0] == '/') memmove(item->name, item->name + 1, sizeof(item->name) - 1);
    query_field(index, "State", item->state, sizeof(item->state));
    query_field(index, "Status", item->status, sizeof(item->status));
    memcpy(item->id, last_id, sizeof(item->id) - 1);
    item->id[sizeof(item->id) - 1] = 0;
}

unsigned char docker_load(struct container_list *list) {
    unsigned char i;

    list->count = 0;
    list->more = 0;
    last_id[0] = 0;

    if (!uci_reset()) return fail(uci_status, "try a power cycle");
    uci_begin(TARGET_HTTP, HTTP_IDENTIFY);
    if (!uci_run()) return fail(uci_status, "try a power cycle");
    /* The answer for a target that does not exist. It arrives as ASCII capitals,
       which have the same codes as lower case letters in PETSCII. */
    if (memcmp(uci_reply, "no target", 9) == 0) {
        return fail("no web access in this firmware", "update to firmware 1.2 or later");
    }

    do {
        if (!get_page()) return 0;
        for (i = 0; i < PAGE_SIZE && query_field(i, "Id", last_id, sizeof(last_id)); ++i) {
            if (list->count == MAX_CONTAINERS) {
                list->more = 1;
                return 1;
            }
            read_container(i, &list->items[list->count]);
            ++list->count;
        }
        if (uci_timed_out) return fail(uci_status, "press r to try again");
    } while (i == PAGE_SIZE);
    return 1;
}

unsigned char docker_update(struct container *item) {
    static struct container fresh;

    if (!uci_reset()) return fail(uci_status, "try a power cycle");
    /* filters={"id":["<id>"]} */
    strcpy(url, docker_address);
    strcat(url, "/containers/json?all=1&filters=%7B%22id%22%3A%5B%22");
    strcat(url, item->id);
    strcat(url, "%22%5D%7D");
    if (!get_containers()) return 0;

    if (!query_field(0, "Id", last_id, sizeof(last_id))) {
        return fail("no such container", "press r to refresh the list");
    }
    read_container(0, &fresh);
    if (uci_timed_out) return fail(uci_status, "press r to try again");
    *item = fresh;
    return 1;
}

/*
 * Actions use a plain TCP connection. Docker answers them with "204 No Content",
 * and the HTTP target of some firmware versions waits forever for the content.
 */

/* Waits for a block of the answer, which follows its 2-byte length in
   uci_reply[]. Returns the length, or 0 if there is nothing more. */
static unsigned char read_block(void) {
    clock_t start = clock();

    do {
        uci_begin(TARGET_NETWORK, NET_READ);
        uci_byte(socket);
        uci_byte(sizeof(uci_reply) - 2);
        uci_byte(0);
        if (!uci_run()) return 0;
        if (uci_reply_len > 2) return uci_reply_len - 2;
        if (uci_reply[0] == 0) return 0; /* closed by Docker */
        /* the length is -1 if nothing arrived yet */
    } while (clock() - start < (clock_t)ACTION_TIMEOUT_SECONDS * TICKS_PER_SECOND);

    strcpy(uci_status, "docker is still busy");
    return 0;
}

/* Finds {"message":"..."} in the answer, of which the first block was read. */
static void read_error(unsigned char len) {
    static const char marker[] = "\"message\":\"";
    unsigned char matched = 0;
    unsigned char used = 0;
    unsigned char i, c;

    for (; len; len = read_block()) {
        for (i = 0; i < len; ++i) {
            c = to_petscii(uci_reply[i + 2]);
            if (matched < sizeof(marker) - 1) {
                matched = (c == marker[matched]) ? matched + 1 : (c == marker[0]);
            } else if (c == '"' || used == sizeof(docker_error) - 1) {
                docker_error[used] = 0;
                return;
            } else {
                docker_error[used++] = c;
            }
        }
    }
    strcpy(docker_error, "no reason given");
}

unsigned char docker_act(const struct container *item, const char *action) {
    unsigned char len, done;

    if (!uci_reset()) return fail(uci_status, "try a power cycle");

    uci_begin(TARGET_NETWORK, NET_OPEN_TCP);
    uci_byte(port & 0xFF);
    uci_byte(port >> 8);
    uci_text(host);
    uci_byte(0);
    if (!uci_run() || uci_reply_len != 1) {
        return fail(uci_status, "press a to change the address");
    }
    socket = uci_reply[0];

    /* With HTTP/1.0, Docker closes the connection after its answer. */
    uci_begin(TARGET_NETWORK, NET_WRITE);
    uci_byte(socket);
    uci_text("POST /containers/");
    uci_text(item->id);
    uci_text("/");
    uci_text(action);
    uci_text(" HTTP/1.0");
    uci_byte(0x0D); /* not "\r\n", which cc65 turns into PETSCII */
    uci_byte(0x0A);
    uci_byte(0x0D);
    uci_byte(0x0A);
    if (!uci_run()) return fail(uci_status, "press r to see what happened");

    len = (uci_status[0] == '0') ? read_block() : 0; /* "00,OK": it was sent */
    if (len == 0) {
        done = fail(uci_status, "press r to see what happened");
    } else {
        /* "HTTP/1.0 204 No Content", or 304 if there was nothing to do */
        done = uci_reply[2 + 9] == '2' || uci_reply[2 + 9] == '3';
        if (!done) {
            read_error(len);
            docker_hint = "docker refused the request";
        }
    }

    if (!uci_timed_out) {
        uci_begin(TARGET_NETWORK, NET_CLOSE);
        uci_byte(socket);
        uci_run();
    }
    return done;
}
