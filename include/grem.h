#ifndef GREM_H
#define GREM_H

#include "types.h"

struct Process;

BOOL grem_start(struct Process* process, const char* src, BOOL cc);
void grem_cancel(struct Process* process);
BOOL grem_update(void);

#endif