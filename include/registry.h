#ifndef REGISTRY_H
#define REGISTRY_H

#include "types.h"

typedef void (*ProcFun)(void);

typedef struct {
    const char* cmd;
    const char* cmd_sec;
    const char* path;
    ProcFun launch;
    const char* process_name;
} AppDef;

extern const AppDef app_registry[];
extern const size_t app_count;

size_t len_app_ic(void);
const AppDef* loc_app_ic(size_t index);
BOOL launch_cmd_app(const char* command);

#endif