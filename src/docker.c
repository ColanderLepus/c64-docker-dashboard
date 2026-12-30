/*
 * The list of containers and their details, from the Docker Engine API through the
 * Ultimate's HTTP target (Commodore firmware 1.2 or later). The firmware does the networking
 * and parses the JSON; this code only asks for the fields it wants.
 */
#include "docker.h"

#include <stddef.h>
#include <string.h>

#include "docker_request.h"
#include "number.h"
#include "text.h"
#include "uci.h"

#include <ascii_charmap.h>

/* The firmware accepts at most 16 KB and 1000 JSON values per response, which
   is not enough for a dozen containers, so the list is fetched in pages. */
#define PAGE_SIZE 4

#define TARGET_HTTP 0x06
#define HTTP_FREE_ALL 0x10
#define HTTP_HEADER_CREATE 0x11
#define HTTP_BODY_QUERY 0x2A
#define HTTP_EXCHANGE_OBJ 0x31

#define VERB_GET 0x01
#define NO_BODY 0xFF

/* The types of JSON values */
#define TYPE_INTEGER 0x01
#define TYPE_STRING 0x03
#define TYPE_OBJECT 0x04

/* What follows the type: a number, or the length of a string and the string */
#define REPLY_NUMBER (*(unsigned long *)(uci_reply + 1))
#define REPLY_TEXT ((char *)uci_reply + 2)

#define ID_LENGTH 64 /* of a full container ID; Docker does not page by short IDs */

const char *const state_names[] = {
    "running", "starting", "unhealthy", "paused",   "restarting", "exited",
    "created", "dead",     "removing",  "stopping", "unknown",
};

char docker_address[ADDRESS_SIZE];
char docker_host[HOST_LENGTH + 1];
unsigned int docker_port;

char docker_error[80];
const char *docker_hint;

static unsigned char body; /* handle of the last JSON response, which is a page of the list */

/* What query() is about: the number of a container on that page */
static unsigned char container;

/* What query_item() is about: a list of the first container, and the number of an item */
static const char *item_list;
static unsigned char item_number;

unsigned char docker_failed(const char *hint) {
    strcpy(docker_error, uci_timed_out ? "no answer from the ultimate" : uci_status);
    docker_hint = hint;
    return 0;
}

unsigned char docker_refused(void) {
    docker_hint = "docker refused the request";
    return 0;
}

unsigned char docker_reset(void) {
    return uci_reset() || docker_failed("try a power cycle");
}

unsigned char docker_use_address(void) {
    unsigned int port = DEFAULT_PORT;
    unsigned char length = 0; /* of the name or the IP address of the server */
    unsigned char i, c;

    while ((c = docker_address[length]) != 0 && c != ':') ++length;
    if (length == 0 || length > HOST_LENGTH) return 0;
    if (c == ':') {
        port = 0;
        for (i = length + 1; (c = docker_address[i]) != 0; ++i) {
            c -= '0';
            if (c > 9 || port > 6553) return 0;
            port = port * 10 + c;
            if (port < c) return 0; /* it was more than 65535 */
        }
        if (port == 0) return 0;
    }
    docker_address[length] = 0;
    strcpy(docker_host, docker_address);
    docker_port = port;
    strcat(docker_address, ":");
    strcat(docker_address, number_text(port));
    return 1;
}

static void start_query(void) {
    uci_begin(TARGET_HTTP, HTTP_BODY_QUERY);
    uci_byte(body);
}

/* Runs a query. Returns the type of the value, which follows it in uci_reply[]. If there
   is none, returns 0 and leaves an empty string there. */
static unsigned char run_query(void) {
    if (uci_run() && uci_reply_len > 1) return uci_reply[0];
    REPLY_TEXT[0] = 0;
    return 0;
}

/* Asks for a field of a container, e.g. "%0/Names%0". */
static unsigned char query(const char *field) {
    if (uci_timed_out) return 0;
    start_query();
    uci_byte('%');
    uci_byte('0' + container);
    uci_byte('/');
    uci_text(field);
    return run_query();
}

/* Asks for a field of an item, e.g. "%0/Ports%2/Type". */
static unsigned char query_item(const char *field) {
    if (uci_timed_out) return 0;
    start_query();
    uci_text("%0/");
    uci_text(item_list);
    uci_byte('%');
    uci_text(number_text(item_number));
    uci_byte('/');
    uci_text(field);
    return run_query();
}

/* GETs the first containers, of those that match a filter: "id" for one container,
   or "before" for the ones that come after it in Docker's list. Without an ID, there
   is no filter. */
static unsigned char get_page(unsigned char size, const char *filter, const char *id) {
    uci_begin(TARGET_HTTP, HTTP_FREE_ALL);
    if (!uci_run()) return docker_failed("try a power cycle");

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
            strcpy(uci_status, "no web access in this firmware");
            return docker_failed("update to firmware 1.2 or later");
        }
        return docker_failed("try a power cycle");
    }

    uci_begin(TARGET_HTTP, HTTP_EXCHANGE_OBJ);
    uci_byte(uci_reply[0]); /* the request just created */
    uci_byte(NO_BODY);
    if (!uci_run() || uci_reply_len != 2) {
        /* "400 NO VALID JSON" or "503 SERVICE UNAVAILABLE" */
        return docker_failed(uci_status[0] == '4' ? "not docker, or too many ports or labels"
                                                  : "check the server and its address");
    }
    body = uci_reply[1];
    container = 0;

    /* Docker reports errors this way */
    start_query();
    uci_text("message");
    if (run_query() != TYPE_STRING) return 1;
    REPLY_TEXT[sizeof(docker_error) - 1] = 0;
    strcpy(docker_error, REPLY_TEXT);
    return docker_refused();
}

/* Reads everything but the ID of a container on the current page. */
static void read_container(struct container *item) {
    char *text = REPLY_TEXT;
    unsigned char state;

    query("Names%0");
    if (*text == '/') ++text; /* Docker puts this first */
    text[sizeof(item->name) - 1] = 0;
    strcpy(item->name, text);

    query("State");
    for (state = 0; state != UNKNOWN; ++state) {
        if (strcmp(REPLY_TEXT, state_names[state]) == 0) break;
    }

    query("Status");
    REPLY_TEXT[sizeof(item->status) - 1] = 0;
    strcpy(item->status, REPLY_TEXT);
    text = strchr(REPLY_TEXT, '(');
    if (state == RUNNING && text) {
        /* "(healthy)", "(unhealthy)" or "(health: starting)" */
        if (text[1] == 'u') state = UNHEALTHY;
        if (text[7] == ':') state = STARTING;
    }
    item->state = state;
}

static void forget_usage(struct container *item) {
    item->usage[0] = 0;
    item->system_time = 0;
}

unsigned char docker_load(struct container_list *list) {
    static char last_id[ID_LENGTH + 1];
    struct container *item = list->items;
    unsigned char count = 0;
    unsigned char left; /* to read from the page */

    list->more = 0;
    last_id[0] = 0;
    if (!docker_reset()) return 0;

    do {
        left = PAGE_SIZE;
        while (!get_page(left, "before", last_id)) {
            /* "400 NO VALID JSON": containers with a lot of labels or ports can be too
               much together. */
            if (uci_status[0] != '4' || left == 1) return 0;
            left = 1;
        }
        while (left && query("Id") == TYPE_STRING) {
            if (count == MAX_CONTAINERS) {
                list->more = 1;
                break;
            }
            ++count;
            --left;
            if (!left) memcpy(last_id, REPLY_TEXT, ID_LENGTH);
            REPLY_TEXT[sizeof(item->id) - 1] = 0;
            strcpy(item->id, REPLY_TEXT);
            read_container(item);
            forget_usage(item);
            ++item;
            ++container;
        }
        if (uci_timed_out) return docker_failed("press r to try again");
    } while (!left);
    list->count = count;
    return 1;
}

/* GETs one container, as the only one on the page. The caller checks uci_timed_out
   when it has read what it needs. */
static unsigned char get_container(const struct container *item) {
    if (!docker_reset() || !get_page(1, "id", item->id)) return 0;
    if (query("Id") != TYPE_STRING && !uci_timed_out) {
        strcpy(uci_status, "no such container");
        return docker_failed("press r to try again");
    }
    return 1;
}

unsigned char docker_update(struct container *item) {
    static struct container fresh;

    if (!get_container(item)) return 0;
    read_container(&fresh);
    if (uci_timed_out) return docker_failed("press r to try again");
    memcpy(item, &fresh, offsetof(struct container, id));
    if (item->state > PAUSED) forget_usage(item);
    return 1;
}

static void add_field(const char *heading, const char *field) {
    text_add(heading);
    query(field);
    text_add(REPLY_TEXT);
    text_add("\n");
}

static void add_number(unsigned int number) {
    text_add(number_text(number));
}

/* Adds the month or the day of a date. */
static void add_date_part(unsigned char number) {
    text_add(number < 10 ? "-0" : "-");
    add_number(number);
}

#define FOUR_YEARS (4 * 365 + 1) /* in days, which is right until 2100 */

/* Docker gives the time in seconds since 1970. */
static void add_created(void) {
    static const unsigned char month_days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    unsigned int days = 366 + 365;
    unsigned char years = 0; /* since 1968, which was a leap year */
    unsigned char month = 0;
    unsigned char length;

    if (query("Created") == TYPE_INTEGER) days += (unsigned int)(REPLY_NUMBER / 86400UL);
    while (days >= FOUR_YEARS) {
        days -= FOUR_YEARS;
        years += 4;
    }
    for (;;) {
        length = month_days[month];
        if (month == 1 && (years & 3) == 0) ++length;
        if (days < length) break;
        days -= length;
        if (++month == 12) {
            month = 0;
            ++years;
        }
    }

    text_add("Created\n ");
    add_number(1968 + years);
    add_date_part(month + 1);
    add_date_part((unsigned char)days + 1);
    text_add("\n");
}

/* The networks are the keys of an object, and only the first of them can be read.
   The reply is: type, number of networks, length of the first name, the name. */
static void add_network(void) {
    char *name = REPLY_TEXT + 1;
    unsigned char count;

    if (query("NetworkSettings/Networks") != TYPE_OBJECT || uci_reply[1] == 0) {
        add_field("Network\n ", "HostConfig/NetworkMode"); /* e.g. that of another container */
        return;
    }

    count = uci_reply[1];
    name[uci_reply[2]] = 0;
    text_add("Network\n ");
    text_add(name);
    text_add(" ");

    start_query();
    uci_text("%0/NetworkSettings/Networks/");
    uci_text(name);
    uci_text("/IPAddress");
    run_query();
    text_add(REPLY_TEXT);

    if (count > 1) {
        text_add(" (and ");
        add_number(count - 1);
        text_add(" more)");
    }
    text_add("\n");
}

/* Returns 0 if it has no such port. */
static unsigned int query_port(const char *field) {
    return (query_item(field) == TYPE_INTEGER) ? (unsigned int)REPLY_NUMBER : 0;
}

/* Published ports as "8080 -> 80/tcp", others as "80/tcp". */
static void add_ports(void) {
    unsigned int public_port, private_port;
    unsigned int last_public = 0;
    unsigned int last_private = 0;

    item_list = "Ports";
    for (item_number = 0;; ++item_number) {
        private_port = query_port("PrivatePort");
        if (!private_port) return;
        public_port = query_port("PublicPort");
        if (item_number == 0) text_add("Ports\n");

        query_item("IP");
        if (strcmp(REPLY_TEXT, "::") == 0 && private_port == last_private &&
            public_port == last_public) {
            continue; /* the same port again, for IPv6 */
        }
        last_private = private_port;
        last_public = public_port;

        text_add(" ");
        if (public_port) {
            if (*REPLY_TEXT && strcmp(REPLY_TEXT, "0.0.0.0") != 0) {
                text_add(REPLY_TEXT);
                text_add(":");
            }
            add_number(public_port);
            text_add(" -> ");
        }
        add_number(private_port);
        text_add("/");
        query_item("Type");
        text_add(REPLY_TEXT);
        text_add("\n");
    }
}

/* Volumes and folders as "web-data -> /data". Only volumes have a name. */
static void add_mounts(void) {
    item_list = "Mounts";
    for (item_number = 0;; ++item_number) {
        if (query_item("Name") != TYPE_STRING && query_item("Source") != TYPE_STRING) return;
        text_add(item_number == 0 ? "Mounts\n " : " ");
        text_add(REPLY_TEXT);
        text_add(" -> ");
        query_item("Destination");
        text_add(REPLY_TEXT);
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
    return !uci_timed_out || docker_failed("press r to try again");
}
