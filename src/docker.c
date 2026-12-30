/*
 * Talks straight to the Docker Engine API through the Ultimate's HTTP target
 * (Commodore firmware 1.2 or later). The firmware does the networking and
 * parses the JSON; this code only asks for the fields it wants.
 */
#include "docker.h"

#include <conio.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "screen.h"
#include "text.h"
#include "uci.h"

/* The firmware accepts at most 16 KB and 1000 JSON values per response, which
   is not enough for a dozen containers, so the list is fetched in pages. */
#define PAGE_SIZE 4

#define TARGET_HTTP 0x06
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

/* Is RUN/STOP held down? The KERNAL looks 60 times per second. */
#define STOP_PRESSED (*(volatile unsigned char *)0x91 == 0x7F)

const char *const state_names[] = {
    "running", "starting", "unhealthy", "paused",   "restarting", "exited",
    "created", "dead",     "removing",  "stopping", "unknown",
};

char docker_address[ADDRESS_SIZE];
char docker_error[80];
const char *docker_hint;

static char host[HOST_LENGTH + 1];
static unsigned int port;

static unsigned char body;      /* handle of the last JSON response */
static unsigned char socket;    /* handle of the last connection */
static unsigned char connected; /* that connection is still open */
static unsigned char any_key;   /* does any key stop waiting for an answer, or only RUN/STOP? */
static char last_id[ID_LENGTH + 1];
static char digits[6];

static unsigned char fail(const char *reason, const char *hint) {
    strcpy(docker_error, reason);
    docker_hint = hint;
    return 0;
}

/* For a reason from Docker, which is in docker_error[] already. */
static unsigned char refused(void) {
    docker_hint = (strlen(docker_error) > SCREEN_WIDTH) ? docker_error + SCREEN_WIDTH
                                                        : "docker refused the request";
    return 0;
}

unsigned char docker_set_address(const char *address) {
    const char *colon = strchr(address, ':');
    unsigned char length = colon ? colon - address : strlen(address);
    unsigned int number = DEFAULT_PORT;
    unsigned char digit;

    if (length == 0 || length > HOST_LENGTH) return 0;
    if (colon) {
        number = 0;
        while (*++colon) {
            digit = *colon - '0';
            if (digit > 9 || number > 6553 || (number == 6553 && digit > 5)) return 0;
            number = number * 10 + digit;
        }
        if (number == 0) return 0;
    }
    memcpy(host, address, length);
    host[length] = 0;
    port = number;
    strcpy(docker_address, host);
    strcat(docker_address, ":");
    append_number(docker_address, port);
    return 1;
}

/* Runs a query. Returns the type of the value, which follows it in uci_reply[]. If
   there is none, returns 0 and leaves an empty string there. */
static unsigned char run_query(void) {
    if (uci_run() && uci_reply_len > 1) return uci_reply[0];
    uci_reply_len = 2;
    return 0;
}

/* Asks for a field of a container on the current page, e.g. "Names%0". */
static unsigned char query(unsigned char index, const char *field) {
    if (uci_timed_out) return 0;
    uci_begin(TARGET_HTTP, HTTP_BODY_QUERY);
    uci_byte(body);
    uci_byte('%');
    uci_byte('0' + index);
    uci_byte('/');
    uci_text(field);
    return run_query();
}

/* Asks for a field in a list of the first container, e.g. "%0/Ports%2/Type". */
static unsigned char query_item(const char *list, unsigned char index, const char *field) {
    if (uci_timed_out) return 0;
    uci_begin(TARGET_HTTP, HTTP_BODY_QUERY);
    uci_byte(body);
    uci_text("%0/");
    uci_text(list);
    uci_byte('%');
    uci_text(utoa(index, digits, 10));
    uci_byte('/');
    uci_text(field);
    return run_query();
}

/* Turns the text in uci_reply[], which starts after 2 bytes, into PETSCII. */
static void reply_to_petscii(void) {
    unsigned char i, c;

    for (i = 2; i < uci_reply_len; ++i) {
        c = uci_reply[i];
        if (c >= 0x61 && c <= 0x7A) {
            c -= 0x20; /* a-z */
        } else if (c >= 0x41 && c <= 0x5A) {
            c += 0x80; /* A-Z */
        } else if (c == 0x5F) {
            c = '_';
        } else if (c < 0x20 || c > 0x5D) {
            c = '?';
        }
        uci_reply[i] = c;
    }
}

/* Copies the string that a query found, cut to fit. */
static void copy_string(char *target, unsigned char size) {
    unsigned char len = uci_reply_len - 2;

    reply_to_petscii();
    if (len >= size) len = size - 1;
    memcpy(target, uci_reply + 2, len);
    target[len] = 0;
}

/* GETs the first containers, of those that match a filter: "id" for one container,
   or "before" for the ones that come after it in Docker's list. Without an ID, there
   is no filter. */
static unsigned char get_page(unsigned char size, const char *filter, const char *id) {
    uci_begin(TARGET_HTTP, HTTP_FREE_ALL);
    if (!uci_run()) return fail(uci_status, "try a power cycle");

    uci_begin(TARGET_HTTP, HTTP_HEADER_CREATE);
    uci_byte(VERB_GET);
    uci_text(docker_address);
    uci_text("/containers/json?limit="); /* this includes the ones that are not up */
    uci_byte('0' + size);
    if (*id) {
        /* filters={"<filter>":["<id>"]} */
        uci_text("&filters=%7B%22");
        uci_text(filter);
        uci_text("%22%3A%5B%22");
        uci_text(id);
        uci_text("%22%5D%7D");
    }
    if (!uci_run() || uci_reply_len != 1) {
        /* "21,UNKNOWN COMMAND" */
        if (uci_status[0] == '2') {
            return fail("no web access in this firmware", "update to firmware 1.2 or later");
        }
        return fail(uci_status, "try a power cycle");
    }

    uci_begin(TARGET_HTTP, HTTP_EXCHANGE_OBJ);
    uci_byte(uci_reply[0]); /* the request just created */
    uci_byte(NO_BODY);
    if (!uci_run() || uci_reply_len != 2) {
        return fail(uci_status, "check the server and its address");
    }
    body = uci_reply[1];

    /* Docker reports errors this way */
    uci_begin(TARGET_HTTP, HTTP_BODY_QUERY);
    uci_byte(body);
    uci_text("message");
    if (run_query() != TYPE_STRING) return 1;
    copy_string(docker_error, sizeof(docker_error));
    return refused();
}

/* Reads everything but the ID of a container on the current page. */
static void read_container(unsigned char index, struct container *item) {
    static char text[sizeof(item->name) + 1]; /* with the "/" that Docker puts first */
    const char *health;
    unsigned char state;

    query(index, "Names%0");
    copy_string(text, sizeof(text));
    strcpy(item->name, text[0] == '/' ? text + 1 : text);
    query(index, "Status");
    copy_string(item->status, sizeof(item->status));
    query(index, "State");
    copy_string(text, sizeof(text));

    for (state = 0; state != UNKNOWN; ++state) {
        if (strcmp(text, state_names[state]) == 0) break;
    }
    if (state == RUNNING) {
        health = strchr(item->status, '(');
        if (health && strcmp(health, "(health: starting)") == 0) state = STARTING;
        if (health && strcmp(health, "(unhealthy)") == 0) state = UNHEALTHY;
    }
    item->state = state;
}

static void forget_usage(struct container *item) {
    item->usage[0] = 0;
    item->system_time = 0;
}

unsigned char docker_load(struct container_list *list) {
    struct container *item = list->items;
    unsigned char i, size;

    list->count = 0;
    list->more = 0;
    last_id[0] = 0;
    if (!uci_reset()) return fail(uci_status, "try a power cycle");

    do {
        size = PAGE_SIZE;
        if (!get_page(size, "before", last_id)) {
            /* "400 NO VALID JSON": containers with a lot of labels or ports can be too
               much together. */
            if (uci_status[0] != '4') return 0;
            size = 1;
            if (!get_page(size, "before", last_id)) return 0;
        }
        for (i = 0; i != size && query(i, "Id") == TYPE_STRING; ++i) {
            if (list->count == MAX_CONTAINERS) {
                list->more = 1;
                return 1;
            }
            memcpy(last_id, uci_reply + 2, ID_LENGTH);
            memcpy(item->id, last_id, sizeof(item->id) - 1);
            item->id[sizeof(item->id) - 1] = 0;
            read_container(i, item);
            forget_usage(item);
            ++item;
            ++list->count;
        }
        if (uci_timed_out) return fail(uci_status, "press r to try again");
    } while (i == size);
    return 1;
}

/* GETs one container, as the only one on the page. The caller checks uci_timed_out
   when it has read what it needs. */
static unsigned char get_container(const struct container *item) {
    if (!uci_reset()) return fail(uci_status, "try a power cycle");
    if (!get_page(1, "id", item->id)) return 0;
    if (query(0, "Id") != TYPE_STRING && !uci_timed_out) {
        return fail("no such container", "press r to try again");
    }
    return 1;
}

unsigned char docker_update(struct container *item) {
    static struct container fresh;

    if (!get_container(item)) return 0;
    read_container(0, &fresh);
    if (uci_timed_out) return fail(uci_status, "press r to try again");
    memcpy(item, &fresh, offsetof(struct container, id));
    if (item->state > PAUSED) forget_usage(item);
    return 1;
}

/* Adds the string that a query found to the text. */
static void add_string(void) {
    text_add_reply(2, uci_reply_len);
}

static void add_field(const char *heading, const char *field) {
    text_add(heading);
    query(0, field);
    add_string();
    text_add("\n");
}

static void add_number(unsigned int number) {
    text_add(utoa(number, digits, 10));
}

/* Returns the number that a query found, or 0. */
static unsigned long number_or_0(unsigned char type) {
    return (type == TYPE_INTEGER) ? *(unsigned long *)(uci_reply + 1) : 0;
}

/* Docker gives the time in seconds since 1970. */
static void add_created(void) {
    static const unsigned char month_days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    unsigned int days = (unsigned int)(number_or_0(query(0, "Created")) / 86400UL);
    unsigned int year = 1970;
    unsigned char month = 0;
    unsigned char length;

    while (days >= 4 * 365 + 1) {
        days -= 4 * 365 + 1;
        year += 4;
    }
    for (;;) {
        length = month_days[month];
        if (month == 1 && (year & 3) == 0) ++length; /* right until 2100 */
        if (days < length) break;
        days -= length;
        if (++month == 12) {
            month = 0;
            ++year;
        }
    }

    text_add("Created\n ");
    add_number(year);
    text_add(month < 9 ? "-0" : "-");
    add_number(month + 1);
    text_add(days < 9 ? "-0" : "-");
    add_number(days + 1);
    text_add("\n");
}

/* The networks are the keys of an object, and only the first of them can be read.
   The reply is: type, number of networks, length of the first name, the name. */
static void add_network(void) {
    unsigned char i, count, end;

    if (query(0, "NetworkSettings/Networks") != TYPE_OBJECT || uci_reply[1] == 0) {
        add_field("Network\n ", "HostConfig/NetworkMode"); /* e.g. that of another container */
        return;
    }

    count = uci_reply[1];
    end = uci_reply[2] + 3;
    text_add("Network\n ");
    text_add_reply(3, end);
    text_add(" ");

    uci_begin(TARGET_HTTP, HTTP_BODY_QUERY);
    uci_byte(body);
    uci_text("%0/NetworkSettings/Networks/");
    for (i = 3; i != end; ++i) uci_byte(uci_reply[i]);
    uci_text("/IPAddress");
    run_query();
    add_string();

    if (count > 1) {
        text_add(" (and ");
        add_number(count - 1);
        text_add(" more)");
    }
    text_add("\n");
}

/* Published ports as "8080 -> 80/tcp", others as "80/tcp". */
static void add_ports(void) {
    unsigned int public_port, private_port;
    unsigned int last_public = 0;
    unsigned int last_private = 0;
    unsigned char i;

    for (i = 0;; ++i) {
        private_port = (unsigned int)number_or_0(query_item("Ports", i, "PrivatePort"));
        if (!private_port) return;
        public_port = (unsigned int)number_or_0(query_item("Ports", i, "PublicPort"));
        if (i == 0) text_add("Ports\n");

        query_item("Ports", i, "IP");
        if (uci_reply_len == 4 && private_port == last_private && public_port == last_public) {
            continue; /* the IP is "::": the same port again, for IPv6 */
        }
        last_private = private_port;
        last_public = public_port;

        text_add(" ");
        if (public_port) {
            if (uci_reply_len > 2 && memcmp(uci_reply + 2, "0.0.0.0", 7) != 0) {
                add_string();
                text_add(":");
            }
            add_number(public_port);
            text_add(" -> ");
        }
        add_number(private_port);
        text_add("/");
        query_item("Ports", i, "Type");
        add_string();
        text_add("\n");
    }
}

/* Volumes and folders as "web-data -> /data". Only volumes have a name. */
static void add_mounts(void) {
    unsigned char i;

    for (i = 0;; ++i) {
        if (query_item("Mounts", i, "Name") != TYPE_STRING &&
            query_item("Mounts", i, "Source") != TYPE_STRING) {
            return;
        }
        text_add(i == 0 ? "Mounts\n " : " ");
        add_string();
        text_add(" -> ");
        query_item("Mounts", i, "Destination");
        add_string();
        text_add("\n");
    }
}

unsigned char docker_info(const struct container *item) {
    if (!get_container(item)) return 0;

    add_field("Image\n ", "Image");
    add_field("Command\n ", "Command");
    add_field("Status\n ", "Status");
    add_created();
    add_network();
    add_ports();
    add_mounts();
    if (uci_timed_out) return fail(uci_status, "press r to try again");
    return 1;
}

/*
 * The rest uses a plain TCP connection. Docker answers actions with "204 No Content", and
 * the HTTP target of some firmware versions waits forever for the content. Logs are not
 * JSON, and can be longer than that target accepts. The usage has numbers that are too big
 * for it.
 */

/* Waits for a block of the answer, which follows its 2-byte length in
   uci_reply[]. Returns the length, or 0 if nothing more comes: "connected" is 0 if
   that is because Docker is done, or else uci_status[] has the reason. */
static unsigned char read_block(void) {
    unsigned int start = (unsigned int)clock();

    do {
        if (STOP_PRESSED || (any_key && kbhit())) {
            strcpy(uci_status, "stopped waiting");
            return 0;
        }
        uci_begin(TARGET_NETWORK, NET_READ);
        uci_byte(socket);
        uci_byte(253); /* with the length, this is what fits in uci_reply[] */
        uci_byte(0);
        if (!uci_run()) return 0;
        if (uci_reply_len > 2) return uci_reply_len - 2;
        if (uci_reply[0] == 0) {
            connected = 0; /* the firmware has closed its side too */
            return 0;
        }
        /* the length is -1 if nothing arrived yet */
    } while ((unsigned int)clock() - start < ACTION_TIMEOUT_SECONDS * TICKS_PER_SECOND);

    strcpy(uci_status, "docker is still busy");
    return 0;
}

/* Finds {"message":"..."} in the answer, of which the first block was read. If it is
   long, only the end is kept: that is where Docker says what is wrong. */
static void read_error(unsigned char len) {
    static const char marker[] = "\"message\":\"";
    unsigned char matched = 0;
    unsigned char used = 0;
    unsigned char escaped = 0;
    unsigned char i, c;

    docker_error[0] = 0;
    for (; len; len = read_block()) {
        reply_to_petscii();
        for (i = 2; i != uci_reply_len; ++i) {
            c = uci_reply[i];
            if (matched < sizeof(marker) - 1) {
                matched = (c == marker[matched]) ? matched + 1 : (c == marker[0]);
                continue;
            }
            if (!escaped) {
                if (c == '"') return;
                escaped = (c == 0x5C); /* a backslash */
                if (escaped) continue;
            }
            escaped = 0;
            if (used == sizeof(docker_error) - 1) {
                memmove(docker_error, docker_error + 1, --used);
            }
            docker_error[used] = c;
            docker_error[++used] = 0;
        }
    }
}

static unsigned char open_connection(void) {
    if (!uci_reset()) return fail(uci_status, "try a power cycle");

    uci_begin(TARGET_NETWORK, NET_OPEN_TCP);
    uci_byte(port & 0xFF);
    uci_byte(port >> 8);
    uci_text(host);
    uci_byte(0);
    if (!uci_run() || uci_reply_len != 1) {
        return fail(uci_status, "check the server and its address");
    }
    socket = uci_reply[0];
    connected = 1;
    return 1;
}

static void close_connection(void) {
    if (!connected || uci_timed_out) return;
    uci_begin(TARGET_NETWORK, NET_CLOSE);
    uci_byte(socket);
    uci_run();
}

/* Sends a request about a container, or about a part of it, and waits for the first block
   of the answer. Returns its length, or 0 if there is no answer or if Docker refused. */
static unsigned char send_request(const char *method, const struct container *item,
                                  const char *what) {
    unsigned char len = 0;

    /* With HTTP/1.0, Docker closes the connection after its answer. */
    uci_begin(TARGET_NETWORK, NET_WRITE);
    uci_byte(socket);
    uci_text(method);
    uci_text(" /containers/");
    uci_text(item->id);
    if (*what) uci_byte('/');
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
    return refused();
}

unsigned char docker_act(const struct container *item, const char *action) {
    unsigned char len;

    if (!open_connection()) return 0;
    if (strcmp(action, "remove") == 0) {
        len = send_request("DELETE", item, "");
    } else {
        len = send_request("POST", item, action);
    }
    close_connection();
    return len != 0;
}

/* Adds a part of the logs, in uci_reply[], to the text. Unless the container has a
   terminal, Docker sends each line in a frame: a type from 0 to 2, three zeros, the
   length of the line in 4 bytes, and the line. Lines are at most 16 KB, so the last 2
   bytes of the length are enough. */
static unsigned char header_left;
static unsigned int line_left;

static void add_frames(unsigned char i, unsigned char end) {
    unsigned char part;

    while (i != end) {
        if (header_left) {
            line_left = (line_left << 8) | uci_reply[i];
            ++i;
            --header_left;
            continue;
        }
        part = end - i;
        if (part > line_left) part = (unsigned char)line_left;
        text_add_reply(i, i + part);
        i += part;
        line_left -= part;
        if (line_left == 0) header_left = FRAME_HEADER_SIZE;
    }
}

unsigned char docker_logs(const struct container *item) {
    unsigned char len, i;
    unsigned char line_ends = 0; /* two in a row end the HTTP headers */
    unsigned char framed = 0xFF; /* not known yet */

    if (!open_connection()) return 0;
    header_left = FRAME_HEADER_SIZE;

    len = send_request("GET", item, "logs?stdout=1&stderr=1&tail=" LOG_LINES);
    if (len == 0) {
        close_connection();
        return 0;
    }
    for (; len; len = read_block()) {
        for (i = 2; line_ends != 2 && i != uci_reply_len; ++i) {
            if (uci_reply[i] == 0x0A) {
                ++line_ends;
            } else if (uci_reply[i] != 0x0D) {
                line_ends = 0;
            }
        }
        if (i == uci_reply_len) continue;
        if (framed == 0xFF) framed = (uci_reply[i] <= 2);
        if (framed) {
            add_frames(i, uci_reply_len);
        } else {
            text_add_reply(i, uci_reply_len);
        }
    }
    if (!connected) return 1;

    fail(uci_status, "press r to try again");
    close_connection();
    return 0;
}

/* The numbers in the answer about the usage, in the order in which they come. There may be
   more with the same names after them: those of an earlier measurement. */
enum {
    CPU_TIME,
    SYSTEM_TIME,
    CPU_COUNT,
    MEMORY,
    CACHE, /* the part of the memory that "docker stats" does not count either */
    FIELD_COUNT
};
static const char *const field_names[] = {
    "\"total_usage\":", "\"system_cpu_usage\":", "\"online_cpus\":",
    "\"usage\":",       "\"inactive_file\":",
};
/* The numbers have up to 20 digits. Leaving out the last ones turns nanoseconds into
   units of 0.1 ms, and bytes into KB. What is still too big for a long loses its highest
   bits, which does not change the difference between two measurements. */
static const unsigned char unused_digits[] = {5, 5, 0, 3, 3};

static unsigned long fields[FIELD_COUNT];
static char number[21];
static unsigned char number_length;

static unsigned long number_field(unsigned char unused) {
    if (number_length <= unused) return 0;
    number[number_length - unused] = 0;
    return atol(number);
}

/* Reads the numbers from the answer, of which the first block was read. Those that are not
   there are 0. Returns 0 if the answer stopped halfway. */
static unsigned char read_fields(unsigned char len) {
    const char *name = field_names[0];
    unsigned char field = 0;
    unsigned char matched = 0;  /* characters of the name */
    unsigned char wanted = '"'; /* the next one, in ASCII, or 0 in the number after it */
    unsigned char i, c;

    memset(fields, 0, sizeof(fields));
    for (; len; len = read_block()) {
        for (i = 2; i != uci_reply_len; ++i) {
            c = uci_reply[i];
            if (c != wanted) {
                if (!matched) continue; /* mostly */
                if (!wanted) {
                    if (c >= '0' && c <= '9') {
                        if (number_length != sizeof(number) - 1) number[number_length++] = c;
                        continue;
                    }
                    fields[field] = number_field(unused_digits[field]);
                    if (++field == FIELD_COUNT) return 1;
                    name = field_names[field];
                }
                matched = 0;
                wanted = '"';
                continue;
            }
            ++matched;
            wanted = name[matched];
            TO_ASCII(wanted)
            number_length = 0;
        }
    }
    return !connected;
}

/* Writes a number that ends before the given place. Returns where it starts. */
static char *put_number(char *end, unsigned int value) {
    do {
        *--end = '0' + value % 10;
        value /= 10;
    } while (value);
    return end;
}

/* The share of one CPU, like "docker stats": it can be more than 100%. Up to 5 characters,
   e.g. "12.3%" or "250%". */
static void put_cpu(struct container *item) {
    unsigned long used = fields[CPU_TIME] - item->cpu_time;
    unsigned long elapsed = fields[SYSTEM_TIME] - item->system_time;
    char *end = item->usage + 5;

    /* The time of the container starts again when the container does. */
    if (!item->system_time || fields[CPU_TIME] < item->cpu_time) return;
    if (fields[CPU_COUNT]) elapsed /= fields[CPU_COUNT];
    while (elapsed > 10000) { /* or the numbers below get too big */
        elapsed >>= 1;
        used >>= 1;
    }
    if (!elapsed) return;
    used = (used * 1000 + elapsed / 2) / elapsed; /* tenths of a percent */
    *--end = '%';
    if (used < 1000) {
        end = put_number(end, (unsigned int)used % 10);
        *--end = '.';
    }
    used /= 10;
    put_number(end, used > 9999 ? 9999 : (unsigned int)used);
}

/* Up to 4 characters, e.g. "1.2G" or "310M". */
static void put_memory(struct container *item) {
    static const char units[] = "KMGT";
    unsigned long value = fields[MEMORY];
    unsigned char unit = 0;
    unsigned int rest = 0;
    char *end = item->usage + sizeof(item->usage) - 1;

    if (!value) return; /* some servers do not measure it */
    if (fields[CACHE] < value) value -= fields[CACHE];
    value -= value * 3 / 128; /* from 1000 to 1024 bytes */
    while (value >= 1000) {
        rest = (unsigned int)value & 1023;
        value >>= 10;
        ++unit;
    }
    *--end = units[unit];
    if (unit && value < 10) {
        end = put_number(end, rest * 10 / 1024);
        *--end = '.';
    }
    put_number(end, (unsigned int)value);
}

unsigned char docker_usage(struct container *item) {
    unsigned char len, done;

    if (!open_connection()) return 0;
    any_key = 1;
    len = send_request("GET", item, "stats?stream=0&one-shot=1");
    done = len && read_fields(len);
    any_key = 0;
    close_connection();
    if (kbhit()) return 1;
    if (!done || !fields[SYSTEM_TIME]) return 0; /* Docker does not know it if it is not up */

    memset(item->usage, ' ', sizeof(item->usage) - 1);
    item->usage[sizeof(item->usage) - 1] = 0;
    put_cpu(item);
    put_memory(item);
    item->cpu_time = fields[CPU_TIME];
    item->system_time = fields[SYSTEM_TIME];
    return 1;
}
