/* hlx_alloc.c - the C names libhelix takes from stdin/stdlib, given without a C library. */
#include <ihu/ihu.h>

void *malloc(unsigned n) { return ihu_alloc(n); }
void free(void *p) { if (p) ihu_free(p); }
