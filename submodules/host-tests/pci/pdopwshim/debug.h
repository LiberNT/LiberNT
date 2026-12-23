#ifndef HOSTSHIM_DEBUG_H
#define HOSTSHIM_DEBUG_H
#include <stdio.h>
#define DPRINT1(...) do { fprintf(stderr, __VA_ARGS__); } while (0)
#define DPRINT(...) do {} while (0)
#define DBGPRINT(...) do {} while (0)
#endif
