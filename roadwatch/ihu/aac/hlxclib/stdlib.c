#include <ihu/ihu.h>
void *malloc(unsigned n) { return ihu_alloc(n); }
void free(void *p) { if (p) ihu_free(p); }
