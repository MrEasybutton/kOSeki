#ifndef TYPES_H
#define TYPES_H

#ifndef NULL
#define NULL 0
#endif

typedef unsigned char uint8;
typedef unsigned short uint16;
typedef unsigned int uint32;
typedef signed char sint8;
typedef signed short sint16;
typedef signed int sint32;
typedef __UINTPTR_TYPE__ uintptr_t;
typedef uint8 byte;
typedef uint16 word;
typedef uint32 dword;
typedef unsigned long long uint64;
typedef long long int64;
typedef int64 qword;
typedef __SIZE_TYPE__ size_t;
typedef uint32 fd_t;
typedef enum {
    FALSE, TRUE
} BOOL;

#endif