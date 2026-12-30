/* The pages about one container. */
#ifndef VIEW_H
#define VIEW_H

#include "docker.h"

/* Shows the information ('i') or the logs ('l'), until the user goes back. */
void view_container(const struct container *item, char page, unsigned char demo);

#endif
