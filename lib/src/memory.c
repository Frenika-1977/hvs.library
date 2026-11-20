/* Freestanding primitives: struct copies in the core compile to these. */
#include <stddef.h>
__attribute__((optimize("no-tree-loop-distribute-patterns")))
void *memset(void *d, int v, size_t n) { unsigned char *p = d; while (n--) *p++ = (unsigned char)v; return d; }
__attribute__((optimize("no-tree-loop-distribute-patterns")))
void *memcpy(void *d, const void *s, size_t n)
{ unsigned char *a = d; const unsigned char *b = s; while (n--) *a++ = *b++; return d; }
