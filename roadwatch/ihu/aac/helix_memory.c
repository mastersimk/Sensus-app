/* helix_memory.c - what libhelix asks of the system: two allocators, mapped onto the SDK's. */
#include <ihu/ihu.h>
#include "helix_memory.h"

void *helix_malloc(int size) { return ihu_alloc((unsigned)size); }
void helix_free(void *ptr) { if (ptr) ihu_free(ptr); }
