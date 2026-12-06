#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int g_lain_argc = 0;
static char** g_lain_argv = 0;

extern uint64_t lain_entry(void);

int main(int argc, char** argv) {
  g_lain_argc = argc;
  g_lain_argv = argv;
  return (int)lain_entry();
}

uint64_t lain_os_argc(void) {
  return (uint64_t)(g_lain_argc > 0 ? g_lain_argc : 0);
}

uint64_t lain_os_argv_len(uint64_t idx) {
  if (!g_lain_argv || idx >= (uint64_t)(g_lain_argc > 0 ? g_lain_argc : 0)) return 0;
  return (uint64_t)strlen(g_lain_argv[idx]);
}

uint64_t lain_os_argv_copy(uint64_t idx, uint64_t buf, uint64_t cap) {
  if (!g_lain_argv || idx >= (uint64_t)(g_lain_argc > 0 ? g_lain_argc : 0)) return 0;
  uint64_t n = (uint64_t)strlen(g_lain_argv[idx]);
  if (n > cap) n = cap;
  if (n > 0 && buf) memcpy((void*)(uintptr_t)buf, g_lain_argv[idx], (size_t)n);
  return n;
}

uint64_t lain_os_eprint(uint64_t ptr, uint64_t len) {
  if (len > 0 && ptr) fwrite((const void*)(uintptr_t)ptr, 1, (size_t)len, stderr);
  return len;
}

uint64_t lain_ext_fopen(uint64_t p, uint64_t m) {
  return (uint64_t)(uintptr_t)fopen((const char*)(uintptr_t)p, (const char*)(uintptr_t)m);
}

uint64_t lain_ext_fclose(uint64_t f) {
  return (uint64_t)(int64_t)fclose((FILE*)(uintptr_t)f);
}

uint64_t lain_ext_fseek(uint64_t f, uint64_t o, uint64_t w) {
  return (uint64_t)(int64_t)fseek((FILE*)(uintptr_t)f, (long)(int64_t)o, (int)(int64_t)w);
}

uint64_t lain_ext_ftell(uint64_t f) {
  return (uint64_t)(int64_t)ftell((FILE*)(uintptr_t)f);
}

uint64_t lain_ext_fread(uint64_t b, uint64_t s, uint64_t n, uint64_t f) {
  return (uint64_t)fread((void*)(uintptr_t)b, (size_t)s, (size_t)n, (FILE*)(uintptr_t)f);
}

uint64_t lain_ext_fwrite(uint64_t b, uint64_t s, uint64_t n, uint64_t f) {
  return (uint64_t)fwrite((const void*)(uintptr_t)b, (size_t)s, (size_t)n, (FILE*)(uintptr_t)f);
}

uint64_t lain_ext_fflush(uint64_t f) {
  return (uint64_t)(int64_t)fflush((FILE*)(uintptr_t)f);
}

uint64_t lain_ext_remove(uint64_t p) {
  return (uint64_t)(int64_t)remove((const char*)(uintptr_t)p);
}

uint64_t lain_ext_putchar(uint64_t c) {
  return (uint64_t)(int64_t)putchar((int)(int64_t)c);
}

uint64_t lain_atomic_load(uint64_t p, uint64_t o) {
  (void)o;
  return __atomic_load_n((uint64_t*)(uintptr_t)p, __ATOMIC_SEQ_CST);
}

void lain_atomic_store(uint64_t p, uint64_t v, uint64_t o) {
  (void)o;
  __atomic_store_n((uint64_t*)(uintptr_t)p, v, __ATOMIC_SEQ_CST);
}

uint64_t lain_atomic_add(uint64_t p, uint64_t d, uint64_t o) {
  (void)o;
  return __atomic_fetch_add((uint64_t*)(uintptr_t)p, d, __ATOMIC_SEQ_CST);
}

uint64_t lain_atomic_cas(uint64_t p, uint64_t e, uint64_t d, uint64_t o) {
  (void)o;
  uint64_t old = e;
  __atomic_compare_exchange_n((uint64_t*)(uintptr_t)p, &old, d, 0, __ATOMIC_SEQ_CST, __ATOMIC_RELAXED);
  return old;
}

void lain_atomic_fence(uint64_t o) {
  (void)o;
  __atomic_thread_fence(__ATOMIC_SEQ_CST);
}
