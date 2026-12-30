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

#include "text.h"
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

#define FRAME_HEADER_SIZE 8 /* in logs */

/* How many lines of a log to ask for */
#define LOG_LINES "100"

/* Docker gives a container 10 seconds to stop, unless it is set up otherwise. */
#define ACTION_TIMEOUT_SECONDS 60

#define VERB_GET 0x01
#define NO_BODY 0xFF
#define TYPE_INTEGER 0x01
#define TYPE_STRING 0x03
#define TYPE_OBJECT 0x04

#define ID_LENGTH 64 /* of a full container ID; Docker does not page by short IDs */

char docker_address[ADDRESS_SIZE];
char docker_error[40];
const char *docker_hint;

static char host[HOST_LENGTH + 1];
static unsigned int port;

static unsigned char body;   /* handle of the last JSON response */
static unsigned char socket; /* handle of the connection for an action */
static char url[176];
static char path[112];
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

/* Leaves the value at a JSON path in uci_reply[], after its type, which is also
   returned. Returns 0 if there is none. */
static unsigned char query(const char *json_path) {
    if (uci_timed_out) return 0;

    uci_begin(TARGET_HTTP, HTTP_BODY_QUERY);
    uci_byte(body);
    uci_text(json_path);
    if (!uci_run() || uci_reply_len < 2) return 0;
    return uci_reply[0];
}

/* Reads the string at a JSON path, cut to fit "size". Returns 0, and an empty
   string, if there is none. */
static unsigned char query_string(const char *json_path, char *target, unsigned char size) {
    unsigned char i, len;

    target[0] = 0;
    if (query(json_path) != TYPE_STRING) return 0;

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

/* GETs one container, as the only one on the page, and its ID in last_id[]. */
static unsigned char get_container(const struct container *item) {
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
    return 1;
}

unsigned char docker_update(struct container *item) {
    static struct container fresh;

    if (!get_container(item)) return 0;
    read_container(0, &fresh);
    if (uci_timed_out) return fail(uci_status, "press r to try again");
    *item = fresh;
    return 1;
}

/* Adds the string at a JSON path to the text. Returns 0 if there is none. */
static unsigned char add_string(const char *json_path) {
    unsigned char i, len;

    if (query(json_path) != TYPE_STRING) return 0;
    len = uci_reply[1];
    if (len > uci_reply_len - 2) len = uci_reply_len - 2;
    for (i = 0; i < len; ++i) text_put(uci_reply[i + 2]);
    return len;
}

static unsigned long query_number(const char *json_path) {
    if (query(json_path) != TYPE_INTEGER) return 0;
    return *(unsigned long *)(uci_reply + 1);
}

/* Makes the path to a field of a port or a mount, e.g. "%0/Ports%2/Type". */
static const char *item_path(const char *list, unsigned char index, const char *field) {
    sprintf(path, "%%0/%s%%%u/%s", list, index, field);
    return path;
}

static void add_field(const char *heading, const char *json_path) {
    text_add(heading);
    text_add("\n ");
    add_string(json_path);
    text_add("\n");
}

static void add_created(void) {
    static char date[12];
    time_t created = query_number("%0/Created");
    struct tm *day = gmtime(&created);

    sprintf(date, "%u-%02u-%02u", day->tm_year + 1900, day->tm_mon + 1, day->tm_mday);
    text_add("Created\n ");
    text_add(date);
    text_add("\n");
}

/* The networks are the keys of an object, and only the first of them can be read.
   The reply is: type, number of networks, length of the first name, the name. */
static void add_network(void) {
    static char more[16];
    unsigned char i, len;

    text_add("Network\n ");
    if (query("%0/NetworkSettings/Networks") != TYPE_OBJECT || uci_reply[1] == 0) {
        add_string("%0/HostConfig/NetworkMode"); /* e.g. that of another container */
        text_add("\n");
        return;
    }

    sprintf(more, " (and %u more)", uci_reply[1] - 1);
    if (uci_reply[1] == 1) more[0] = 0;

    strcpy(path, "%0/NetworkSettings/Networks/");
    len = uci_reply[2];
    if (len > 64) len = 64;
    for (i = 0; i < len; ++i) {
        text_put(uci_reply[i + 3]);
        path[28 + i] = to_petscii(uci_reply[i + 3]);
    }
    strcpy(path + 28 + len, "/IPAddress");
    text_add(" ");
    add_string(path);
    text_add(more);
    text_add("\n");
}

/* Published ports as "8080 -> 80/tcp", others as "80/tcp". */
static void add_ports(void) {
    static char ip[16];
    static char number[14];
    unsigned int public_port, private_port;
    unsigned char i;

    for (i = 0;; ++i) {
        private_port = (unsigned int)query_number(item_path("Ports", i, "PrivatePort"));
        if (!private_port) return;
        if (i == 0) text_add("Ports\n");
        query_string(item_path("Ports", i, "IP"), ip, sizeof(ip));
        if (strcmp(ip, "::") == 0) continue; /* the same port again, for IPv6 */

        text_add(" ");
        public_port = (unsigned int)query_number(item_path("Ports", i, "PublicPort"));
        if (public_port) {
            if (ip[0] && strcmp(ip, "0.0.0.0") != 0) {
                text_add(ip);
                text_add(":");
            }
            sprintf(number, "%u -> ", public_port);
            text_add(number);
        }
        sprintf(number, "%u/", private_port);
        text_add(number);
        add_string(item_path("Ports", i, "Type"));
        text_add("\n");
    }
}

/* Folders and volumes as "/srv/web -> /data". */
static void add_mounts(void) {
    unsigned char i;

    for (i = 0; query(item_path("Mounts", i, "Destination")) == TYPE_STRING; ++i) {
        text_add(i == 0 ? "Mounts\n " : " ");
        if (!add_string(item_path("Mounts", i, "Name"))) add_string(item_path("Mounts", i, "Source"));
        text_add(" -> ");
        add_string(item_path("Mounts", i, "Destination"));
        text_add("\n");
    }
}

unsigned char docker_info(const struct container *item) {
    if (!get_container(item)) return 0;

    add_field("Image", "%0/Image");
    add_field("Command", "%0/Command");
    add_field("Status", "%0/Status");
    add_created();
    add_network();
    add_ports();
    add_mounts();
    if (uci_timed_out) return fail(uci_status, "press r to try again");
    return 1;
}

/*
 * Actions and logs use a plain TCP connection. Docker answers actions with "204 No
 * Content", and the HTTP target of some firmware versions waits forever for the
 * content. Logs are not JSON, and can be longer than that target accepts.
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

static unsigned char open_connection(void) {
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
    return 1;
}

static void close_connection(void) {
    if (uci_timed_out) return;
    uci_begin(TARGET_NETWORK, NET_CLOSE);
    uci_byte(socket);
    uci_run();
}

/* Sends a request about a container, and waits for the first block of the answer.
   Returns its length, or 0 if there is no answer or if Docker refused. */
static unsigned char send_request(const char *method, const struct container *item,
                                  const char *what) {
    unsigned char len = 0;

    /* With HTTP/1.0, Docker closes the connection after its answer. */
    uci_begin(TARGET_NETWORK, NET_WRITE);
    uci_byte(socket);
    uci_text(method);
    uci_text(" /containers/");
    uci_text(item->id);
    uci_text("/");
    uci_text(what);
    uci_text(" HTTP/1.0");
    uci_byte(0x0D); /* not "\r\n", which cc65 turns into PETSCII */
    uci_byte(0x0A);
    uci_byte(0x0D);
    uci_byte(0x0A);
    if (uci_run() && uci_status[0] == '0') len = read_block(); /* "00,OK": it was sent */
    if (len == 0) return fail(uci_status, "press r to see what happened");

    /* "HTTP/1.0 200 OK", 204 without content, or 304 if there was nothing to do */
    if (uci_reply[2 + 9] == '2' || uci_reply[2 + 9] == '3') return len;
    read_error(len);
    docker_hint = "docker refused the request";
    return 0;
}

unsigned char docker_act(const struct container *item, const char *action) {
    unsigned char done;

    if (!open_connection()) return 0;
    done = send_request("POST", item, action) != 0;
    close_connection();
    return done;
}

/* Adds a byte of the logs to the text. Unless the container has a terminal, Docker
   sends each line in a frame: a type from 0 to 2, three zeros, the length of the
   line in 4 bytes, and the line. Lines are at most 16 KB, so the last 2 bytes of
   the length are enough. */
static void add_log_byte(unsigned char c, unsigned char is_first) {
    static unsigned char framed;
    static unsigned char header_left;
    static unsigned int line_left;

    if (is_first) {
        framed = (c <= 2);
        header_left = FRAME_HEADER_SIZE;
    }
    if (!framed) {
        text_put(c);
    } else if (header_left) {
        line_left = (line_left << 8) | c;
        --header_left;
    } else {
        text_put(c);
        --line_left;
    }
    if (framed && header_left == 0 && line_left == 0) header_left = FRAME_HEADER_SIZE;
}

unsigned char docker_logs(const struct container *item) {
    unsigned char len, i, c;
    unsigned char line_ends = 0; /* two in a row end the HTTP headers */
    unsigned char is_first = 1;

    if (!open_connection()) return 0;
    len = send_request("GET", item, "logs?stdout=1&stderr=1&tail=" LOG_LINES);
    if (len == 0) {
        close_connection();
        return 0;
    }

    for (; len; len = read_block()) {
        for (i = 0; i < len; ++i) {
            c = uci_reply[i + 2];
            if (line_ends == 2) {
                add_log_byte(c, is_first);
                is_first = 0;
            } else if (c == 0x0A) {
                ++line_ends;
            } else if (c != 0x0D) {
                line_ends = 0;
            }
        }
    }
    close_connection();
    if (uci_timed_out) return fail(uci_status, "press r to try again");
    return 1;
}
