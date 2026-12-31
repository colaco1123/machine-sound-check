/*
 * Bump allocator. In WebAssembly it starts at __heap_base and grows linear
 * memory on demand; natively it carves a fixed static pool (enough for the
 * tests and for a 20 s, 96 kHz recording).
 */
#include "msc_dsp.h"

#define ALIGN 16u

#if defined(__wasm__)
extern unsigned char __heap_base;
static size_t top; /* offset from __heap_base */

static int ensure(size_t end) {
  size_t base = (size_t)&__heap_base;
  size_t have = __builtin_wasm_memory_size(0) * 65536u;
  if (base + end <= have) return 0;
  size_t need = base + end - have;
  size_t pages = (need + 65535u) / 65536u;
  return __builtin_wasm_memory_grow(0, pages) == (size_t)-1 ? -1 : 0;
}
static unsigned char *base_ptr(void) { return &__heap_base; }
#else
#define POOL_BYTES ((size_t)96 << 20)
static unsigned char pool[POOL_BYTES] __attribute__((aligned(16)));
static size_t top;
static int ensure(size_t end) { return end <= POOL_BYTES ? 0 : -1; }
static unsigned char *base_ptr(void) { return pool; }
#endif

void *msc_alloc(size_t bytes) {
  size_t start = (top + (ALIGN - 1)) & ~(size_t)(ALIGN - 1);
  /* Align the absolute address, not just the offset. */
  size_t misalign = (size_t)(base_ptr() + start) & (ALIGN - 1);
  if (misalign) start += ALIGN - misalign;
  if (bytes > ((size_t)-1) / 2 || ensure(start + bytes) != 0) return 0;
  top = start + bytes;
  return base_ptr() + start;
}

size_t msc_mark(void) { return top; }
void msc_release(size_t mark) {
  if (mark <= top) top = mark;
}
