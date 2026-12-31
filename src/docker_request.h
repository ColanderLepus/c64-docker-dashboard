/* What the files that send requests to Docker have in common. */
#ifndef DOCKER_REQUEST_H
#define DOCKER_REQUEST_H

#include "docker.h"

/* The address of the server */
extern char docker_host[HOST_LENGTH + 1];
extern unsigned int docker_port;

/* Clears an earlier problem with the Ultimate. Returns 0 if it does not answer. */
unsigned char docker_reset(void);

/* These say why a request failed, and return 0. The reason is in uci_status[], */
unsigned char docker_failed(const char *hint);

/* or in docker_error[], if Docker sent one. */
unsigned char docker_refused(void);

/* Adds what is only in the details of a container to the text of the information page. These
   can be more than the firmware's HTTP client accepts. */
unsigned char docker_add_details(const struct container *item);

#endif
