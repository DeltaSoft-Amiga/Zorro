/* the .lha reader of ZorroUpdate, for Zorro: memory from exec, as the worker
 * process and the main one use it at the same time */
#include <exec/memory.h>
#include <proto/exec.h>
#include <stdlib.h>
#define malloc(n) AllocVec(n, MEMF_ANY)
#define free(p) FreeVec(p)
#include "update/unlha.c"
