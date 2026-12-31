/*
 * Actions, logs and measurements, over a plain TCP connection. Docker answers actions with
 * "204 No Content", and the HTTP target of some firmware versions waits forever for the
 * content. Logs are not JSON, and like the details of a container, they can be longer than that
 * target accepts. The numbers in a measurement are too big for it.
 */
#include "docker.h"

#include <conio.h>
#include <string.h>

#include "docker_request.h"
#include "number.h"
#include "text.h"
#include "uci.h"

#include <ascii_charmap.h>

#define TARGET_NETWORK 0x03
#define NET_OPEN_TCP 0x07
#define NET_CLOSE 0x09
#define NET_READ 0x10
#define NET_WRITE 0x11

/* Docker gives a container 10 seconds to stop, unless it is set up otherwise. */
#define TIMEOUT_SECONDS 60

/* How many lines of a log to ask for */
#define LOG_LINES "100"

#define FRAME_HEADER_SIZE 8 /* in logs */

/* Is RUN/STOP held down? The KERNAL looks 60 times per second. */
#define STOP_PRESSED (*(volatile unsigned char *)0x91 == 0x7F)

static unsigned char socket;
static unsigned char any_key; /* does any key stop waiting for an answer, or only RUN/STOP? */

/* The state of the connection */
#define CLOSED 0 /* by Docker, after all of its answer */
#define OPEN 1
#define GIVEN_UP 2 /* uci_status[] has the reason */
static unsigned char connection;

/* The answer comes in blocks, which follow a 2-byte length in uci_reply[]. This is the place
   there of the next character. */
static unsigned char next;

static unsigned char read_block(void) {
    unsigned int start = ticks();

    while (connection == OPEN) {
        if (STOP_PRESSED || (any_key && kbhit())) {
            strcpy(uci_status, "stopped waiting");
            break;
        }
        uci_begin(TARGET_NETWORK, NET_READ);
        uci_byte(socket);
        uci_byte(253); /* with the length, this is what fits in uci_reply[] */
        uci_byte(0);
        if (!uci_run()) break;
        next = 2;
        if (uci_reply_len > 2) return 1;
        if (uci_reply[0] == 0) {
            connection = CLOSED; /* the firmware has closed its side too */
            return 0;
        }
        /* "02,NO DATA: 11": nothing arrived yet. With 103 or 104, the connection is lost. */
        if (uci_status[13] == '0') break;
        if (ticks() - start >= TIMEOUT_SECONDS * TICKS_PER_SECOND) {
            strcpy(uci_status, "docker is still busy");
            break;
        }
    }
    if (connection == OPEN) connection = GIVEN_UP;
    return 0;
}

/* Is there more of the answer? This waits for it, if necessary. It is a macro because it runs
   for every character. */
#define more() (next != uci_reply_len || read_block())

/* Skips the answer up to the end of a text. Returns 0 if that is not there. */
static unsigned char skip(const char *text) {
    const char *wanted = text;
    unsigned char i, c;

    while (more()) {
        next = uci_find(next, *wanted); /* this skips most of it */
        if (next == uci_reply_len) continue;
        i = 0;
        do {
            ++next;
            ++i;
            c = wanted[i];
            if (!c) return 1;
        } while (more() && uci_reply[next] == c);
    }
    return 0;
}

/* Returns 0 at the end of the answer. */
static unsigned char read_byte(void) {
    if (!more()) return 0;
    return uci_reply[next++];
}

/* Reads the next character of a text in JSON. Returns 0 at its end. */
static unsigned char read_character(void) {
    unsigned char c = read_byte();
    unsigned char i, digit;

    if (c == '"') return 0;
    if (c != '\\') return c;
    c = read_byte();
    if (c == 'n' || c == 'r' || c == 't') return ' ';
    if (c != 'u') return c;
    for (i = 4; i; --i) { /* Docker writes "<" as "\u003c" */
        digit = read_byte();
        if (digit > '9') digit += 9;
        c = (c << 4) | (digit & 0x0F);
    }
    return c;
}

/* Reads {"message":"..."}. If it is long, only the end is kept: that is where Docker says
   what is wrong. */
static void read_error(void) {
    unsigned char used = 0;
    unsigned char c;

    if (skip("\"message\":\"")) {
        while ((c = read_character()) != 0) {
            if (used == sizeof(docker_error) - 1) {
                memmove(docker_error, docker_error + 1, --used);
            }
            docker_error[used] = c;
            ++used;
        }
    }
    docker_error[used] = 0;
}

static void close_connection(void) {
    if (connection == CLOSED || uci_timed_out) return;
    uci_begin(TARGET_NETWORK, NET_CLOSE);
    uci_byte(socket);
    uci_run();
}

/* Sends a request about a container, or about a part of it, and waits for the start of the
   answer. Returns 0 if there is none or if Docker refused. Otherwise, the connection must be
   closed after reading the answer. */
static unsigned char request(const char *method, const struct container *item, const char *what) {
    if (!docker_reset()) return 0;

    uci_begin(TARGET_NETWORK, NET_OPEN_TCP);
    uci_byte(docker_port & 0xFF);
    uci_byte(docker_port >> 8);
    uci_text(docker_host);
    uci_byte(0);
    if (!uci_run() || uci_reply_len != 1) {
        return docker_failed("check the server and its address");
    }
    socket = uci_reply[0];
    connection = OPEN;

    /* With HTTP/1.0, Docker closes the connection after its answer. */
    uci_begin(TARGET_NETWORK, NET_WRITE);
    uci_byte(socket);
    uci_text(method);
    uci_text(" /containers/");
    uci_text(item->id);
    if (*what) uci_byte('/');
    uci_text(what);
    uci_text(" HTTP/1.0\r\n\r\n");
    if (!uci_run() || uci_status[0] != '0' || !read_block()) { /* "00,OK": it was sent */
        docker_failed("press r to see what happened");
    } else if (uci_reply[2 + 9] < '4') {
        /* "HTTP/1.0 200 OK", 204 without content, or 304 if there was nothing to do */
        return 1;
    } else {
        read_error();
        docker_refused();
    }
    close_connection();
    return 0;
}

unsigned char docker_act(const struct container *item, const char *action) {
    unsigned char done;

    if (strcmp(action, "remove") == 0) {
        done = request("DELETE", item, "");
    } else {
        done = request("POST", item, action);
    }
    if (done) close_connection();
    return done;
}

/* Unless the container has a terminal, Docker sends each line in a frame: a type from 0 to 2,
   three zeros, the length of the line in 4 bytes, and the line. Lines are at most 16 KB, so
   the last 2 bytes of the length are enough. */
unsigned char docker_logs(const struct container *item) {
    unsigned int line_left = 0xFFFF;
    unsigned char framed, i, part;

    if (!request("GET", item, "logs?stdout=1&stderr=1&tail=" LOG_LINES)) return 0;

    skip("\r\n\r\n"); /* the HTTP headers */
    framed = more() && uci_reply[next] <= 2;
    while (more()) {
        if (framed) {
            for (i = FRAME_HEADER_SIZE; i && more(); --i) {
                line_left = (line_left << 8) | uci_reply[next];
                ++next;
            }
        }
        while (line_left && more()) {
            part = uci_reply_len - next;
            if (part > line_left) part = (unsigned char)line_left;
            text_add_reply(next, next + part);
            next += part;
            if (framed) line_left -= part;
        }
    }
    if (connection == CLOSED) return 1;

    docker_failed("press r to try again");
    close_connection();
    return 0;
}

/* Reads the number that comes next, without its last digits. */
static unsigned long read_number(unsigned char unused) {
    unsigned char count = 0;
    unsigned char digit;

    while (count != sizeof(digits) && more()) {
        digit = uci_reply[next];
        digit -= '0';
        if (digit > 9) break;
        digits[count] = digit;
        ++count;
        ++next;
    }
    return digits_value(count > unused ? count - unused : 0);
}

/* Skips to a field, and reads the number that it has. */
static unsigned long read_field(const char *name, unsigned char unused) {
    skip(name);
    return read_number(unused);
}

static char details[254]; /* the last text that was read */

/* Reads the rest of a text in JSON. What does not fit is left out. */
static void read_text(void) {
    unsigned char used = 0;
    unsigned char c;

    while ((c = read_character()) != 0) {
        details[used] = c;
        ++used;
        if (used != sizeof(details) - 1) continue;
        while (more()) { /* this is faster, and there can be 4 KB of it */
            c = uci_reply[next];
            ++next;
            if (c == '"') break;
            if (c == '\\') read_byte();
        }
        break;
    }
    details[used] = 0;
}

static void add_detail(const char *heading) {
    text_add(heading);
    text_add(details);
    text_add("\n");
}

/* Reads "Health", the last field of the state, if the container has health checks. Docker keeps
   the last five, with the newest at the end. */
static void add_health_check(void) {
    unsigned char exit_code;
    unsigned char found = 0;
    unsigned char c;

    skip("\"FinishedAt\":\"");
    read_text();
    if (read_byte() != ',') return;
    skip("\"Log\":"); /* [{...},{...}], [] or null */
    for (;;) {
        c = read_byte();
        if (c == '{') {
            found = 1;
            exit_code = (unsigned char)read_field("\"ExitCode\":", 0);
            skip("\"Output\":\"");
            read_text();
        } else if (c != '[' && c != '}' && c != ',') {
            break;
        }
    }
    if (!found) return;
    if (!details[0]) {
        strcpy(details, "exit code ");
        strcat(details, number_text(exit_code));
    }
    add_detail("Health check\n ");
}

unsigned char docker_add_details(const struct container *item) {
    if (!request("GET", item, "json")) return 0;

    /* In the order that Docker sends them */
    skip("\"Created\":\"");
    read_text();
    details[10] = 0; /* only the date */
    add_detail("Created\n ");
    add_health_check();
    skip("\"RestartPolicy\":{\"Name\":\"");
    read_text();
    add_detail("Restart policy\n ");

    if (connection == GIVEN_UP) docker_failed("press r to try again");
    close_connection();
    return connection != GIVEN_UP;
}

/* Writes a number of tenths in 4 places, and then its unit: "12.3%". From the limit on, the
   last digit is left out: " 250%". */
static void put_tenths(char *places, unsigned int tenths, unsigned int limit, char unit) {
    number_text(tenths);
    if (tenths < limit) {
        number_places[0] = number_places[2];
        number_places[1] = number_places[3] | 0x10; /* this makes a 0 of a space */
        number_places[2] = '.';
        number_places[3] = number_places[4];
    }
    number_places[4] = unit;
    memcpy(places, number_places, 5);
}

/* From here on, variables are on the stack: with long ones, that takes half as much code. */
/* clang-format off */
#pragma static-locals (off)
/* clang-format on */

#define HIGHEST_BYTE(number) (((unsigned char *)&(number))[3])

/* The share of one CPU, like "docker stats": it can be more than 100%. The time that elapsed
   is that of all CPUs together. Puts nothing if it is more than 6553%: when a container was
   started again, its time starts at 0, and the difference is an enormous number. */
static void put_cpu(char *places, unsigned long used, unsigned long elapsed, unsigned int cpus) {
    if (!elapsed) return;
    while (HIGHEST_BYTE(elapsed) < 8) { /* to divide exactly, both get as big as they can */
        if (HIGHEST_BYTE(used) >= 16) return;
        elapsed <<= 4;
        used <<= 4;
    }
    elapsed = elapsed / (cpus * 125) >> 3; /* a thousandth of the time of one CPU */
    used = (used + (elapsed >> 1)) / elapsed;
    if (used < 65536UL) put_tenths(places, (unsigned int)used, 1000, '%');
}

/* In units of 100 bytes */
static void put_memory(char *places, unsigned long value) {
    const char *unit = "KMG";

    if (!value) return;                   /* some servers do not measure it */
    value -= (value >> 6) + (value >> 7); /* tenths of a KB, which is 1024 bytes */
    while (value >= 10000UL) {
        value >>= 10;
        ++unit;
    }
    put_tenths(places, (unsigned int)value, 100, *unit);
}

unsigned char docker_usage(struct container *item) {
    unsigned long cpu_time, memory;
    unsigned long system_time = 0;
    unsigned int cpus;

    any_key = 1;
    if (request("GET", item, "stats?stream=0&one-shot=1")) {
        /* Only the ends of the names, if there is no other field with the same one before it */
        cpu_time = read_field("l_usage\":", 5);        /* total_usage */
        system_time = read_field("cpu_usage\":", 5);   /* system_cpu_usage */
        cpus = (unsigned int)read_field("cpus\":", 0); /* online_cpus */
        memory = read_field("{\"usage\":", 2);
        memory -= read_field("inactive_file\":", 2);
        close_connection();
    }
    any_key = 0;
    if (kbhit()) return 1;
    if (connection == GIVEN_UP || !system_time) return 0;

    memset(item->usage, ' ', sizeof(item->usage) - 1);
    item->usage[sizeof(item->usage) - 1] = 0;
    if (item->system_time) {
        put_cpu(item->usage, cpu_time - item->cpu_time, system_time - item->system_time, cpus);
    }
    put_memory(item->usage + 5, memory);
    item->cpu_time = cpu_time;
    item->system_time = system_time;
    return 1;
}
