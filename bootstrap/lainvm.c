#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <pthread.h>
#include <unistd.h>
#include <time.h>
#include <sys/mman.h>
#endif

enum {
  OP_CONST = 0, OP_SYM_ADDR = 1, OP_PARAM = 2,
  OP_ADD = 10, OP_SUB = 11, OP_MUL = 12, OP_UDIV = 13, OP_SDIV = 14, OP_UREM = 15, OP_SREM = 16,
  OP_AND = 17, OP_OR = 18, OP_XOR = 19, OP_SHL = 20, OP_LSHR = 21, OP_ASHR = 22,
  OP_EQ = 30, OP_NE = 31, OP_ULT = 32, OP_ULE = 33, OP_UGT = 34, OP_UGE = 35,
  OP_SLT = 36, OP_SLE = 37, OP_SGT = 38, OP_SGE = 39,
  OP_BITCAST = 40, OP_ZEXT = 41, OP_SEXT = 42, OP_TRUNC = 43, OP_CTZ = 44,
  OP_ALLOCA = 50, OP_LEA = 51, OP_LOAD = 52, OP_STORE = 53,
  OP_CALL = 60, OP_CALL_INDIRECT = 61,
  OP_IF = 70, OP_ELSE = 71, OP_END_IF = 72, OP_LOOP = 73, OP_END_LOOP = 74,
  OP_SWITCH = 75, OP_CASE = 76, OP_DEFAULT = 77, OP_END_SWITCH = 78,
  OP_YIELD = 80, OP_BREAK = 81, OP_CONTINUE = 82, OP_RETURN = 83,
  OP_UNREACHABLE = 84, OP_ASSUME = 85, OP_TRAP = 86,
  OP_VEC_SPLAT = 90, OP_VEC_LOAD = 91, OP_VEC_STORE = 92,
  OP_VEC_EXTRACT = 93, OP_VEC_INSERT = 94, OP_VEC_ADD = 95,
  OP_VEC_SUB = 96, OP_VEC_MUL = 97, OP_VEC_DIV = 98,
  OP_VEC_FMA = 99, OP_VEC_BIT = 100, OP_VEC_CMP = 101,
  OP_VEC_SELECT = 102, OP_VEC_REDUCE = 103
};

enum {
  EXT_UNKNOWN = 0,
  EXT_MALLOC, EXT_CALLOC, EXT_REALLOC, EXT_FREE,
  EXT_MEMCPY, EXT_MEMMOVE, EXT_MEMSET,
  EXT_FOPEN, EXT_FCLOSE, EXT_FREAD, EXT_FWRITE, EXT_FSEEK, EXT_FTELL, EXT_FFLUSH,
  EXT_SYSTEM, EXT_GETENV, EXT_EXIT, EXT_ABORT, EXT_REMOVE, EXT_PUTCHAR,
  EXT_EPRINT, EXT_ARGC, EXT_ARGV_LEN, EXT_ARGV_COPY,
  EXT_ATOMIC_LOAD, EXT_ATOMIC_STORE, EXT_ATOMIC_ADD, EXT_ATOMIC_CAS, EXT_ATOMIC_FENCE,
  EXT_VM_IS_WINDOWS, EXT_VM_CPU_COUNT, EXT_VM_THREAD_SPAWN, EXT_VM_THREAD_JOIN,
  EXT_VM_SLEEP_MS, EXT_VM_NANOS, EXT_VM_ATOMIC_WAIT, EXT_VM_ATOMIC_WAKE_ALL,
  EXT_VM_ALLOC, EXT_VM_WRITE,
  EXT_WIN_GET_STD_HANDLE, EXT_WIN_WRITE_FILE, EXT_WIN_QPC, EXT_WIN_QPF,
  EXT_WIN_SLEEP, EXT_WIN_CLOSE_HANDLE, EXT_WIN_WAIT_OBJ, EXT_WIN_CREATE_THREAD
};

typedef struct {
  uint8_t op, ty_tag;
  uint16_t ty_bits;
  uint32_t dst, a, b, c, aux;
  uint64_t imm;
} Inst;

typedef struct {
  uint32_t max_val;
  uint32_t def_pc;
  uint32_t end_pc;
  uint32_t *targets;
} SwitchTbl;

typedef struct {
  char *name;
  char *link_name;
  uint8_t is_extern, ret_tag, has_vec, ext_id;
  uint16_t ret_bits;
  uint32_t val_count, n_params, n_insts, n_call_args, n_sw;
  Inst *insts;
  uint32_t *call_args;
  int32_t *jump;
  int32_t *next_case;
  int32_t *sw_idx;
  SwitchTbl *sw_tbls;
  void *jit_fn;
  uint8_t jit_ok;
#ifdef LAINVM_PROFILE
  uint64_t prof_calls, prof_insts;
#endif
} Proc;

#ifdef LAINVM_PROFILE
static uint64_t prof_ops[96];
static uint64_t prof_exts[64];
static uint64_t prof_now_ns(void) {
#ifdef _WIN32
  LARGE_INTEGER c, f;
  QueryPerformanceCounter(&c);
  QueryPerformanceFrequency(&f);
  return (uint64_t)((double)c.QuadPart * 1e9 / (double)f.QuadPart);
#else
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
#endif
}
#endif

typedef struct {
  char *name;
  uint8_t *ptr;
  uint32_t len;
  uint8_t is_tls;
  uint32_t tls_off;
} DataSeg;

typedef struct {
  uint32_t entry_idx;
  uint32_t n_datas, n_procs;
  DataSeg *datas;
  Proc *procs;
} Module;

typedef struct { uint64_t lo, hi; } Vec128;

typedef struct {
  uint8_t kind;
  uint32_t res_dst;
  uint64_t label;
  uint32_t loop_pc;
  uint32_t end_pc;
} CtrlFrame;

#define VAL_STK_CAP (1 << 20)
#define VEC_STK_CAP (1 << 16)
#define ALLOCA_STK_CAP (16 << 20)
#define CSTK_CAP (1 << 15)

typedef struct {
  uint64_t *vals;
  Vec128 *vecs;
  uint8_t *alloca;
  CtrlFrame *cstk;
  uint32_t val_top;
  uint32_t vec_top;
  size_t alloca_top;
  int csp;
} VmCtx;

#ifdef _WIN32
static __declspec(thread) uint8_t g_tls_eff[16384];
static __declspec(thread) VmCtx *g_ctx = NULL;
#else
static _Thread_local uint8_t g_tls_eff[16384];
static _Thread_local VmCtx *g_ctx = NULL;
#endif
static int g_argc = 0;
static char **g_argv = NULL;
static Module *g_mod = NULL;

static void init_tls(Module *m) {
  for (uint32_t i = 0; i < m->n_datas; i++) {
    if (m->datas[i].is_tls && m->datas[i].len > 0) {
      memcpy(g_tls_eff + m->datas[i].tls_off, m->datas[i].ptr, m->datas[i].len);
    }
  }
}

static VmCtx *get_ctx(void) {
  VmCtx *c = g_ctx;
  if (!c) {
    c = (VmCtx*)calloc(1, sizeof(VmCtx));
    c->vals = (uint64_t*)malloc(sizeof(uint64_t) * VAL_STK_CAP);
    c->vecs = (Vec128*)malloc(sizeof(Vec128) * VEC_STK_CAP);
    c->alloca = (uint8_t*)malloc(ALLOCA_STK_CAP);
    c->cstk = (CtrlFrame*)malloc(sizeof(CtrlFrame) * CSTK_CAP);
    g_ctx = c;
  }
  return c;
}

static uint64_t vm_call(Module *m, uint32_t pid, uint64_t *args, Vec128 *vargs, uint32_t nargs, Vec128 *vret, const char *caller);
typedef struct { uint32_t pid; uint64_t arg; } VmThreadArg;
#ifdef _WIN32
static DWORD WINAPI vm_thread_trampoline(LPVOID p) {
  VmThreadArg *ta = (VmThreadArg*)p;
  uint32_t pid = ta->pid;
  uint64_t arg = ta->arg;
  free(ta);
  init_tls(g_mod);
  return (DWORD)vm_call(g_mod, pid, &arg, NULL, 1, NULL, "thread");
}
#else
static void *vm_thread_trampoline(void *p) {
  VmThreadArg *ta = (VmThreadArg*)p;
  uint32_t pid = ta->pid;
  uint64_t arg = ta->arg;
  free(ta);
  init_tls(g_mod);
  return (void*)(uintptr_t)vm_call(g_mod, pid, &arg, NULL, 1, NULL, "thread");
}
#endif

static inline uint64_t mask_bits(uint64_t v, uint16_t b) {
  if (b == 0) return 0;
  if (b >= 64) return v;
  return v & ((1ULL << b) - 1ULL);
}
static inline int64_t sext_bits(uint64_t v, uint16_t b) {
  if (b == 0 || b >= 64) return (int64_t)v;
  uint64_t m = 1ULL << (b - 1);
  v = mask_bits(v, b);
  return (int64_t)((v ^ m) - m);
}
static inline uint64_t ty_bytes(uint8_t tag, uint16_t bits) {
  if (tag == 0) return 0;
  if (tag == 4) return 8;
  return bits <= 8 ? 1 : (uint64_t)bits >> 3;
}

typedef struct { const uint8_t *p; size_t len, pos; } Reader;
static uint8_t rd_u8(Reader *r) { return r->pos < r->len ? r->p[r->pos++] : 0; }
static uint16_t rd_u16(Reader *r) { uint16_t a = rd_u8(r), b = rd_u8(r); return a | (uint16_t)(b << 8); }
static uint32_t rd_u32(Reader *r) {
  uint32_t a = rd_u16(r), b = rd_u16(r);
  return a | (b << 16);
}
static uint64_t rd_u64(Reader *r) {
  uint64_t a = rd_u32(r), b = rd_u32(r);
  return a | (b << 32);
}
static uint64_t rd_var(Reader *r) {
  uint64_t v = 0; int sh = 0;
  while (r->pos < r->len) {
    uint8_t b = r->p[r->pos++];
    v |= (uint64_t)(b & 127) << sh;
    if ((b & 128) == 0) break;
    sh += 7;
  }
  return v;
}
static char *rd_str(Reader *r) {
  uint32_t n = rd_u32(r);
  char *s = (char*)malloc((size_t)n + 1);
  if (n > 0) memcpy(s, r->p + r->pos, n);
  r->pos += n;
  s[n] = '\0';
  return s;
}
static char *rd_str_v2(Reader *r) {
  uint32_t n = (uint32_t)rd_var(r);
  char *s = (char*)malloc((size_t)n + 1);
  if (n > 0) memcpy(s, r->p + r->pos, n);
  r->pos += n;
  s[n] = '\0';
  return s;
}
static void rd_ty_v2(Reader *r, uint8_t *tag, uint16_t *bits) {
  uint8_t t = rd_u8(r);
  if (t == 0) { *tag = 0; *bits = 0; }
  else if (t == 4) { *tag = 4; *bits = 64; }
  else if (t == 5) { *tag = 1; *bits = 1; }
  else if (t == 6) { *tag = 1; *bits = 8; }
  else if (t == 7) { *tag = 1; *bits = 16; }
  else if (t == 8) { *tag = 1; *bits = 32; }
  else if (t == 9) { *tag = 1; *bits = 64; }
  else if (t == 10) { *tag = 2; *bits = 32; }
  else if (t == 11) { *tag = 2; *bits = 64; }
  else if (t == 12) { *tag = 3; *bits = 128; }
  else { *tag = t; *bits = (uint16_t)rd_var(r); }
}

static uint8_t resolve_ext_id(const char *name) {
  if (strcmp(name, "malloc") == 0) return EXT_MALLOC;
  if (strcmp(name, "calloc") == 0) return EXT_CALLOC;
  if (strcmp(name, "realloc") == 0) return EXT_REALLOC;
  if (strcmp(name, "free") == 0) return EXT_FREE;
  if (strcmp(name, "memcpy") == 0) return EXT_MEMCPY;
  if (strcmp(name, "memmove") == 0) return EXT_MEMMOVE;
  if (strcmp(name, "memset") == 0) return EXT_MEMSET;
  if (strcmp(name, "fopen") == 0) return EXT_FOPEN;
  if (strcmp(name, "fclose") == 0) return EXT_FCLOSE;
  if (strcmp(name, "fread") == 0) return EXT_FREAD;
  if (strcmp(name, "fwrite") == 0) return EXT_FWRITE;
  if (strcmp(name, "fseek") == 0) return EXT_FSEEK;
  if (strcmp(name, "ftell") == 0) return EXT_FTELL;
  if (strcmp(name, "fflush") == 0) return EXT_FFLUSH;
  if (strcmp(name, "system") == 0) return EXT_SYSTEM;
  if (strcmp(name, "getenv") == 0) return EXT_GETENV;
  if (strcmp(name, "exit") == 0) return EXT_EXIT;
  if (strcmp(name, "abort") == 0) return EXT_ABORT;
  if (strcmp(name, "remove") == 0) return EXT_REMOVE;
  if (strcmp(name, "putchar") == 0) return EXT_PUTCHAR;
  if (strcmp(name, "lain_os_eprint") == 0) return EXT_EPRINT;
  if (strcmp(name, "lain_os_argc") == 0) return EXT_ARGC;
  if (strcmp(name, "lain_os_argv_len") == 0) return EXT_ARGV_LEN;
  if (strcmp(name, "lain_os_argv_copy") == 0) return EXT_ARGV_COPY;
  if (strcmp(name, "lain_atomic_load") == 0) return EXT_ATOMIC_LOAD;
  if (strcmp(name, "lain_atomic_store") == 0) return EXT_ATOMIC_STORE;
  if (strcmp(name, "lain_atomic_add") == 0) return EXT_ATOMIC_ADD;
  if (strcmp(name, "lain_atomic_cas") == 0) return EXT_ATOMIC_CAS;
  if (strcmp(name, "lain_atomic_fence") == 0) return EXT_ATOMIC_FENCE;
  if (strcmp(name, "lain_vm_is_windows") == 0) return EXT_VM_IS_WINDOWS;
  if (strcmp(name, "lain_vm_cpu_count") == 0) return EXT_VM_CPU_COUNT;
  if (strcmp(name, "lain_vm_thread_spawn") == 0) return EXT_VM_THREAD_SPAWN;
  if (strcmp(name, "lain_vm_thread_join") == 0) return EXT_VM_THREAD_JOIN;
  if (strcmp(name, "lain_vm_sleep_ms") == 0) return EXT_VM_SLEEP_MS;
  if (strcmp(name, "lain_vm_nanos") == 0) return EXT_VM_NANOS;
  if (strcmp(name, "lain_vm_atomic_wait") == 0) return EXT_VM_ATOMIC_WAIT;
  if (strcmp(name, "lain_vm_atomic_wake_all") == 0) return EXT_VM_ATOMIC_WAKE_ALL;
  if (strcmp(name, "lain_vm_alloc") == 0) return EXT_VM_ALLOC;
  if (strcmp(name, "lain_vm_free") == 0) return EXT_FREE;
  if (strcmp(name, "lain_vm_memcpy") == 0) return EXT_MEMCPY;
  if (strcmp(name, "lain_vm_abort") == 0) return EXT_ABORT;
  if (strcmp(name, "lain_vm_write") == 0) return EXT_VM_WRITE;
  if (strcmp(name, "lain_vm_flush") == 0) return EXT_FFLUSH;
  if (strcmp(name, "lain_vm_argc") == 0) return EXT_ARGC;
  if (strcmp(name, "lain_vm_argv_len") == 0) return EXT_ARGV_LEN;
  if (strcmp(name, "lain_vm_argv_copy") == 0) return EXT_ARGV_COPY;
  if (strcmp(name, "lain_vm_fopen") == 0) return EXT_FOPEN;
  if (strcmp(name, "lain_vm_fclose") == 0) return EXT_FCLOSE;
  if (strcmp(name, "lain_vm_fread") == 0) return EXT_FREAD;
  if (strcmp(name, "lain_vm_fwrite") == 0) return EXT_FWRITE;
  if (strcmp(name, "lain_vm_fseek") == 0) return EXT_FSEEK;
  if (strcmp(name, "lain_vm_ftell") == 0) return EXT_FTELL;
  if (strcmp(name, "lain_vm_remove") == 0) return EXT_REMOVE;
  if (strcmp(name, "lain_vm_exec") == 0) return EXT_SYSTEM;
  if (strcmp(name, "lain_vm_getenv") == 0) return EXT_GETENV;
  if (strcmp(name, "lain_vm_exit") == 0) return EXT_EXIT;
  if (strcmp(name, "lain_vm_atomic_load") == 0) return EXT_ATOMIC_LOAD;
  if (strcmp(name, "lain_vm_atomic_store") == 0) return EXT_ATOMIC_STORE;
  if (strcmp(name, "lain_vm_atomic_add") == 0) return EXT_ATOMIC_ADD;
  if (strcmp(name, "lain_vm_atomic_cas") == 0) return EXT_ATOMIC_CAS;
  if (strcmp(name, "lain_vm_atomic_fence") == 0) return EXT_ATOMIC_FENCE;
  if (strcmp(name, "GetStdHandle") == 0) return EXT_WIN_GET_STD_HANDLE;
  if (strcmp(name, "WriteFile") == 0) return EXT_WIN_WRITE_FILE;
  if (strcmp(name, "QueryPerformanceCounter") == 0) return EXT_WIN_QPC;
  if (strcmp(name, "QueryPerformanceFrequency") == 0) return EXT_WIN_QPF;
  if (strcmp(name, "Sleep") == 0) return EXT_WIN_SLEEP;
  if (strcmp(name, "CloseHandle") == 0) return EXT_WIN_CLOSE_HANDLE;
  if (strcmp(name, "WaitForSingleObject") == 0) return EXT_WIN_WAIT_OBJ;
  if (strcmp(name, "CreateThread") == 0) return EXT_WIN_CREATE_THREAD;
  return EXT_UNKNOWN;
}

static void build_cfg(Proc *pr) {
  uint32_t n = pr->n_insts;
  pr->jump = (int32_t*)malloc(sizeof(int32_t) * (n ? n : 1));
  pr->next_case = (int32_t*)malloc(sizeof(int32_t) * (n ? n : 1));
  pr->sw_idx = (int32_t*)malloc(sizeof(int32_t) * (n ? n : 1));
  for (uint32_t i = 0; i < n; i++) { pr->jump[i] = -1; pr->next_case[i] = -1; pr->sw_idx[i] = -1; }
  uint32_t stk[256];
  uint32_t sw_prev[256];
  int sp = 0;
  uint32_t sw_count = 0;
  for (uint32_t i = 0; i < n; i++) {
    uint8_t op = pr->insts[i].op;
    if (op >= OP_VEC_SPLAT || pr->insts[i].ty_tag == 3) pr->has_vec = 1;
    if (op == OP_IF || op == OP_LOOP || op == OP_SWITCH) {
      if (op == OP_SWITCH) sw_count++;
      stk[sp] = i;
      sw_prev[sp] = i;
      sp++;
    } else if (op == OP_ELSE) {
      uint32_t top = stk[sp - 1];
      pr->jump[top] = (int32_t)i;
      stk[sp - 1] = i;
    } else if (op == OP_END_IF) {
      uint32_t top = stk[--sp];
      pr->jump[top] = (int32_t)i;
    } else if (op == OP_END_LOOP) {
      uint32_t top = stk[--sp];
      pr->jump[top] = (int32_t)i;
      pr->jump[i] = (int32_t)top;
    } else if (op == OP_CASE || op == OP_DEFAULT) {
      int k = sp - 1;
      while (k >= 0 && pr->insts[stk[k]].op != OP_SWITCH) k--;
      if (k >= 0) {
        pr->next_case[sw_prev[k]] = (int32_t)i;
        sw_prev[k] = i;
      }
      uint32_t prev = stk[sp - 1];
      if (pr->insts[prev].op == OP_CASE || pr->insts[prev].op == OP_DEFAULT) {
        pr->jump[prev] = (int32_t)i;
        stk[sp - 1] = i;
      } else {
        stk[sp++] = i;
      }
    } else if (op == OP_END_SWITCH) {
      while (sp > 0) {
        uint32_t top = stk[--sp];
        pr->jump[top] = (int32_t)i;
        if (pr->insts[top].op == OP_SWITCH) break;
      }
    }
  }
  if (sw_count > 0) {
    pr->sw_tbls = (SwitchTbl*)calloc(sw_count, sizeof(SwitchTbl));
    for (uint32_t i = 0; i < n; i++) {
      if (pr->insts[i].op == OP_SWITCH) {
        uint32_t end_pc = (uint32_t)pr->jump[i];
        uint32_t def_pc = end_pc + 1;
        uint64_t max_imm = 0;
        uint32_t cnt = 0;
        int32_t cur = pr->next_case[i];
        while (cur >= 0) {
          uint8_t sop = pr->insts[cur].op;
          if (sop == OP_CASE) {
            if (pr->insts[cur].imm > max_imm) max_imm = pr->insts[cur].imm;
            cnt++;
          } else if (sop == OP_DEFAULT) {
            def_pc = (uint32_t)cur + 1;
          }
          cur = pr->next_case[cur];
        }
        if (cnt > 0 && max_imm < 256) {
          uint32_t id = pr->n_sw++;
          SwitchTbl *t = &pr->sw_tbls[id];
          t->max_val = (uint32_t)max_imm;
          t->def_pc = def_pc;
          t->end_pc = end_pc;
          t->targets = (uint32_t*)malloc(sizeof(uint32_t) * (t->max_val + 1));
          for (uint32_t j = 0; j <= t->max_val; j++) t->targets[j] = def_pc;
          cur = pr->next_case[i];
          while (cur >= 0) {
            if (pr->insts[cur].op == OP_CASE) t->targets[pr->insts[cur].imm] = (uint32_t)cur + 1;
            cur = pr->next_case[cur];
          }
          pr->sw_idx[i] = (int32_t)id;
        }
      }
    }
  }
}

static Module load_lir(const char *path) {
  FILE *f = fopen(path, "rb");
  if (!f) { fprintf(stderr, "lainvm: cannot open %s\n", path); exit(1); }
  fseek(f, 0, SEEK_END);
  long sz = ftell(f);
  fseek(f, 0, SEEK_SET);
  uint8_t *buf = (uint8_t*)malloc((size_t)sz);
  if ((long)fread(buf, 1, (size_t)sz, f) != sz) { fprintf(stderr, "lainvm: read error\n"); exit(1); }
  fclose(f);
  int is_v3 = (memcmp(buf, "LAINIR03", 8) == 0);
  int is_v2 = is_v3 || (memcmp(buf, "LAINIR02", 8) == 0);
  if (sz < 12 || (!is_v2 && memcmp(buf, "LAINIR01", 8) != 0)) { fprintf(stderr, "lainvm: bad magic\n"); exit(1); }
  Reader rd = { buf, (size_t)sz, 8 };
  if (is_v3) {
    uint32_t raw_len = rd_u32(&rd);
    uint8_t *raw = (uint8_t*)malloc((size_t)raw_len + 16);
    uint32_t op = 0;
    while (rd.pos < rd.len && op < raw_len) {
      uint8_t tag = rd.p[rd.pos++];
      for (int bit = 0; bit < 8 && rd.pos < rd.len && op < raw_len; bit++) {
        if (tag & (1 << bit)) {
          uint16_t w = rd_u16(&rd);
          uint32_t len = (w & 15) + 3;
          uint32_t off = (w >> 4) + 1;
          for (uint32_t k = 0; k < len && op < raw_len; k++) {
            raw[op] = raw[op - off];
            op++;
          }
        } else {
          raw[op++] = rd.p[rd.pos++];
        }
      }
    }
    free(buf);
    buf = raw;
    rd.p = buf;
    rd.len = op;
    rd.pos = 0;
  }
  Module m;
  m.entry_idx = is_v2 ? (uint32_t)rd_var(&rd) : rd_u32(&rd);
  m.n_datas = is_v2 ? (uint32_t)rd_var(&rd) : rd_u32(&rd);
  m.datas = (DataSeg*)calloc(m.n_datas ? m.n_datas : 1, sizeof(DataSeg));
  uint32_t tls_cursor = 0;
  for (uint32_t i = 0; i < m.n_datas; i++) {
    m.datas[i].name = is_v2 ? rd_str_v2(&rd) : rd_str(&rd);
    (void)rd_u8(&rd);
    uint32_t align = is_v2 ? (uint32_t)rd_var(&rd) : rd_u32(&rd);
    uint32_t blen = is_v2 ? (uint32_t)rd_var(&rd) : rd_u32(&rd);
    if (align < 16) align = 16;
    uint8_t *mem = (uint8_t*)calloc(1, (size_t)(blen ? blen : 1) + align);
    uintptr_t p = ((uintptr_t)mem + (align - 1)) & ~(uintptr_t)(align - 1);
    if (blen > 0) memcpy((void*)p, rd.p + rd.pos, blen);
    rd.pos += blen;
    m.datas[i].ptr = (uint8_t*)p;
    m.datas[i].len = blen;
    m.datas[i].is_tls = (strcmp(m.datas[i].name, "_eff_state") == 0 || strncmp(m.datas[i].name, "_tls_", 5) == 0) ? 1 : 0;
    if (m.datas[i].is_tls) {
      uint32_t sz_tls = blen ? blen : 16;
      sz_tls = (sz_tls + 15u) & ~15u;
      m.datas[i].tls_off = tls_cursor;
      tls_cursor += sz_tls;
    }
  }
  m.n_procs = is_v2 ? (uint32_t)rd_var(&rd) : rd_u32(&rd);
  m.procs = (Proc*)calloc(m.n_procs ? m.n_procs : 1, sizeof(Proc));
  for (uint32_t i = 0; i < m.n_procs; i++) {
    Proc *pr = &m.procs[i];
    pr->name = is_v2 ? rd_str_v2(&rd) : rd_str(&rd);
    pr->link_name = is_v2 ? rd_str_v2(&rd) : rd_str(&rd);
    pr->is_extern = rd_u8(&rd);
    if (is_v2) rd_ty_v2(&rd, &pr->ret_tag, &pr->ret_bits);
    else { pr->ret_tag = rd_u8(&rd); pr->ret_bits = rd_u16(&rd); }
    pr->val_count = is_v2 ? (uint32_t)rd_var(&rd) : rd_u32(&rd);
    pr->n_params = is_v2 ? (uint32_t)rd_var(&rd) : rd_u32(&rd);
    for (uint32_t k = 0; k < pr->n_params; k++) {
      uint8_t pt; uint16_t pb;
      if (is_v2) rd_ty_v2(&rd, &pt, &pb);
      else { pt = rd_u8(&rd); (void)rd_u16(&rd); }
      if (pt == 3) pr->has_vec = 1;
    }
    pr->n_insts = is_v2 ? (uint32_t)rd_var(&rd) : rd_u32(&rd);
    pr->insts = (Inst*)calloc((size_t)pr->n_insts + 1, sizeof(Inst));
    for (uint32_t k = 0; k < pr->n_insts; k++) {
      Inst *ins = &pr->insts[k];
      if (is_v2) {
        ins->op = rd_u8(&rd);
        uint8_t fl = rd_u8(&rd);
        if (fl & 1) rd_ty_v2(&rd, &ins->ty_tag, &ins->ty_bits);
        if (fl & 2) ins->dst = (uint32_t)rd_var(&rd);
        if (fl & 4) ins->a = (uint32_t)rd_var(&rd);
        if (fl & 8) ins->b = (uint32_t)rd_var(&rd);
        if (fl & 16) ins->c = (uint32_t)rd_var(&rd);
        if (fl & 32) ins->imm = rd_var(&rd);
        if (fl & 64) ins->aux = (uint32_t)rd_var(&rd);
      } else {
        ins->op = rd_u8(&rd);
        ins->ty_tag = rd_u8(&rd);
        ins->ty_bits = rd_u16(&rd);
        ins->dst = rd_u32(&rd);
        ins->a = rd_u32(&rd);
        ins->b = rd_u32(&rd);
        ins->c = rd_u32(&rd);
        ins->imm = rd_u64(&rd);
        ins->aux = rd_u32(&rd);
      }
    }
    pr->insts[pr->n_insts].op = OP_RETURN;
    pr->n_call_args = is_v2 ? (uint32_t)rd_var(&rd) : rd_u32(&rd);
    pr->call_args = (uint32_t*)calloc(pr->n_call_args ? pr->n_call_args : 1, sizeof(uint32_t));
    for (uint32_t k = 0; k < pr->n_call_args; k++) pr->call_args[k] = is_v2 ? (uint32_t)rd_var(&rd) : rd_u32(&rd);
    if (pr->is_extern) pr->ext_id = resolve_ext_id(pr->link_name);
    else build_cfg(pr);
  }
  free(buf);
  return m;
}

typedef struct {
#ifdef _WIN32
  CRITICAL_SECTION cs;
  CONDITION_VARIABLE cv;
#else
  pthread_mutex_t mtx;
  pthread_cond_t cv;
#endif
} VmWaitBucket;

static VmWaitBucket g_wait_tbl[64];
static volatile long g_wait_init = 0;

static VmWaitBucket *vm_wait_bucket(uint64_t addr) {
#ifdef _WIN32
  if (__atomic_load_n(&g_wait_init, __ATOMIC_ACQUIRE) != 2) {
    if (InterlockedCompareExchange(&g_wait_init, 1, 0) == 0) {
      for (int i = 0; i < 64; i++) {
        InitializeCriticalSection(&g_wait_tbl[i].cs);
        InitializeConditionVariable(&g_wait_tbl[i].cv);
      }
      __atomic_store_n(&g_wait_init, 2, __ATOMIC_RELEASE);
    } else {
      while (__atomic_load_n(&g_wait_init, __ATOMIC_ACQUIRE) != 2) Sleep(0);
    }
  }
#else
  static pthread_mutex_t init_mtx = PTHREAD_MUTEX_INITIALIZER;
  if (__atomic_load_n(&g_wait_init, __ATOMIC_ACQUIRE) != 2) {
    pthread_mutex_lock(&init_mtx);
    if (g_wait_init == 0) {
      for (int i = 0; i < 64; i++) {
        pthread_mutex_init(&g_wait_tbl[i].mtx, NULL);
        pthread_cond_init(&g_wait_tbl[i].cv, NULL);
      }
      __atomic_store_n(&g_wait_init, 2, __ATOMIC_RELEASE);
    }
    pthread_mutex_unlock(&init_mtx);
  }
#endif
  return &g_wait_tbl[((uintptr_t)addr >> 3) & 63u];
}

static void vm_atomic_wait(uint64_t addr, uint64_t expected) {
  VmWaitBucket *b = vm_wait_bucket(addr);
#ifdef _WIN32
  EnterCriticalSection(&b->cs);
  if (__atomic_load_n((uint64_t*)(uintptr_t)addr, __ATOMIC_ACQUIRE) == expected) {
    SleepConditionVariableCS(&b->cv, &b->cs, INFINITE);
  }
  LeaveCriticalSection(&b->cs);
#else
  pthread_mutex_lock(&b->mtx);
  if (__atomic_load_n((uint64_t*)(uintptr_t)addr, __ATOMIC_ACQUIRE) == expected) {
    pthread_cond_wait(&b->cv, &b->mtx);
  }
  pthread_mutex_unlock(&b->mtx);
#endif
}

static void vm_atomic_wake_all(uint64_t addr) {
  VmWaitBucket *b = vm_wait_bucket(addr);
#ifdef _WIN32
  EnterCriticalSection(&b->cs);
  WakeAllConditionVariable(&b->cv);
  LeaveCriticalSection(&b->cs);
#else
  pthread_mutex_lock(&b->mtx);
  pthread_cond_broadcast(&b->cv);
  pthread_mutex_unlock(&b->mtx);
#endif
}

static uint64_t call_extern(Proc *pr, uint64_t *a) {
  switch (pr->ext_id) {
    case EXT_MALLOC: return (uint64_t)(uintptr_t)malloc((size_t)a[0]);
    case EXT_CALLOC: return (uint64_t)(uintptr_t)calloc((size_t)a[0], (size_t)a[1]);
    case EXT_REALLOC: return (uint64_t)(uintptr_t)realloc((void*)(uintptr_t)a[0], (size_t)a[1]);
    case EXT_FREE: free((void*)(uintptr_t)a[0]); return 0;
    case EXT_MEMCPY: return (uint64_t)(uintptr_t)memcpy((void*)(uintptr_t)a[0], (const void*)(uintptr_t)a[1], (size_t)a[2]);
    case EXT_MEMMOVE: return (uint64_t)(uintptr_t)memmove((void*)(uintptr_t)a[0], (const void*)(uintptr_t)a[1], (size_t)a[2]);
    case EXT_MEMSET: return (uint64_t)(uintptr_t)memset((void*)(uintptr_t)a[0], (int)a[1], (size_t)a[2]);
    case EXT_FOPEN: return (uint64_t)(uintptr_t)fopen((const char*)(uintptr_t)a[0], (const char*)(uintptr_t)a[1]);
    case EXT_FCLOSE: return (uint64_t)(int64_t)fclose((FILE*)(uintptr_t)a[0]);
    case EXT_FREAD: return (uint64_t)fread((void*)(uintptr_t)a[0], (size_t)a[1], (size_t)a[2], (FILE*)(uintptr_t)a[3]);
    case EXT_FWRITE: return (uint64_t)fwrite((const void*)(uintptr_t)a[0], (size_t)a[1], (size_t)a[2], (FILE*)(uintptr_t)a[3]);
    case EXT_FSEEK: return (uint64_t)(int64_t)fseek((FILE*)(uintptr_t)a[0], (long)a[1], (int)a[2]);
    case EXT_FTELL: return (uint64_t)(int64_t)ftell((FILE*)(uintptr_t)a[0]);
    case EXT_FFLUSH: return (uint64_t)(int64_t)fflush((FILE*)(uintptr_t)a[0]);
    case EXT_SYSTEM: return (uint64_t)(int64_t)system((const char*)(uintptr_t)a[0]);
    case EXT_GETENV: return (uint64_t)(uintptr_t)getenv((const char*)(uintptr_t)a[0]);
    case EXT_EXIT: exit((int)a[0]); return 0;
    case EXT_ABORT: abort(); return 0;
    case EXT_REMOVE: return (uint64_t)(int64_t)remove((const char*)(uintptr_t)a[0]);
    case EXT_PUTCHAR: return (uint64_t)(int64_t)putchar((int)(int64_t)a[0]);
    case EXT_EPRINT:
      if (a[1] > 0 && a[0]) fwrite((const void*)(uintptr_t)a[0], 1, (size_t)a[1], stderr);
      return a[1];
    case EXT_ARGC: return (uint64_t)(g_argc > 0 ? g_argc : 0);
    case EXT_ARGV_LEN: {
      uint64_t idx = a[0];
      return (!g_argv || idx >= (uint64_t)g_argc) ? 0 : (uint64_t)strlen(g_argv[idx]);
    }
    case EXT_ARGV_COPY: {
      uint64_t idx = a[0], buf = a[1], cap = a[2];
      if (!g_argv || idx >= (uint64_t)g_argc) return 0;
      uint64_t n = (uint64_t)strlen(g_argv[idx]);
      if (n > cap) n = cap;
      if (n > 0 && buf) memcpy((void*)(uintptr_t)buf, g_argv[idx], (size_t)n);
      return n;
    }
    case EXT_ATOMIC_LOAD: return __atomic_load_n((uint64_t*)(uintptr_t)a[0], __ATOMIC_SEQ_CST);
    case EXT_ATOMIC_STORE: __atomic_store_n((uint64_t*)(uintptr_t)a[0], a[1], __ATOMIC_SEQ_CST); return 0;
    case EXT_ATOMIC_ADD: return __atomic_fetch_add((uint64_t*)(uintptr_t)a[0], a[1], __ATOMIC_SEQ_CST);
    case EXT_ATOMIC_CAS: {
      uint64_t old = a[1];
      __atomic_compare_exchange_n((uint64_t*)(uintptr_t)a[0], &old, a[2], 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
      return old;
    }
    case EXT_ATOMIC_FENCE: __atomic_thread_fence(__ATOMIC_SEQ_CST); return 0;
    case EXT_VM_ALLOC: return (uint64_t)(uintptr_t)calloc(1, (size_t)(a[0] ? a[0] : 1));
    case EXT_VM_WRITE: {
      FILE *out = (a[0] == 2) ? stderr : stdout;
      if (a[2] > 0 && a[1]) fwrite((const void*)(uintptr_t)a[1], 1, (size_t)a[2], out);
      return a[2];
    }
    case EXT_VM_IS_WINDOWS:
#ifdef _WIN32
      return 1;
#else
      return 0;
#endif
    case EXT_VM_CPU_COUNT: {
#ifdef _WIN32
      SYSTEM_INFO si;
      GetSystemInfo(&si);
      return (uint64_t)(si.dwNumberOfProcessors > 0 ? si.dwNumberOfProcessors : 1);
#else
      long n = sysconf(_SC_NPROCESSORS_ONLN);
      return (uint64_t)(n > 0 ? n : 1);
#endif
    }
    case EXT_VM_THREAD_SPAWN: {
      VmThreadArg *ta = (VmThreadArg*)malloc(sizeof(VmThreadArg));
      ta->pid = (uint32_t)(a[0] & 0xffffffffULL);
      ta->arg = a[1];
#ifdef _WIN32
      return (uint64_t)(uintptr_t)CreateThread(NULL, (SIZE_T)(16 * 1024 * 1024), vm_thread_trampoline, ta, 0, NULL);
#else
      pthread_t *pt = (pthread_t*)malloc(sizeof(pthread_t));
      pthread_attr_t attr;
      pthread_attr_init(&attr);
      pthread_attr_setstacksize(&attr, 16 * 1024 * 1024);
      if (pthread_create(pt, &attr, vm_thread_trampoline, ta) != 0) {
        pthread_attr_destroy(&attr);
        free(pt);
        free(ta);
        return 0;
      }
      pthread_attr_destroy(&attr);
      return (uint64_t)(uintptr_t)pt;
#endif
    }
    case EXT_VM_THREAD_JOIN: {
#ifdef _WIN32
      HANDLE h = (HANDLE)(uintptr_t)a[0];
      WaitForSingleObject(h, INFINITE);
      CloseHandle(h);
      return 0;
#else
      pthread_t *pt = (pthread_t*)(uintptr_t)a[0];
      if (pt) { pthread_join(*pt, NULL); free(pt); }
      return 0;
#endif
    }
    case EXT_VM_SLEEP_MS:
#ifdef _WIN32
      Sleep((DWORD)a[0]);
#else
      usleep((useconds_t)(a[0] * 1000ULL));
#endif
      return 0;
    case EXT_VM_ATOMIC_WAIT:
      vm_atomic_wait(a[0], a[1]);
      return 0;
    case EXT_VM_ATOMIC_WAKE_ALL:
      vm_atomic_wake_all(a[0]);
      return 0;
    case EXT_VM_NANOS: {
#ifdef _WIN32
      LARGE_INTEGER cnt, freq;
      QueryPerformanceCounter(&cnt);
      QueryPerformanceFrequency(&freq);
      return (uint64_t)(((double)cnt.QuadPart / (double)freq.QuadPart) * 1000000000.0);
#else
      struct timespec ts;
      clock_gettime(CLOCK_MONOTONIC, &ts);
      return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
#endif
    }
#ifdef _WIN32
    case EXT_WIN_GET_STD_HANDLE: return (uint64_t)(uintptr_t)GetStdHandle((DWORD)a[0]);
    case EXT_WIN_WRITE_FILE: return (uint64_t)WriteFile((HANDLE)(uintptr_t)a[0], (LPCVOID)(uintptr_t)a[1], (DWORD)a[2], (LPDWORD)(uintptr_t)a[3], (LPOVERLAPPED)(uintptr_t)a[4]);
    case EXT_WIN_QPC: return (uint64_t)QueryPerformanceCounter((LARGE_INTEGER*)(uintptr_t)a[0]);
    case EXT_WIN_QPF: return (uint64_t)QueryPerformanceFrequency((LARGE_INTEGER*)(uintptr_t)a[0]);
    case EXT_WIN_SLEEP: Sleep((DWORD)a[0]); return 0;
    case EXT_WIN_CLOSE_HANDLE: return (uint64_t)CloseHandle((HANDLE)(uintptr_t)a[0]);
    case EXT_WIN_WAIT_OBJ: return (uint64_t)WaitForSingleObject((HANDLE)(uintptr_t)a[0], (DWORD)a[1]);
    case EXT_WIN_CREATE_THREAD: {
      VmThreadArg *ta = (VmThreadArg*)malloc(sizeof(VmThreadArg));
      ta->pid = (uint32_t)(a[2] & 0xffffffffULL);
      ta->arg = a[3];
      return (uint64_t)(uintptr_t)CreateThread((LPSECURITY_ATTRIBUTES)(uintptr_t)a[0], (SIZE_T)(16 * 1024 * 1024), vm_thread_trampoline, ta, (DWORD)a[4], (LPDWORD)(uintptr_t)a[5]);
    }
#endif
    default:
      fprintf(stderr, "lainvm: unknown extern %s\n", pr->link_name);
      abort();
  }
}

static inline uint64_t fast_load(uint64_t addr, uint8_t tag, uint16_t bits) {
  const void *p = (const void*)(uintptr_t)addr;
  if (tag == 4 || bits == 64) { uint64_t v; memcpy(&v, p, 8); return v; }
  if (bits <= 8) return *(const uint8_t*)p;
  if (bits == 16) { uint16_t v; memcpy(&v, p, 2); return v; }
  if (bits == 32) { uint32_t v; memcpy(&v, p, 4); return v; }
  uint64_t v = 0; memcpy(&v, p, (size_t)ty_bytes(tag, bits)); return v;
}

static inline void fast_store(uint64_t addr, uint64_t val, uint8_t tag, uint16_t bits) {
  void *p = (void*)(uintptr_t)addr;
  if (tag == 4 || bits == 64) { memcpy(p, &val, 8); return; }
  if (bits <= 8) { *(uint8_t*)p = (uint8_t)val; return; }
  if (bits == 16) { uint16_t v = (uint16_t)val; memcpy(p, &v, 2); return; }
  if (bits == 32) { uint32_t v = (uint32_t)val; memcpy(p, &v, 4); return; }
  memcpy(p, &val, (size_t)ty_bytes(tag, bits));
}

typedef uint64_t (*JitFn)(VmCtx *ctx, Module *m, uint64_t *args, uint32_t nargs);

#if (defined(__x86_64__) || defined(_M_X64)) && !defined(LAINVM_PROFILE)
#define LAINVM_HAS_JIT 1

static uint64_t jit_call_extern(Proc *callee, uint64_t *cargs) {
  return call_extern(callee, cargs);
}

static uint64_t jit_call_vm(Module *m, uint32_t pid, uint64_t *cargs, uint32_t argc) {
  if (pid >= m->n_procs) { fprintf(stderr, "lainvm: bad call target %u\n", pid); abort(); }
  Proc *callee = &m->procs[pid];
  if (callee->is_extern) return call_extern(callee, cargs);
  if (callee->jit_fn) return ((JitFn)callee->jit_fn)(get_ctx(), m, cargs, argc);
  return vm_call(m, pid, cargs, NULL, argc, NULL, "jit");
}

static uint64_t jit_alloca_slow(size_t nb) {
  return (uint64_t)(uintptr_t)calloc(1, nb);
}

static void jit_abort(void) {
  fprintf(stderr, "lainvm: jit runtime trap\n");
  abort();
}

typedef struct {
  uint8_t *code;
  size_t pos, cap;
} JitBuf;

typedef struct {
  size_t rel_off;
  uint32_t target;
} JitPatch;

typedef struct {
  uint8_t kind;
  uint32_t res_dst;
  uint64_t label;
  uint32_t loop_pc;
  uint32_t end_pc;
} JitCtrl;

enum {
  XR_RAX = 0, XR_RCX = 1, XR_RDX = 2, XR_RBX = 3, XR_RSP = 4, XR_RBP = 5, XR_RSI = 6, XR_RDI = 7,
  XR_R8 = 8, XR_R9 = 9, XR_R10 = 10, XR_R11 = 11, XR_R12 = 12, XR_R13 = 13, XR_R14 = 14, XR_R15 = 15
};

static inline void j_u8(JitBuf *b, uint8_t v) { if (b->pos < b->cap) b->code[b->pos] = v; b->pos++; }
static inline void j_u32(JitBuf *b, uint32_t v) { if (b->pos + 4 <= b->cap) memcpy(b->code + b->pos, &v, 4); b->pos += 4; }
static inline void j_i32(JitBuf *b, int32_t v) { uint32_t u; memcpy(&u, &v, 4); j_u32(b, u); }
static inline void j_u64(JitBuf *b, uint64_t v) { if (b->pos + 8 <= b->cap) memcpy(b->code + b->pos, &v, 8); b->pos += 8; }

static inline void j_rex(JitBuf *b, int w, int r, int x, int base) {
  uint8_t rex = 0x40 | (w ? 8 : 0) | ((r >> 3) << 2) | ((x >> 3) << 1) | (base >> 3);
  if (rex != 0x40) j_u8(b, rex);
}

static inline void j_mov_rr(JitBuf *b, int dst, int src) {
  j_rex(b, 1, src, 0, dst); j_u8(b, 0x89); j_u8(b, 0xc0 | ((src & 7) << 3) | (dst & 7));
}
static inline void j_mov_r32_r32(JitBuf *b, int dst, int src) {
  j_rex(b, 0, src, 0, dst); j_u8(b, 0x89); j_u8(b, 0xc0 | ((src & 7) << 3) | (dst & 7));
}
static inline void j_mov_r_imm64(JitBuf *b, int dst, uint64_t imm) {
  if (imm == 0) {
    j_rex(b, 0, dst, 0, dst); j_u8(b, 0x31); j_u8(b, 0xc0 | ((dst & 7) << 3) | (dst & 7));
  } else if (imm <= 0x7fffffffULL) {
    j_rex(b, 0, 0, 0, dst); j_u8(b, 0xb8 | (dst & 7)); j_u32(b, (uint32_t)imm);
  } else {
    j_rex(b, 1, 0, 0, dst); j_u8(b, 0xb8 | (dst & 7)); j_u64(b, imm);
  }
}
static inline void j_load_rbp(JitBuf *b, int dst, int32_t disp) {
  j_rex(b, 1, dst, 0, XR_RBP); j_u8(b, 0x8b); j_u8(b, 0x85 | ((dst & 7) << 3)); j_i32(b, disp);
}
static inline void j_store_rbp(JitBuf *b, int32_t disp, int src) {
  j_rex(b, 1, src, 0, XR_RBP); j_u8(b, 0x89); j_u8(b, 0x85 | ((src & 7) << 3)); j_i32(b, disp);
}
static inline void j_lea_rbp(JitBuf *b, int dst, int32_t disp) {
  j_rex(b, 1, dst, 0, XR_RBP); j_u8(b, 0x8d); j_u8(b, 0x85 | ((dst & 7) << 3)); j_i32(b, disp);
}
static inline void j_load_base(JitBuf *b, int dst, int base, int32_t disp) {
  j_rex(b, 1, dst, 0, base); j_u8(b, 0x8b);
  if ((base & 7) == XR_RSP) { j_u8(b, 0x84 | ((dst & 7) << 3)); j_u8(b, 0x24); }
  else { j_u8(b, 0x80 | ((dst & 7) << 3) | (base & 7)); }
  j_i32(b, disp);
}
static inline void j_store_base(JitBuf *b, int base, int32_t disp, int src) {
  j_rex(b, 1, src, 0, base); j_u8(b, 0x89);
  if ((base & 7) == XR_RSP) { j_u8(b, 0x84 | ((src & 7) << 3)); j_u8(b, 0x24); }
  else { j_u8(b, 0x80 | ((src & 7) << 3) | (base & 7)); }
  j_i32(b, disp);
}
static inline void j_alu_rr(JitBuf *b, uint8_t op, int dst, int src) {
  j_rex(b, 1, src, 0, dst); j_u8(b, op); j_u8(b, 0xc0 | ((src & 7) << 3) | (dst & 7));
}
static inline void j_shift_cl(JitBuf *b, uint8_t sub, int dst) {
  j_rex(b, 1, 0, 0, dst); j_u8(b, 0xd3); j_u8(b, 0xc0 | (sub << 3) | (dst & 7));
}
static inline void j_shift_imm(JitBuf *b, uint8_t sub, int dst, uint8_t imm) {
  if (imm == 0) return;
  j_rex(b, 1, 0, 0, dst); j_u8(b, 0xc1); j_u8(b, 0xc0 | (sub << 3) | (dst & 7)); j_u8(b, imm);
}
static inline void j_mask_rax(JitBuf *b, uint16_t bits) {
  if (bits == 0 || bits >= 64) return;
  if (bits == 32) { j_u8(b, 0x89); j_u8(b, 0xc0); }
  else if (bits == 16) { j_u8(b, 0x0f); j_u8(b, 0xb7); j_u8(b, 0xc0); }
  else if (bits == 8) { j_u8(b, 0x0f); j_u8(b, 0xb6); j_u8(b, 0xc0); }
  else if (bits == 1) { j_u8(b, 0x83); j_u8(b, 0xe0); j_u8(b, 0x01); }
  else {
    uint64_t m = (1ULL << bits) - 1ULL;
    j_mov_r_imm64(b, XR_RDX, m);
    j_alu_rr(b, 0x21, XR_RAX, XR_RDX);
  }
}
static inline size_t j_jmp32(JitBuf *b) { j_u8(b, 0xe9); size_t p = b->pos; j_i32(b, 0); return p; }
static inline size_t j_jcc32(JitBuf *b, uint8_t cc) { j_u8(b, 0x0f); j_u8(b, cc); size_t p = b->pos; j_i32(b, 0); return p; }
static inline void j_call_abs(JitBuf *b, void *fn) {
  j_mov_r_imm64(b, XR_RAX, (uint64_t)(uintptr_t)fn);
  j_u8(b, 0xff); j_u8(b, 0xd0);
}

static int jit_proc_eligible(Proc *pr) {
  if (pr->is_extern || pr->has_vec || pr->val_count > 2048 || pr->n_insts > 8192) return 0;
  for (uint32_t pc = 0; pc < pr->n_insts; pc++) {
    Inst *ins = &pr->insts[pc];
    if (ins->ty_tag == 3) return 0;
    if (ins->op == OP_YIELD || ins->op == OP_PARAM ||
        (ins->op >= OP_VEC_SPLAT && ins->op <= OP_VEC_REDUCE)) return 0;
    if ((ins->op == OP_CALL || ins->op == OP_CALL_INDIRECT) && ins->c > 32) return 0;
  }
  return 1;
}

static inline int32_t j_slot(uint32_t reg) { return -(64 + 8 * (int32_t)reg); }
static inline int32_t j_slot_b(uint32_t reg, int32_t bias) { return -(64 + 8 * ((int32_t)reg + bias)); }

static inline void j_load_rax_cached(JitBuf *b, uint32_t reg, int32_t bias, int32_t *rax_slot) {
  int32_t s = (int32_t)reg + bias;
  if (*rax_slot == s) return;
  j_load_rbp(b, XR_RAX, j_slot_b(reg, bias));
  *rax_slot = s;
}

static inline void j_store_rax_cached(JitBuf *b, uint32_t reg, int32_t bias, int32_t *rax_slot) {
  j_store_rbp(b, j_slot_b(reg, bias), XR_RAX);
  *rax_slot = (int32_t)reg + bias;
}

static int jit_proc_inlineable(Proc *pr) {
  if (!pr->jit_ok || pr->is_extern || pr->n_insts == 0 || pr->n_insts > 20 || pr->val_count > 32) return 0;
  for (uint32_t pc = 0; pc < pr->n_insts; pc++) {
    uint8_t op = pr->insts[pc].op;
    if (op == OP_CALL || op == OP_CALL_INDIRECT || op == OP_ALLOCA ||
        op == OP_IF || op == OP_ELSE || op == OP_END_IF ||
        op == OP_LOOP || op == OP_END_LOOP ||
        op == OP_SWITCH || op == OP_CASE || op == OP_DEFAULT || op == OP_END_SWITCH ||
        op == OP_BREAK || op == OP_CONTINUE || op == OP_YIELD || op == OP_PARAM) return 0;
  }
  return 1;
}

static int jit_emit_basic_op(Module *m, JitBuf *jb, Inst *ins, int32_t bias, int32_t *rax_slot) {
  uint8_t op = ins->op;
  switch (op) {
    case OP_CONST:
      j_mov_r_imm64(jb, XR_RAX, ins->imm);
      j_store_rax_cached(jb, ins->dst, bias, rax_slot);
      return 1;
    case OP_SYM_ADDR: {
      uint64_t val = (ins->aux == 1)
        ? (0x1000000000000000ULL | ins->a)
        : (uint64_t)(uintptr_t)(m->datas[ins->a].is_tls ? (g_tls_eff + m->datas[ins->a].tls_off) : m->datas[ins->a].ptr);
      j_mov_r_imm64(jb, XR_RAX, val);
      j_store_rax_cached(jb, ins->dst, bias, rax_slot);
      return 1;
    }
    case OP_ADD: case OP_SUB: case OP_AND: case OP_OR: case OP_XOR: {
      j_load_rax_cached(jb, ins->a, bias, rax_slot);
      j_load_rbp(jb, XR_RCX, j_slot_b(ins->b, bias));
      uint8_t aop = (op == OP_ADD) ? 0x01 : (op == OP_SUB) ? 0x29 : (op == OP_AND) ? 0x21 : (op == OP_OR) ? 0x09 : 0x31;
      j_alu_rr(jb, aop, XR_RAX, XR_RCX);
      if (op == OP_ADD || op == OP_SUB) j_mask_rax(jb, ins->ty_bits);
      j_store_rax_cached(jb, ins->dst, bias, rax_slot);
      return 1;
    }
    case OP_MUL:
      j_load_rax_cached(jb, ins->a, bias, rax_slot);
      j_load_rbp(jb, XR_RCX, j_slot_b(ins->b, bias));
      j_rex(jb, 1, XR_RAX, 0, XR_RCX); j_u8(jb, 0x0f); j_u8(jb, 0xaf); j_u8(jb, 0xc1);
      j_mask_rax(jb, ins->ty_bits);
      j_store_rax_cached(jb, ins->dst, bias, rax_slot);
      return 1;
    case OP_UDIV: case OP_UREM:
      j_load_rax_cached(jb, ins->a, bias, rax_slot);
      j_load_rbp(jb, XR_RCX, j_slot_b(ins->b, bias));
      j_u8(jb, 0x48); j_u8(jb, 0x85); j_u8(jb, 0xc9);
      j_u8(jb, 0x75); j_u8(jb, 0x02);
      j_u8(jb, 0x0f); j_u8(jb, 0x0b);
      j_u8(jb, 0x31); j_u8(jb, 0xd2);
      j_u8(jb, 0x48); j_u8(jb, 0xf7); j_u8(jb, 0xf1);
      if (op == OP_UREM) j_mov_rr(jb, XR_RAX, XR_RDX);
      j_mask_rax(jb, ins->ty_bits);
      j_store_rax_cached(jb, ins->dst, bias, rax_slot);
      return 1;
    case OP_SDIV: case OP_SREM:
      j_load_rax_cached(jb, ins->a, bias, rax_slot);
      j_load_rbp(jb, XR_RCX, j_slot_b(ins->b, bias));
      if (ins->ty_bits > 0 && ins->ty_bits < 64) {
        uint8_t sh = (uint8_t)(64 - ins->ty_bits);
        j_shift_imm(jb, 4, XR_RAX, sh); j_shift_imm(jb, 7, XR_RAX, sh);
        j_shift_imm(jb, 4, XR_RCX, sh); j_shift_imm(jb, 7, XR_RCX, sh);
      }
      j_u8(jb, 0x48); j_u8(jb, 0x85); j_u8(jb, 0xc9);
      j_u8(jb, 0x75); j_u8(jb, 0x02);
      j_u8(jb, 0x0f); j_u8(jb, 0x0b);
      j_u8(jb, 0x48); j_u8(jb, 0x99);
      j_u8(jb, 0x48); j_u8(jb, 0xf7); j_u8(jb, 0xf9);
      if (op == OP_SREM) j_mov_rr(jb, XR_RAX, XR_RDX);
      j_mask_rax(jb, ins->ty_bits);
      j_store_rax_cached(jb, ins->dst, bias, rax_slot);
      return 1;
    case OP_SHL: case OP_LSHR: case OP_ASHR:
      j_load_rax_cached(jb, ins->a, bias, rax_slot);
      if (op == OP_LSHR) j_mask_rax(jb, ins->ty_bits);
      else if (op == OP_ASHR && ins->ty_bits > 0 && ins->ty_bits < 64) {
        uint8_t sh = (uint8_t)(64 - ins->ty_bits);
        j_shift_imm(jb, 4, XR_RAX, sh); j_shift_imm(jb, 7, XR_RAX, sh);
      }
      j_load_rbp(jb, XR_RCX, j_slot_b(ins->b, bias));
      j_shift_cl(jb, (op == OP_SHL) ? 4 : (op == OP_LSHR) ? 5 : 7, XR_RAX);
      if (op == OP_SHL || op == OP_ASHR) j_mask_rax(jb, ins->ty_bits);
      j_store_rax_cached(jb, ins->dst, bias, rax_slot);
      return 1;
    case OP_EQ: case OP_NE: case OP_ULT: case OP_ULE: case OP_UGT: case OP_UGE:
    case OP_SLT: case OP_SLE: case OP_SGT: case OP_SGE: {
      j_load_rax_cached(jb, ins->a, bias, rax_slot);
      j_load_rbp(jb, XR_RCX, j_slot_b(ins->b, bias));
      j_alu_rr(jb, 0x39, XR_RAX, XR_RCX);
      static const uint8_t cc_tbl[10] = { 0x94, 0x95, 0x92, 0x96, 0x97, 0x93, 0x9c, 0x9e, 0x9f, 0x9d };
      j_u8(jb, 0x0f); j_u8(jb, cc_tbl[op - OP_EQ]); j_u8(jb, 0xc0);
      j_u8(jb, 0x0f); j_u8(jb, 0xb6); j_u8(jb, 0xc0);
      j_store_rax_cached(jb, ins->dst, bias, rax_slot);
      return 1;
    }
    case OP_BITCAST:
      j_load_rax_cached(jb, ins->a, bias, rax_slot);
      j_store_rax_cached(jb, ins->dst, bias, rax_slot);
      return 1;
    case OP_ZEXT: case OP_TRUNC:
      j_load_rax_cached(jb, ins->a, bias, rax_slot);
      j_mask_rax(jb, ins->ty_bits);
      j_store_rax_cached(jb, ins->dst, bias, rax_slot);
      return 1;
    case OP_SEXT:
      j_load_rax_cached(jb, ins->a, bias, rax_slot);
      if (ins->imm > 0 && ins->imm < 64) {
        uint8_t sh = (uint8_t)(64 - ins->imm);
        j_shift_imm(jb, 4, XR_RAX, sh); j_shift_imm(jb, 7, XR_RAX, sh);
      }
      j_mask_rax(jb, ins->ty_bits);
      j_store_rax_cached(jb, ins->dst, bias, rax_slot);
      return 1;
    case OP_CTZ:
      j_load_rax_cached(jb, ins->a, bias, rax_slot);
      j_mov_r_imm64(jb, XR_RCX, 64);
      j_u8(jb, 0x48); j_u8(jb, 0x0f); j_u8(jb, 0xbc); j_u8(jb, 0xc0);
      j_u8(jb, 0x48); j_u8(jb, 0x0f); j_u8(jb, 0x44); j_u8(jb, 0xc1);
      j_store_rax_cached(jb, ins->dst, bias, rax_slot);
      return 1;
    case OP_LEA:
      j_load_rax_cached(jb, ins->a, bias, rax_slot);
      if (ins->imm != 0) {
        j_mov_r_imm64(jb, XR_RDX, ins->imm);
        j_alu_rr(jb, 0x01, XR_RAX, XR_RDX);
      }
      if (ins->b != 0 && ins->c != 0) {
        j_load_rbp(jb, XR_RCX, j_slot_b(ins->b, bias));
        if (ins->c != 1) {
          j_mov_r_imm64(jb, XR_RDX, (uint64_t)ins->c);
          j_rex(jb, 1, XR_RCX, 0, XR_RDX); j_u8(jb, 0x0f); j_u8(jb, 0xaf); j_u8(jb, 0xca);
        }
        j_alu_rr(jb, 0x01, XR_RAX, XR_RCX);
      }
      j_store_rax_cached(jb, ins->dst, bias, rax_slot);
      return 1;
    case OP_LOAD:
      if (*rax_slot == (int32_t)ins->a + bias) j_mov_rr(jb, XR_RCX, XR_RAX);
      else j_load_rbp(jb, XR_RCX, j_slot_b(ins->a, bias));
      if (ins->ty_tag == 4 || ins->ty_bits == 64) {
        j_u8(jb, 0x48); j_u8(jb, 0x8b); j_u8(jb, 0x01);
      } else if (ins->ty_bits <= 8) {
        j_u8(jb, 0x0f); j_u8(jb, 0xb6); j_u8(jb, 0x01);
      } else if (ins->ty_bits == 16) {
        j_u8(jb, 0x0f); j_u8(jb, 0xb7); j_u8(jb, 0x01);
      } else if (ins->ty_bits == 32) {
        j_u8(jb, 0x8b); j_u8(jb, 0x01);
      } else {
        j_u8(jb, 0x48); j_u8(jb, 0x8b); j_u8(jb, 0x01);
        j_mask_rax(jb, ins->ty_bits);
      }
      j_store_rax_cached(jb, ins->dst, bias, rax_slot);
      return 1;
    case OP_STORE:
      j_load_rax_cached(jb, ins->a, bias, rax_slot);
      j_load_rbp(jb, XR_RCX, j_slot_b(ins->b, bias));
      if (ins->ty_tag == 4 || ins->ty_bits == 64) {
        j_u8(jb, 0x48); j_u8(jb, 0x89); j_u8(jb, 0x01);
      } else if (ins->ty_bits <= 8) {
        j_u8(jb, 0x88); j_u8(jb, 0x01);
      } else if (ins->ty_bits == 16) {
        j_u8(jb, 0x66); j_u8(jb, 0x89); j_u8(jb, 0x01);
      } else if (ins->ty_bits == 32) {
        j_u8(jb, 0x89); j_u8(jb, 0x01);
      } else {
        j_u8(jb, 0x48); j_u8(jb, 0x89); j_u8(jb, 0x01);
      }
      return 1;
    case OP_ASSUME:
      j_load_rax_cached(jb, ins->a, bias, rax_slot);
      j_u8(jb, 0x48); j_u8(jb, 0x85); j_u8(jb, 0xc0);
      j_u8(jb, 0x75); j_u8(jb, 0x02);
      j_u8(jb, 0x0f); j_u8(jb, 0x0b);
      return 1;
    case OP_UNREACHABLE: case OP_TRAP:
      *rax_slot = -1;
      j_call_abs(jb, (void*)jit_abort);
      return 1;
    default:
      return 0;
  }
}

static void jit_compile_proc(Module *m, uint32_t pid, JitBuf *jb, JitPatch *cpatch, uint32_t *ncpatch, uint32_t max_cpatch) {
  Proc *pr = &m->procs[pid];
  if (!pr->jit_ok) return;
  while (jb->pos & 15) j_u8(jb, 0xcc);
  size_t fn_start = jb->pos;

  uint32_t max_cargs = 0;
  int has_alloca = 0;
  int has_inline = 0;
  for (uint32_t pc = 0; pc < pr->n_insts; pc++) {
    Inst *ins = &pr->insts[pc];
    if ((ins->op == OP_CALL || ins->op == OP_CALL_INDIRECT) && ins->c > max_cargs) max_cargs = ins->c;
    if (ins->op == OP_ALLOCA) has_alloca = 1;
    if (ins->op == OP_CALL && jit_proc_inlineable(&m->procs[ins->a])) has_inline = 1;
  }
  uint32_t vc = pr->val_count + 1;
  uint32_t total_vc = vc + (has_inline ? 33u : 0u);
  uint32_t stack_bytes = 56 + 8 * total_vc + 8 * max_cargs + 48;
  uint32_t frame_sz = (stack_bytes + 15u) & ~15u;
  frame_sz += 8u;
  int32_t cargs_base = -(64 + 8 * (int32_t)total_vc + 8 * (int32_t)max_cargs);
  int32_t inl_bias = (int32_t)vc;

  j_u8(jb, 0x55);
  j_mov_rr(jb, XR_RBP, XR_RSP);
  j_u8(jb, 0x53);
  j_u8(jb, 0x41); j_u8(jb, 0x54);
  j_u8(jb, 0x41); j_u8(jb, 0x55);
  j_u8(jb, 0x41); j_u8(jb, 0x56);
  j_u8(jb, 0x41); j_u8(jb, 0x57);
  j_u8(jb, 0x57);
  j_u8(jb, 0x56);
  j_u8(jb, 0x48); j_u8(jb, 0x81); j_u8(jb, 0xec); j_u32(jb, frame_sz);

#ifdef _WIN32
  j_mov_rr(jb, XR_RBX, XR_RCX);
  j_mov_rr(jb, XR_R12, XR_RDX);
  j_mov_rr(jb, XR_R14, XR_R8);
  j_mov_r32_r32(jb, XR_R15, XR_R9);
#else
  j_mov_rr(jb, XR_RBX, XR_RDI);
  j_mov_rr(jb, XR_R12, XR_RSI);
  j_mov_rr(jb, XR_R14, XR_RDX);
  j_mov_r32_r32(jb, XR_R15, XR_RCX);
#endif
  if (has_alloca) j_load_base(jb, XR_R13, XR_RBX, (int32_t)offsetof(VmCtx, alloca_top));

  if (pr->n_params > 0 && vc > 1) {
    if (pr->n_params <= 6 && pr->n_params < vc) {
      for (uint32_t k = 0; k < pr->n_params; k++) {
        j_load_base(jb, XR_RAX, XR_R14, 8 * (int32_t)k);
        j_store_rbp(jb, j_slot(k + 1), XR_RAX);
      }
    } else {
      j_mov_r_imm64(jb, XR_RCX, vc - 1);
      j_rex(jb, 0, XR_RCX, 0, XR_R15); j_u8(jb, 0x39); j_u8(jb, 0xc0 | ((XR_RCX & 7) << 3) | (XR_R15 & 7));
      j_u8(jb, 0x77); j_u8(jb, 0x03);
      j_mov_r32_r32(jb, XR_RCX, XR_R15);
      j_u8(jb, 0x85); j_u8(jb, 0xc9);
      size_t jz_p = j_jcc32(jb, 0x84);
      j_mov_r_imm64(jb, XR_RAX, 0);
      size_t p_loop = jb->pos;
      j_u8(jb, 0x49); j_u8(jb, 0x8b); j_u8(jb, 0x14); j_u8(jb, 0xc6);
      j_mov_rr(jb, XR_R8, XR_RAX);
      j_u8(jb, 0x49); j_u8(jb, 0xf7); j_u8(jb, 0xd8);
      j_u8(jb, 0x4a); j_u8(jb, 0x89); j_u8(jb, 0x94); j_u8(jb, 0xc5); j_i32(jb, -72);
      j_u8(jb, 0x48); j_u8(jb, 0xff); j_u8(jb, 0xc0);
      j_alu_rr(jb, 0x39, XR_RAX, XR_RCX);
      j_u8(jb, 0x72); j_u8(jb, (uint8_t)(int8_t)((intptr_t)p_loop - (intptr_t)(jb->pos + 1)));
      int32_t skip_rel = (int32_t)(jb->pos - (jz_p + 4));
      memcpy(jb->code + jz_p, &skip_rel, 4);
    }
  }

  size_t *pc_off = (size_t*)malloc(sizeof(size_t) * (pr->n_insts + 2));
  JitPatch *jpatch = (JitPatch*)malloc(sizeof(JitPatch) * (pr->n_insts * 4 + 32));
  uint32_t njpatch = 0;
  JitPatch *rpatch = (JitPatch*)malloc(sizeof(JitPatch) * (pr->n_insts + 16));
  uint32_t nrpatch = 0;
  JitCtrl cstk[256];
  int csp = 0;
  int32_t rax_slot = -1;

  for (uint32_t pc = 0; pc < pr->n_insts; pc++) {
    pc_off[pc] = jb->pos;
    Inst *ins = &pr->insts[pc];
    uint8_t op = ins->op;
    if (jit_emit_basic_op(m, jb, ins, 0, &rax_slot)) continue;
    rax_slot = -1;
    switch (op) {
      case OP_ALLOCA: {
        size_t nb = (size_t)(ins->imm * ty_bytes(ins->ty_tag, ins->ty_bits));
        if (nb == 0) nb = 8;
        size_t al = (nb + 15) & ~(size_t)15;
        j_load_base(jb, XR_RAX, XR_RBX, (int32_t)offsetof(VmCtx, alloca_top));
        j_mov_r_imm64(jb, XR_RDX, (uint64_t)al);
        j_alu_rr(jb, 0x01, XR_RDX, XR_RAX);
        j_mov_r_imm64(jb, XR_RCX, ALLOCA_STK_CAP);
        j_alu_rr(jb, 0x39, XR_RDX, XR_RCX);
        size_t ja_slow = j_jcc32(jb, 0x87);
        j_store_base(jb, XR_RBX, (int32_t)offsetof(VmCtx, alloca_top), XR_RDX);
        j_load_base(jb, XR_RCX, XR_RBX, (int32_t)offsetof(VmCtx, alloca));
        j_alu_rr(jb, 0x01, XR_RAX, XR_RCX);
        if (nb <= 64) {
          j_u8(jb, 0x31); j_u8(jb, 0xc9);
          for (size_t off = 0; off < nb; off += 8) {
            j_store_base(jb, XR_RAX, (int32_t)off, XR_RCX);
          }
        } else {
          j_store_rbp(jb, j_slot(ins->dst), XR_RAX);
#ifdef _WIN32
          j_mov_rr(jb, XR_RCX, XR_RAX);
          j_u8(jb, 0x31); j_u8(jb, 0xd2);
          j_mov_r_imm64(jb, XR_R8, (uint64_t)nb);
#else
          j_mov_rr(jb, XR_RDI, XR_RAX);
          j_u8(jb, 0x31); j_u8(jb, 0xf6);
          j_mov_r_imm64(jb, XR_RDX, (uint64_t)nb);
#endif
          j_call_abs(jb, (void*)memset);
          j_load_rbp(jb, XR_RAX, j_slot(ins->dst));
        }
        size_t jmp_done = j_jmp32(jb);
        int32_t slow_rel = (int32_t)(jb->pos - (ja_slow + 4));
        memcpy(jb->code + ja_slow, &slow_rel, 4);
#ifdef _WIN32
        j_mov_r_imm64(jb, XR_RCX, (uint64_t)nb);
#else
        j_mov_r_imm64(jb, XR_RDI, (uint64_t)nb);
#endif
        j_call_abs(jb, (void*)jit_alloca_slow);
        int32_t done_rel = (int32_t)(jb->pos - (jmp_done + 4));
        memcpy(jb->code + jmp_done, &done_rel, 4);
        j_store_rax_cached(jb, ins->dst, 0, &rax_slot);
        break;
      }
      case OP_CALL: {
        Proc *callee = &m->procs[ins->a];
        if (jit_proc_inlineable(callee)) {
          for (uint32_t k = 0; k < ins->c; k++) {
            j_load_rbp(jb, XR_RAX, j_slot(pr->call_args[ins->b + k]));
            j_store_rbp(jb, j_slot_b(k + 1, inl_bias), XR_RAX);
          }
          int32_t inl_rax = -1;
          for (uint32_t ipc = 0; ipc < callee->n_insts; ipc++) {
            Inst *ci = &callee->insts[ipc];
            if (ci->op == OP_RETURN) {
              if (ci->a) j_load_rax_cached(jb, ci->a, inl_bias, &inl_rax);
              else { j_u8(jb, 0x31); j_u8(jb, 0xc0); }
              if (ins->dst) j_store_rax_cached(jb, ins->dst, 0, &rax_slot);
              break;
            }
            jit_emit_basic_op(m, jb, ci, inl_bias, &inl_rax);
          }
          break;
        }
        for (uint32_t k = 0; k < ins->c; k++) {
          j_load_rbp(jb, XR_RAX, j_slot(pr->call_args[ins->b + k]));
          j_store_rbp(jb, cargs_base + 8 * (int32_t)k, XR_RAX);
        }
        if (callee->is_extern) {
#ifdef _WIN32
          j_mov_r_imm64(jb, XR_RCX, (uint64_t)(uintptr_t)callee);
          j_lea_rbp(jb, XR_RDX, cargs_base);
#else
          j_mov_r_imm64(jb, XR_RDI, (uint64_t)(uintptr_t)callee);
          j_lea_rbp(jb, XR_RSI, cargs_base);
#endif
          j_call_abs(jb, (void*)jit_call_extern);
        } else if (callee->jit_ok && *ncpatch < max_cpatch) {
#ifdef _WIN32
          j_mov_rr(jb, XR_RCX, XR_RBX);
          j_mov_rr(jb, XR_RDX, XR_R12);
          j_lea_rbp(jb, XR_R8, cargs_base);
          j_mov_r_imm64(jb, XR_R9, ins->c);
#else
          j_mov_rr(jb, XR_RDI, XR_RBX);
          j_mov_rr(jb, XR_RSI, XR_R12);
          j_lea_rbp(jb, XR_RDX, cargs_base);
          j_mov_r_imm64(jb, XR_RCX, ins->c);
#endif
          j_u8(jb, 0xe8);
          cpatch[*ncpatch].rel_off = jb->pos;
          cpatch[*ncpatch].target = ins->a;
          (*ncpatch)++;
          j_i32(jb, 0);
        } else {
#ifdef _WIN32
          j_mov_rr(jb, XR_RCX, XR_R12);
          j_mov_r_imm64(jb, XR_RDX, ins->a);
          j_lea_rbp(jb, XR_R8, cargs_base);
          j_mov_r_imm64(jb, XR_R9, ins->c);
#else
          j_mov_rr(jb, XR_RDI, XR_R12);
          j_mov_r_imm64(jb, XR_RSI, ins->a);
          j_lea_rbp(jb, XR_RDX, cargs_base);
          j_mov_r_imm64(jb, XR_RCX, ins->c);
#endif
          j_call_abs(jb, (void*)jit_call_vm);
        }
        if (ins->dst) j_store_rax_cached(jb, ins->dst, 0, &rax_slot);
        break;
      }
      case OP_CALL_INDIRECT: {
        for (uint32_t k = 0; k < ins->c; k++) {
          j_load_rbp(jb, XR_RAX, j_slot(pr->call_args[ins->b + k]));
          j_store_rbp(jb, cargs_base + 8 * (int32_t)k, XR_RAX);
        }
        j_load_rbp(jb, XR_RAX, j_slot(ins->a));
        j_u8(jb, 0x89); j_u8(jb, 0xc0); /* mov eax, eax (mask low 32 bits) */
#ifdef _WIN32
        j_mov_rr(jb, XR_RCX, XR_R12);
        j_mov_rr(jb, XR_RDX, XR_RAX);
        j_lea_rbp(jb, XR_R8, cargs_base);
        j_mov_r_imm64(jb, XR_R9, ins->c);
#else
        j_mov_rr(jb, XR_RDI, XR_R12);
        j_mov_rr(jb, XR_RSI, XR_RAX);
        j_lea_rbp(jb, XR_RDX, cargs_base);
        j_mov_r_imm64(jb, XR_RCX, ins->c);
#endif
        j_call_abs(jb, (void*)jit_call_vm);
        if (ins->dst) j_store_rbp(jb, j_slot(ins->dst), XR_RAX);
        break;
      }
      case OP_IF: {
        uint32_t j = (uint32_t)pr->jump[pc];
        uint32_t end_pc = (pr->insts[j].op == OP_ELSE) ? (uint32_t)pr->jump[j] : j;
        uint32_t false_pc = (pr->insts[j].op == OP_ELSE && (j + 1) < end_pc) ? (j + 1) : (end_pc + 1);
        j_load_rbp(jb, XR_RAX, j_slot(ins->a));
        j_u8(jb, 0xa8); j_u8(jb, 0x01); /* test al, 1 */
        size_t jz = j_jcc32(jb, 0x84);
        jpatch[njpatch++] = (JitPatch){ jz, false_pc };
        break;
      }
      case OP_ELSE: {
        uint32_t end_pc = (uint32_t)pr->jump[pc];
        size_t jp = j_jmp32(jb);
        jpatch[njpatch++] = (JitPatch){ jp, end_pc + 1 };
        break;
      }
      case OP_END_IF:
        break;
      case OP_LOOP:
        cstk[csp++] = (JitCtrl){ 1, ins->dst, ins->a, pc, (uint32_t)pr->jump[pc] };
        break;
      case OP_END_LOOP:
        if (csp > 0) csp--;
        break;
      case OP_SWITCH: {
        uint32_t end_pc = (uint32_t)pr->jump[pc];
        cstk[csp++] = (JitCtrl){ 2, ins->dst, 0, pc, end_pc };
        j_load_rbp(jb, XR_RAX, j_slot(ins->a));
        int32_t cur = pr->next_case[pc];
        uint32_t def_pc = end_pc + 1;
        while (cur >= 0) {
          uint8_t sop = pr->insts[cur].op;
          if (sop == OP_CASE) {
            j_mov_r_imm64(jb, XR_RCX, pr->insts[cur].imm);
            j_alu_rr(jb, 0x39, XR_RAX, XR_RCX);
            size_t je = j_jcc32(jb, 0x84);
            jpatch[njpatch++] = (JitPatch){ je, (uint32_t)cur + 1 };
          } else if (sop == OP_DEFAULT) {
            def_pc = (uint32_t)cur + 1;
          }
          cur = pr->next_case[cur];
        }
        size_t jd = j_jmp32(jb);
        jpatch[njpatch++] = (JitPatch){ jd, def_pc };
        break;
      }
      case OP_CASE: case OP_DEFAULT: {
        uint32_t end_pc = (csp > 0) ? cstk[csp - 1].end_pc : pc;
        size_t jp = j_jmp32(jb);
        jpatch[njpatch++] = (JitPatch){ jp, end_pc + 1 };
        break;
      }
      case OP_END_SWITCH:
        if (csp > 0) csp--;
        break;
      case OP_BREAK: {
        int k = csp - 1;
        while (k >= 0 && !(cstk[k].kind == 1 && cstk[k].label == ins->a)) k--;
        if (k >= 0) {
          if (cstk[k].res_dst && ins->b) {
            j_load_rbp(jb, XR_RAX, j_slot(ins->b));
            j_store_rbp(jb, j_slot(cstk[k].res_dst), XR_RAX);
          }
          size_t jp = j_jmp32(jb);
          jpatch[njpatch++] = (JitPatch){ jp, cstk[k].end_pc + 1 };
        }
        break;
      }
      case OP_CONTINUE: {
        int k = csp - 1;
        while (k >= 0 && !(cstk[k].kind == 1 && cstk[k].label == ins->a)) k--;
        if (k >= 0) {
          size_t jp = j_jmp32(jb);
          jpatch[njpatch++] = (JitPatch){ jp, cstk[k].loop_pc + 1 };
        }
        break;
      }
      case OP_ASSUME:
        j_load_rbp(jb, XR_RAX, j_slot(ins->a));
        j_u8(jb, 0x48); j_u8(jb, 0x85); j_u8(jb, 0xc0);
        j_u8(jb, 0x75); j_u8(jb, 0x02);
        j_u8(jb, 0x0f); j_u8(jb, 0x0b);
        break;
      case OP_UNREACHABLE: case OP_TRAP:
        j_call_abs(jb, (void*)jit_abort);
        break;
      case OP_RETURN:
        if (ins->a) j_load_rbp(jb, XR_RAX, j_slot(ins->a));
        else { j_u8(jb, 0x31); j_u8(jb, 0xc0); }
        rpatch[nrpatch++].rel_off = j_jmp32(jb);
        break;
      default:
        free(pc_off); free(jpatch); free(rpatch);
        return;
    }
  }
  pc_off[pr->n_insts] = jb->pos;
  j_u8(jb, 0x31); j_u8(jb, 0xc0); /* default fallthrough ret 0 */
  size_t epi = jb->pos;
  if (has_alloca) j_store_base(jb, XR_RBX, (int32_t)offsetof(VmCtx, alloca_top), XR_R13);
  /* lea rsp, [rbp - 56] */
  j_lea_rbp(jb, XR_RSP, -56);
  j_u8(jb, 0x5e); /* pop rsi */
  j_u8(jb, 0x5f); /* pop rdi */
  j_u8(jb, 0x41); j_u8(jb, 0x5f); /* pop r15 */
  j_u8(jb, 0x41); j_u8(jb, 0x5e); /* pop r14 */
  j_u8(jb, 0x41); j_u8(jb, 0x5d); /* pop r13 */
  j_u8(jb, 0x41); j_u8(jb, 0x5c); /* pop r12 */
  j_u8(jb, 0x5b); /* pop rbx */
  j_u8(jb, 0x5d); /* pop rbp */
  j_u8(jb, 0xc3); /* ret */

  if (jb->pos <= jb->cap) {
    for (uint32_t i = 0; i < njpatch; i++) {
      uint32_t tpc = jpatch[i].target;
      size_t toff = (tpc <= pr->n_insts) ? pc_off[tpc] : epi;
      int32_t rel = (int32_t)((int64_t)toff - (int64_t)(jpatch[i].rel_off + 4));
      memcpy(jb->code + jpatch[i].rel_off, &rel, 4);
    }
    for (uint32_t i = 0; i < nrpatch; i++) {
      int32_t rel = (int32_t)((int64_t)epi - (int64_t)(rpatch[i].rel_off + 4));
      memcpy(jb->code + rpatch[i].rel_off, &rel, 4);
    }
    pr->jit_fn = (void*)(jb->code + fn_start);
  }
  free(pc_off); free(jpatch); free(rpatch);
}

#ifdef _WIN32
static Module *g_jit_mod = NULL;
static LONG WINAPI jit_veh(EXCEPTION_POINTERS *ep) {
  if (ep->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && g_jit_mod) {
    uintptr_t rip = (uintptr_t)ep->ContextRecord->Rip;
    int32_t best = -1;
    uintptr_t best_fn = 0;
    for (uint32_t i = 0; i < g_jit_mod->n_procs; i++) {
      uintptr_t fn = (uintptr_t)g_jit_mod->procs[i].jit_fn;
      if (fn && fn <= rip && fn > best_fn) { best = (int32_t)i; best_fn = fn; }
    }
    if (best >= 0) {
      uint8_t *ip = (uint8_t*)rip;
      fprintf(stderr, "JIT FAULT in proc #%d (%s) +0x%llx addr=0x%llx rax=0x%llx rcx=0x%llx rbx=0x%llx rbp=0x%llx r14=0x%llx bytes=%02x %02x %02x %02x\n",
              best, g_jit_mod->procs[best].name, (unsigned long long)(rip - best_fn),
              (unsigned long long)ep->ExceptionRecord->ExceptionInformation[1],
              (unsigned long long)ep->ContextRecord->Rax,
              (unsigned long long)ep->ContextRecord->Rcx,
              (unsigned long long)ep->ContextRecord->Rbx,
              (unsigned long long)ep->ContextRecord->Rbp,
              (unsigned long long)ep->ContextRecord->R14,
              ip[0], ip[1], ip[2], ip[3]);
    }
  }
  return EXCEPTION_CONTINUE_SEARCH;
}
#endif

static void jit_compile_module(Module *m) {
  size_t cap = 32u << 20;
#ifdef _WIN32
  g_jit_mod = m;
  AddVectoredExceptionHandler(1, jit_veh);
  uint8_t *mem = (uint8_t*)VirtualAlloc(NULL, cap, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
#else
  uint8_t *mem = (uint8_t*)mmap(NULL, cap, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (mem == (uint8_t*)-1) mem = NULL;
#endif
  if (!mem) return;
  JitBuf jb = { mem, 0, cap };
  uint32_t max_cp = 1u << 18;
  JitPatch *cpatch = (JitPatch*)malloc(sizeof(JitPatch) * max_cp);
  uint32_t ncp = 0;
  for (uint32_t i = 0; i < m->n_procs; i++) {
    m->procs[i].jit_ok = (uint8_t)jit_proc_eligible(&m->procs[i]);
  }
  for (uint32_t i = 0; i < m->n_procs; i++) {
    jit_compile_proc(m, i, &jb, cpatch, &ncp, max_cp);
    if (jb.pos + 65536 > jb.cap) break;
  }
  for (uint32_t i = 0; i < ncp; i++) {
    Proc *tp = &m->procs[cpatch[i].target];
    if (tp->jit_fn && cpatch[i].rel_off + 4 <= jb.cap) {
      int32_t rel = (int32_t)((uint8_t*)tp->jit_fn - (jb.code + cpatch[i].rel_off + 4));
      memcpy(jb.code + cpatch[i].rel_off, &rel, 4);
    }
  }
  free(cpatch);
}
#endif

static uint64_t vm_call(Module *m, uint32_t pid, uint64_t *args, Vec128 *vargs, uint32_t nargs, Vec128 *vret, const char *caller) {
  (void)caller;
  Proc *pr = &m->procs[pid];
#ifdef LAINVM_PROFILE
  pr->prof_calls++;
  if (pr->is_extern) { prof_exts[pr->ext_id]++; return call_extern(pr, args); }
#else
  if (pr->is_extern) return call_extern(pr, args);
#endif
#ifdef LAINVM_HAS_JIT
  if (pr->jit_fn) return ((JitFn)pr->jit_fn)(get_ctx(), m, args, nargs);
#endif
  VmCtx *ctx = get_ctx();
  uint32_t vc = pr->val_count + 1;
  uint32_t saved_val_top = ctx->val_top;
  uint32_t saved_vec_top = ctx->vec_top;
  size_t saved_alloca = ctx->alloca_top;
  int base_csp = ctx->csp;

  uint64_t *vals = (saved_val_top + vc <= VAL_STK_CAP)
    ? (ctx->val_top += vc, ctx->vals + saved_val_top)
    : (uint64_t*)malloc(sizeof(uint64_t) * vc);
  memset(vals, 0, sizeof(uint64_t) * vc);

  Vec128 *vecs = NULL;
  if (pr->has_vec) {
    vecs = (saved_vec_top + vc <= VEC_STK_CAP)
      ? (ctx->vec_top += vc, ctx->vecs + saved_vec_top)
      : (Vec128*)malloc(sizeof(Vec128) * vc);
    memset(vecs, 0, sizeof(Vec128) * vc);
    for (uint32_t i = 0; i < nargs && (i + 1) < vc; i++) {
      vals[i + 1] = args[i];
      if (vargs) vecs[i + 1] = vargs[i];
    }
  } else {
    for (uint32_t i = 0; i < nargs && (i + 1) < vc; i++) vals[i + 1] = args[i];
  }

  uint8_t *allocs[128];
  uint32_t nalloc = 0;
  CtrlFrame *cstk = ctx->cstk;
  Inst *insts = pr->insts;
  uint32_t pc = 0;
  uint64_t ret_val = 0;

#if defined(__GNUC__) || defined(__clang__)
  static const void *disp[96] = {
    [OP_CONST] = &&L_CONST, [OP_SYM_ADDR] = &&L_SYM_ADDR, [OP_PARAM] = &&L_BAD,
    [OP_ADD] = &&L_ADD, [OP_SUB] = &&L_SUB, [OP_MUL] = &&L_MUL,
    [OP_UDIV] = &&L_UDIV, [OP_SDIV] = &&L_SDIV, [OP_UREM] = &&L_UREM, [OP_SREM] = &&L_SREM,
    [OP_AND] = &&L_AND, [OP_OR] = &&L_OR, [OP_XOR] = &&L_XOR,
    [OP_SHL] = &&L_SHL, [OP_LSHR] = &&L_LSHR, [OP_ASHR] = &&L_ASHR,
    [OP_EQ] = &&L_EQ, [OP_NE] = &&L_NE,
    [OP_ULT] = &&L_ULT, [OP_ULE] = &&L_ULE, [OP_UGT] = &&L_UGT, [OP_UGE] = &&L_UGE,
    [OP_SLT] = &&L_SLT, [OP_SLE] = &&L_SLE, [OP_SGT] = &&L_SGT, [OP_SGE] = &&L_SGE,
    [OP_BITCAST] = &&L_BITCAST, [OP_ZEXT] = &&L_ZEXT, [OP_SEXT] = &&L_SEXT, [OP_TRUNC] = &&L_TRUNC, [OP_CTZ] = &&L_CTZ,
    [OP_ALLOCA] = &&L_ALLOCA, [OP_LEA] = &&L_LEA, [OP_LOAD] = &&L_LOAD, [OP_STORE] = &&L_STORE,
    [OP_CALL] = &&L_CALL, [OP_CALL_INDIRECT] = &&L_CALL_INDIRECT,
    [OP_IF] = &&L_IF, [OP_ELSE] = &&L_ELSE, [OP_END_IF] = &&L_END_IF,
    [OP_LOOP] = &&L_LOOP, [OP_END_LOOP] = &&L_END_LOOP,
    [OP_SWITCH] = &&L_SWITCH, [OP_CASE] = &&L_CASE, [OP_DEFAULT] = &&L_CASE, [OP_END_SWITCH] = &&L_END_SWITCH,
    [OP_YIELD] = &&L_YIELD, [OP_BREAK] = &&L_BREAK, [OP_CONTINUE] = &&L_CONTINUE, [OP_RETURN] = &&L_RETURN,
    [OP_UNREACHABLE] = &&L_TRAP, [OP_ASSUME] = &&L_ASSUME, [OP_TRAP] = &&L_TRAP,
    [OP_VEC_SPLAT] = &&L_VEC_SPLAT, [OP_VEC_LOAD] = &&L_VEC_LOAD, [OP_VEC_STORE] = &&L_VEC_STORE,
    [OP_VEC_EXTRACT] = &&L_VEC_NOP, [OP_VEC_INSERT] = &&L_VEC_NOP, [OP_VEC_ADD] = &&L_VEC_NOP,
    [OP_VEC_SUB] = &&L_VEC_NOP, [OP_VEC_MUL] = &&L_VEC_NOP, [OP_VEC_DIV] = &&L_VEC_NOP,
    [OP_VEC_FMA] = &&L_VEC_NOP, [OP_VEC_BIT] = &&L_VEC_BIT, [OP_VEC_CMP] = &&L_VEC_CMP,
    [OP_VEC_SELECT] = &&L_VEC_NOP, [OP_VEC_REDUCE] = &&L_VEC_NOP
  };
  Inst *ins = &insts[0];
#ifdef LAINVM_PROFILE
  #define NEXT() do { pc++; ins++; prof_ops[ins->op]++; pr->prof_insts++; const void *lbl = disp[ins->op]; if (!lbl) goto L_BAD; goto *lbl; } while (0)
  #define JUMP() do { ins = &insts[pc]; prof_ops[ins->op]++; pr->prof_insts++; const void *lbl = disp[ins->op]; if (!lbl) goto L_BAD; goto *lbl; } while (0)
#else
  #define NEXT() do { pc++; ins++; const void *lbl = disp[ins->op]; if (!lbl) goto L_BAD; goto *lbl; } while (0)
  #define JUMP() do { ins = &insts[pc]; const void *lbl = disp[ins->op]; if (!lbl) goto L_BAD; goto *lbl; } while (0)
#endif
  JUMP();

  L_CONST: vals[ins->dst] = ins->imm; NEXT();
  L_SYM_ADDR:
    vals[ins->dst] = (ins->aux == 1)
      ? (0x1000000000000000ULL | ins->a)
      : (uint64_t)(uintptr_t)(m->datas[ins->a].is_tls ? (g_tls_eff + m->datas[ins->a].tls_off) : m->datas[ins->a].ptr);
    NEXT();
  L_ADD: vals[ins->dst] = mask_bits(vals[ins->a] + vals[ins->b], ins->ty_bits); NEXT();
  L_SUB: vals[ins->dst] = mask_bits(vals[ins->a] - vals[ins->b], ins->ty_bits); NEXT();
  L_MUL: vals[ins->dst] = mask_bits(vals[ins->a] * vals[ins->b], ins->ty_bits); NEXT();
  L_UDIV: if (!vals[ins->b]) abort(); vals[ins->dst] = mask_bits(vals[ins->a] / vals[ins->b], ins->ty_bits); NEXT();
  L_SDIV: {
    int64_t a = sext_bits(vals[ins->a], ins->ty_bits), b = sext_bits(vals[ins->b], ins->ty_bits);
    if (!b) abort();
    vals[ins->dst] = mask_bits((uint64_t)(a / b), ins->ty_bits); NEXT();
  }
  L_UREM: if (!vals[ins->b]) abort(); vals[ins->dst] = mask_bits(vals[ins->a] % vals[ins->b], ins->ty_bits); NEXT();
  L_SREM: {
    int64_t a = sext_bits(vals[ins->a], ins->ty_bits), b = sext_bits(vals[ins->b], ins->ty_bits);
    if (!b) abort();
    vals[ins->dst] = mask_bits((uint64_t)(a % b), ins->ty_bits); NEXT();
  }
  L_AND: vals[ins->dst] = vals[ins->a] & vals[ins->b]; NEXT();
  L_OR:  vals[ins->dst] = vals[ins->a] | vals[ins->b]; NEXT();
  L_XOR: vals[ins->dst] = vals[ins->a] ^ vals[ins->b]; NEXT();
  L_SHL: vals[ins->dst] = mask_bits(vals[ins->a] << vals[ins->b], ins->ty_bits); NEXT();
  L_LSHR: vals[ins->dst] = mask_bits(vals[ins->a], ins->ty_bits) >> vals[ins->b]; NEXT();
  L_ASHR: vals[ins->dst] = mask_bits((uint64_t)(sext_bits(vals[ins->a], ins->ty_bits) >> vals[ins->b]), ins->ty_bits); NEXT();
  L_EQ:  vals[ins->dst] = (vals[ins->a] == vals[ins->b]) ? 1 : 0; NEXT();
  L_NE:  vals[ins->dst] = (vals[ins->a] != vals[ins->b]) ? 1 : 0; NEXT();
  L_ULT: vals[ins->dst] = (vals[ins->a] <  vals[ins->b]) ? 1 : 0; NEXT();
  L_ULE: vals[ins->dst] = (vals[ins->a] <= vals[ins->b]) ? 1 : 0; NEXT();
  L_UGT: vals[ins->dst] = (vals[ins->a] >  vals[ins->b]) ? 1 : 0; NEXT();
  L_UGE: vals[ins->dst] = (vals[ins->a] >= vals[ins->b]) ? 1 : 0; NEXT();
  L_SLT: vals[ins->dst] = ((int64_t)vals[ins->a] <  (int64_t)vals[ins->b]) ? 1 : 0; NEXT();
  L_SLE: vals[ins->dst] = ((int64_t)vals[ins->a] <= (int64_t)vals[ins->b]) ? 1 : 0; NEXT();
  L_SGT: vals[ins->dst] = ((int64_t)vals[ins->a] >  (int64_t)vals[ins->b]) ? 1 : 0; NEXT();
  L_SGE: vals[ins->dst] = ((int64_t)vals[ins->a] >= (int64_t)vals[ins->b]) ? 1 : 0; NEXT();
  L_BITCAST: vals[ins->dst] = vals[ins->a]; NEXT();
  L_ZEXT:    vals[ins->dst] = mask_bits(vals[ins->a], ins->ty_bits); NEXT();
  L_SEXT:    vals[ins->dst] = mask_bits((uint64_t)sext_bits(vals[ins->a], (uint16_t)ins->imm), ins->ty_bits); NEXT();
  L_TRUNC:   vals[ins->dst] = mask_bits(vals[ins->a], ins->ty_bits); NEXT();
  L_CTZ: {
    uint64_t x = vals[ins->a];
    vals[ins->dst] = x ? (uint64_t)__builtin_ctzll(x) : 64;
    NEXT();
  }
  L_VEC_SPLAT: {
    uint64_t w = (uint64_t)(uint8_t)vals[ins->a] * 0x0101010101010101ULL;
    vecs[ins->dst] = (Vec128){ w, w }; NEXT();
  }
  L_VEC_LOAD: {
    Vec128 v;
    if (vals[ins->a] < 4096) { fprintf(stderr, "lainvm: null vec_load in %s pc=%u\n", pr->name, pc); abort(); }
    memcpy(&v, (const void*)(uintptr_t)vals[ins->a], 16);
    vecs[ins->dst] = v; NEXT();
  }
  L_VEC_STORE: {
    memcpy((void*)(uintptr_t)vals[ins->a], &vecs[ins->b], 16);
    NEXT();
  }
  L_VEC_CMP: {
    if (ins->aux == 6) {
      uint8_t *pa = (uint8_t*)&vecs[ins->a], *pb = (uint8_t*)&vecs[ins->b];
      uint64_t mk = 0;
      for (int bi = 0; bi < 16; bi++) if (pa[bi] == pb[bi]) mk |= (1ULL << bi);
      vals[ins->dst] = mk;
    } else {
      vecs[ins->dst] = (Vec128){ 0, 0 };
    }
    NEXT();
  }
  L_VEC_BIT: {
    if (ins->aux == 0) vecs[ins->dst] = (Vec128){ vecs[ins->a].lo & vecs[ins->b].lo, vecs[ins->a].hi & vecs[ins->b].hi };
    else if (ins->aux == 1) vecs[ins->dst] = (Vec128){ vecs[ins->a].lo | vecs[ins->b].lo, vecs[ins->a].hi | vecs[ins->b].hi };
    else vecs[ins->dst] = (Vec128){ vecs[ins->a].lo ^ vecs[ins->b].lo, vecs[ins->a].hi ^ vecs[ins->b].hi };
    NEXT();
  }
  L_VEC_NOP: vecs[ins->dst] = (Vec128){ 0, 0 }; NEXT();
  L_ALLOCA: {
    size_t nb = (size_t)(ins->imm * ty_bytes(ins->ty_tag, ins->ty_bits));
    if (nb == 0) nb = 8;
    size_t al = (nb + 15) & ~(size_t)15;
    if (ctx->alloca_top + al <= ALLOCA_STK_CAP) {
      uint8_t *p = ctx->alloca + ctx->alloca_top;
      memset(p, 0, nb);
      vals[ins->dst] = (uint64_t)(uintptr_t)p;
      ctx->alloca_top += al;
    } else {
      uint8_t *p = (uint8_t*)calloc(1, nb);
      if (nalloc < 128) allocs[nalloc++] = p;
      vals[ins->dst] = (uint64_t)(uintptr_t)p;
    }
    NEXT();
  }
  L_LEA: {
    uint64_t off = ins->imm;
    if (ins->b != 0 && ins->c != 0) off += vals[ins->b] * (uint64_t)ins->c;
    vals[ins->dst] = vals[ins->a] + off;
    NEXT();
  }
  L_LOAD: {
    uint64_t addr = vals[ins->a];
    if (addr < 4096 || (addr >> 56) == 0x10) {
      fprintf(stderr, "lainvm: bad load in %s pc=%u addr=0x%llx\n", pr->name, pc, (unsigned long long)addr);
      abort();
    }
    if (ins->ty_tag == 3) {
      memcpy(&vecs[ins->dst], (const void*)(uintptr_t)addr, 16);
    } else {
      vals[ins->dst] = fast_load(addr, ins->ty_tag, ins->ty_bits);
    }
    NEXT();
  }
  L_STORE: {
    uint64_t addr = vals[ins->b];
    if (addr < 4096) { fprintf(stderr, "lainvm: null store in %s pc=%u addr=%" PRIu64 "\n", pr->name, pc, addr); abort(); }
    if (ins->ty_tag == 3) {
      memcpy((void*)(uintptr_t)addr, &vecs[ins->a], 16);
    } else {
      fast_store(addr, vals[ins->a], ins->ty_tag, ins->ty_bits);
    }
    NEXT();
  }
  L_CALL: {
    uint64_t cargs[32];
    Proc *callee = &m->procs[ins->a];
    if (callee->is_extern) {
      for (uint32_t k = 0; k < ins->c; k++) cargs[k] = vals[pr->call_args[ins->b + k]];
      uint64_t r = call_extern(callee, cargs);
      if (ins->dst) vals[ins->dst] = r;
    } else if (callee->has_vec) {
      Vec128 vcargs[32];
      for (uint32_t k = 0; k < ins->c; k++) {
        uint32_t id = pr->call_args[ins->b + k];
        cargs[k] = vals[id];
        vcargs[k] = vecs ? vecs[id] : (Vec128){0, 0};
      }
      Vec128 vr = {0, 0};
      uint64_t r = vm_call(m, (uint32_t)ins->a, cargs, vcargs, ins->c, &vr, pr->name);
      if (ins->dst) { vals[ins->dst] = r; if (vecs) vecs[ins->dst] = vr; }
    } else {
      for (uint32_t k = 0; k < ins->c; k++) cargs[k] = vals[pr->call_args[ins->b + k]];
      uint64_t r = vm_call(m, (uint32_t)ins->a, cargs, NULL, ins->c, NULL, pr->name);
      if (ins->dst) vals[ins->dst] = r;
    }
    NEXT();
  }
  L_CALL_INDIRECT: {
    uint64_t cargs[32];
    uint32_t target = (uint32_t)(vals[ins->a] & 0xffffffffULL);
    if (target >= m->n_procs) { fprintf(stderr, "lainvm: bad indirect target %u in %s pc=%u\n", target, pr->name, pc); abort(); }
    Proc *callee = &m->procs[target];
    if (callee->has_vec) {
      Vec128 vcargs[32];
      for (uint32_t k = 0; k < ins->c; k++) {
        uint32_t id = pr->call_args[ins->b + k];
        cargs[k] = vals[id];
        vcargs[k] = vecs ? vecs[id] : (Vec128){0, 0};
      }
      Vec128 vr = {0, 0};
      uint64_t r = vm_call(m, target, cargs, vcargs, ins->c, &vr, pr->name);
      if (ins->dst) { vals[ins->dst] = r; if (vecs) vecs[ins->dst] = vr; }
    } else {
      for (uint32_t k = 0; k < ins->c; k++) cargs[k] = vals[pr->call_args[ins->b + k]];
      uint64_t r = vm_call(m, target, cargs, NULL, ins->c, NULL, pr->name);
      if (ins->dst) vals[ins->dst] = r;
    }
    NEXT();
  }
  L_IF: {
    uint32_t j = (uint32_t)pr->jump[pc];
    uint32_t end_pc = (insts[j].op == OP_ELSE) ? (uint32_t)pr->jump[j] : j;
    if (vals[ins->a] & 1) {
      cstk[ctx->csp++] = (CtrlFrame){ 0, ins->dst, 0, pc, end_pc };
      pc = pc + 1;
    } else if (insts[j].op == OP_ELSE && (j + 1) < end_pc) {
      cstk[ctx->csp++] = (CtrlFrame){ 0, ins->dst, 0, pc, end_pc };
      pc = j + 1;
    } else {
      pc = end_pc + 1;
    }
    JUMP();
  }
  L_ELSE: pc = (uint32_t)pr->jump[pc] + 1; ctx->csp--; JUMP();
  L_END_IF: ctx->csp--; NEXT();
  L_LOOP:
    cstk[ctx->csp++] = (CtrlFrame){ 1, ins->dst, ins->a, pc, (uint32_t)pr->jump[pc] };
    NEXT();
  L_END_LOOP: ctx->csp--; NEXT();
  L_SWITCH: {
    uint64_t scr = vals[ins->a];
    int32_t swi = pr->sw_idx[pc];
    if (swi >= 0) {
      SwitchTbl *tbl = &pr->sw_tbls[swi];
      uint32_t npc = (scr <= tbl->max_val) ? tbl->targets[scr] : tbl->def_pc;
      if (npc <= tbl->end_pc) {
        cstk[ctx->csp++] = (CtrlFrame){ 2, ins->dst, 0, pc, tbl->end_pc };
        pc = npc;
      } else {
        pc = npc;
      }
    } else {
      uint32_t end_pc = (uint32_t)pr->jump[pc];
      cstk[ctx->csp++] = (CtrlFrame){ 2, ins->dst, 0, pc, end_pc };
      int32_t cur = pr->next_case[pc];
      uint32_t match_pc = end_pc, def_pc = end_pc;
      while (cur >= 0) {
        uint8_t sop = insts[cur].op;
        if (sop == OP_CASE && insts[cur].imm == scr) { match_pc = (uint32_t)cur + 1; break; }
        if (sop == OP_DEFAULT) def_pc = (uint32_t)cur + 1;
        cur = pr->next_case[cur];
      }
      if (match_pc != end_pc) pc = match_pc;
      else if (def_pc != end_pc) pc = def_pc;
      else { ctx->csp--; pc = end_pc + 1; }
    }
    JUMP();
  }
  L_CASE:
    pc = cstk[ctx->csp - 1].end_pc + 1; ctx->csp--; JUMP();
  L_END_SWITCH: ctx->csp--; NEXT();
  L_YIELD:
    if (ctx->csp > base_csp && cstk[ctx->csp - 1].res_dst) vals[cstk[ctx->csp - 1].res_dst] = vals[ins->a];
    NEXT();
  L_BREAK:
    while (ctx->csp > base_csp && !(cstk[ctx->csp - 1].kind == 1 && cstk[ctx->csp - 1].label == ins->a)) ctx->csp--;
    if (ctx->csp > base_csp) {
      if (cstk[ctx->csp - 1].res_dst && ins->b) vals[cstk[ctx->csp - 1].res_dst] = vals[ins->b];
      pc = cstk[ctx->csp - 1].end_pc + 1;
      ctx->csp--;
    } else pc++;
    JUMP();
  L_CONTINUE:
    while (ctx->csp > base_csp && !(cstk[ctx->csp - 1].kind == 1 && cstk[ctx->csp - 1].label == ins->a)) ctx->csp--;
    pc = (ctx->csp > base_csp) ? (cstk[ctx->csp - 1].loop_pc + 1) : (pc + 1);
    JUMP();
  L_ASSUME: if (!vals[ins->a]) abort(); NEXT();
  L_TRAP:
    fprintf(stderr, "lainvm: trap %" PRIu64 " in %s at pc=%u\n", ins->imm, pr->name, pc);
    abort();
  L_BAD:
    fprintf(stderr, "lainvm: bad opcode %u in %s\n", ins->op, pr->name);
    abort();
  L_RETURN:
    ret_val = ins->a ? vals[ins->a] : 0;
    if (vret && pr->has_vec) *vret = ins->a ? vecs[ins->a] : (Vec128){0, 0};
#else
  while (pc < pr->n_insts) {
    Inst *ins = &insts[pc];
    uint8_t op = ins->op;
    switch (op) {
      case OP_CONST: vals[ins->dst] = ins->imm; pc++; break;
      case OP_SYM_ADDR:
        vals[ins->dst] = (ins->aux == 1)
          ? (0x1000000000000000ULL | ins->a)
          : (uint64_t)(uintptr_t)(m->datas[ins->a].is_tls ? (g_tls_eff + m->datas[ins->a].tls_off) : m->datas[ins->a].ptr);
        pc++; break;
      case OP_ADD: vals[ins->dst] = mask_bits(vals[ins->a] + vals[ins->b], ins->ty_bits); pc++; break;
      case OP_SUB: vals[ins->dst] = mask_bits(vals[ins->a] - vals[ins->b], ins->ty_bits); pc++; break;
      case OP_MUL: vals[ins->dst] = mask_bits(vals[ins->a] * vals[ins->b], ins->ty_bits); pc++; break;
      case OP_UDIV: if (!vals[ins->b]) abort(); vals[ins->dst] = mask_bits(vals[ins->a] / vals[ins->b], ins->ty_bits); pc++; break;
      case OP_SDIV: {
        int64_t a = sext_bits(vals[ins->a], ins->ty_bits), b = sext_bits(vals[ins->b], ins->ty_bits);
        if (!b) abort();
        vals[ins->dst] = mask_bits((uint64_t)(a / b), ins->ty_bits); pc++; break;
      }
      case OP_UREM: if (!vals[ins->b]) abort(); vals[ins->dst] = mask_bits(vals[ins->a] % vals[ins->b], ins->ty_bits); pc++; break;
      case OP_SREM: {
        int64_t a = sext_bits(vals[ins->a], ins->ty_bits), b = sext_bits(vals[ins->b], ins->ty_bits);
        if (!b) abort();
        vals[ins->dst] = mask_bits((uint64_t)(a % b), ins->ty_bits); pc++; break;
      }
      case OP_AND: vals[ins->dst] = vals[ins->a] & vals[ins->b]; pc++; break;
      case OP_OR:  vals[ins->dst] = vals[ins->a] | vals[ins->b]; pc++; break;
      case OP_XOR: vals[ins->dst] = vals[ins->a] ^ vals[ins->b]; pc++; break;
      case OP_SHL: vals[ins->dst] = mask_bits(vals[ins->a] << vals[ins->b], ins->ty_bits); pc++; break;
      case OP_LSHR: vals[ins->dst] = mask_bits(vals[ins->a], ins->ty_bits) >> vals[ins->b]; pc++; break;
      case OP_ASHR: vals[ins->dst] = mask_bits((uint64_t)(sext_bits(vals[ins->a], ins->ty_bits) >> vals[ins->b]), ins->ty_bits); pc++; break;
      case OP_EQ:  vals[ins->dst] = (vals[ins->a] == vals[ins->b]) ? 1 : 0; pc++; break;
      case OP_NE:  vals[ins->dst] = (vals[ins->a] != vals[ins->b]) ? 1 : 0; pc++; break;
      case OP_ULT: vals[ins->dst] = (vals[ins->a] <  vals[ins->b]) ? 1 : 0; pc++; break;
      case OP_ULE: vals[ins->dst] = (vals[ins->a] <= vals[ins->b]) ? 1 : 0; pc++; break;
      case OP_UGT: vals[ins->dst] = (vals[ins->a] >  vals[ins->b]) ? 1 : 0; pc++; break;
      case OP_UGE: vals[ins->dst] = (vals[ins->a] >= vals[ins->b]) ? 1 : 0; pc++; break;
      case OP_SLT: vals[ins->dst] = ((int64_t)vals[ins->a] <  (int64_t)vals[ins->b]) ? 1 : 0; pc++; break;
      case OP_SLE: vals[ins->dst] = ((int64_t)vals[ins->a] <= (int64_t)vals[ins->b]) ? 1 : 0; pc++; break;
      case OP_SGT: vals[ins->dst] = ((int64_t)vals[ins->a] >  (int64_t)vals[ins->b]) ? 1 : 0; pc++; break;
      case OP_SGE: vals[ins->dst] = ((int64_t)vals[ins->a] >= (int64_t)vals[ins->b]) ? 1 : 0; pc++; break;
      case OP_BITCAST: vals[ins->dst] = vals[ins->a]; pc++; break;
      case OP_ZEXT:    vals[ins->dst] = mask_bits(vals[ins->a], ins->ty_bits); pc++; break;
      case OP_SEXT:    vals[ins->dst] = mask_bits((uint64_t)sext_bits(vals[ins->a], (uint16_t)ins->imm), ins->ty_bits); pc++; break;
      case OP_TRUNC:   vals[ins->dst] = mask_bits(vals[ins->a], ins->ty_bits); pc++; break;
      case OP_CTZ: {
        uint64_t x = vals[ins->a], r = 0;
        if (!x) r = 64; else { while ((x & 1) == 0) { x >>= 1; r++; } }
        vals[ins->dst] = r; pc++; break;
      }
      case OP_VEC_SPLAT: {
        uint64_t w = (uint64_t)(uint8_t)vals[ins->a] * 0x0101010101010101ULL;
        vecs[ins->dst] = (Vec128){ w, w }; pc++; break;
      }
      case OP_VEC_LOAD: {
        Vec128 v;
        if (vals[ins->a] < 4096) { fprintf(stderr, "lainvm: null vec_load in %s pc=%u\n", pr->name, pc); abort(); }
        memcpy(&v, (const void*)(uintptr_t)vals[ins->a], 16);
        vecs[ins->dst] = v; pc++; break;
      }
      case OP_VEC_STORE: {
        memcpy((void*)(uintptr_t)vals[ins->a], &vecs[ins->b], 16);
        pc++; break;
      }
      case OP_VEC_CMP: {
        if (ins->aux == 6) {
          uint8_t *pa = (uint8_t*)&vecs[ins->a], *pb = (uint8_t*)&vecs[ins->b];
          uint64_t mk = 0;
          for (int bi = 0; bi < 16; bi++) if (pa[bi] == pb[bi]) mk |= (1ULL << bi);
          vals[ins->dst] = mk;
        } else {
          vecs[ins->dst] = (Vec128){ 0, 0 };
        }
        pc++; break;
      }
      case OP_VEC_BIT: {
        if (ins->aux == 0) vecs[ins->dst] = (Vec128){ vecs[ins->a].lo & vecs[ins->b].lo, vecs[ins->a].hi & vecs[ins->b].hi };
        else if (ins->aux == 1) vecs[ins->dst] = (Vec128){ vecs[ins->a].lo | vecs[ins->b].lo, vecs[ins->a].hi | vecs[ins->b].hi };
        else vecs[ins->dst] = (Vec128){ vecs[ins->a].lo ^ vecs[ins->b].lo, vecs[ins->a].hi ^ vecs[ins->b].hi };
        pc++; break;
      }
      case OP_VEC_EXTRACT: case OP_VEC_INSERT: case OP_VEC_ADD: case OP_VEC_SUB:
      case OP_VEC_MUL: case OP_VEC_DIV: case OP_VEC_FMA: case OP_VEC_SELECT: case OP_VEC_REDUCE:
        vecs[ins->dst] = (Vec128){ 0, 0 }; pc++; break;
      case OP_ALLOCA: {
        size_t nb = (size_t)(ins->imm * ty_bytes(ins->ty_tag, ins->ty_bits));
        if (nb == 0) nb = 8;
        size_t al = (nb + 15) & ~(size_t)15;
        if (ctx->alloca_top + al <= ALLOCA_STK_CAP) {
          uint8_t *p = ctx->alloca + ctx->alloca_top;
          memset(p, 0, nb);
          vals[ins->dst] = (uint64_t)(uintptr_t)p;
          ctx->alloca_top += al;
        } else {
          uint8_t *p = (uint8_t*)calloc(1, nb);
          if (nalloc < 128) allocs[nalloc++] = p;
          vals[ins->dst] = (uint64_t)(uintptr_t)p;
        }
        pc++; break;
      }
      case OP_LEA: {
        uint64_t off = ins->imm;
        if (ins->b != 0 && ins->c != 0) off += vals[ins->b] * (uint64_t)ins->c;
        vals[ins->dst] = vals[ins->a] + off;
        pc++; break;
      }
      case OP_LOAD: {
        uint64_t addr = vals[ins->a];
        if (addr < 4096 || (addr >> 56) == 0x10) {
          fprintf(stderr, "lainvm: bad load in %s pc=%u addr=0x%llx\n", pr->name, pc, (unsigned long long)addr);
          abort();
        }
        if (ins->ty_tag == 3) memcpy(&vecs[ins->dst], (const void*)(uintptr_t)addr, 16);
        else vals[ins->dst] = fast_load(addr, ins->ty_tag, ins->ty_bits);
        pc++; break;
      }
      case OP_STORE: {
        uint64_t addr = vals[ins->b];
        if (addr < 4096) { fprintf(stderr, "lainvm: null store in %s pc=%u addr=%" PRIu64 "\n", pr->name, pc, addr); abort(); }
        if (ins->ty_tag == 3) memcpy((void*)(uintptr_t)addr, &vecs[ins->a], 16);
        else fast_store(addr, vals[ins->a], ins->ty_tag, ins->ty_bits);
        pc++; break;
      }
      case OP_CALL: {
        uint64_t cargs[32];
        Proc *callee = &m->procs[ins->a];
        if (callee->is_extern) {
          for (uint32_t k = 0; k < ins->c; k++) cargs[k] = vals[pr->call_args[ins->b + k]];
          uint64_t r = call_extern(callee, cargs);
          if (ins->dst) vals[ins->dst] = r;
        } else if (callee->has_vec) {
          Vec128 vcargs[32];
          for (uint32_t k = 0; k < ins->c; k++) {
            uint32_t id = pr->call_args[ins->b + k];
            cargs[k] = vals[id]; vcargs[k] = vecs ? vecs[id] : (Vec128){0, 0};
          }
          Vec128 vr = {0, 0};
          uint64_t r = vm_call(m, (uint32_t)ins->a, cargs, vcargs, ins->c, &vr, pr->name);
          if (ins->dst) { vals[ins->dst] = r; if (vecs) vecs[ins->dst] = vr; }
        } else {
          for (uint32_t k = 0; k < ins->c; k++) cargs[k] = vals[pr->call_args[ins->b + k]];
          uint64_t r = vm_call(m, (uint32_t)ins->a, cargs, NULL, ins->c, NULL, pr->name);
          if (ins->dst) vals[ins->dst] = r;
        }
        pc++; break;
      }
      case OP_CALL_INDIRECT: {
        uint64_t cargs[32];
        uint32_t target = (uint32_t)(vals[ins->a] & 0xffffffffULL);
        if (target >= m->n_procs) { fprintf(stderr, "lainvm: bad indirect target %u in %s pc=%u\n", target, pr->name, pc); abort(); }
        Proc *callee = &m->procs[target];
        if (callee->has_vec) {
          Vec128 vcargs[32];
          for (uint32_t k = 0; k < ins->c; k++) {
            uint32_t id = pr->call_args[ins->b + k];
            cargs[k] = vals[id]; vcargs[k] = vecs ? vecs[id] : (Vec128){0, 0};
          }
          Vec128 vr = {0, 0};
          uint64_t r = vm_call(m, target, cargs, vcargs, ins->c, &vr, pr->name);
          if (ins->dst) { vals[ins->dst] = r; if (vecs) vecs[ins->dst] = vr; }
        } else {
          for (uint32_t k = 0; k < ins->c; k++) cargs[k] = vals[pr->call_args[ins->b + k]];
          uint64_t r = vm_call(m, target, cargs, NULL, ins->c, NULL, pr->name);
          if (ins->dst) vals[ins->dst] = r;
        }
        pc++; break;
      }
      case OP_IF: {
        uint32_t j = (uint32_t)pr->jump[pc];
        uint32_t end_pc = (insts[j].op == OP_ELSE) ? (uint32_t)pr->jump[j] : j;
        if (vals[ins->a] & 1) {
          cstk[ctx->csp++] = (CtrlFrame){ 0, ins->dst, 0, pc, end_pc };
          pc = pc + 1;
        } else if (insts[j].op == OP_ELSE && (j + 1) < end_pc) {
          cstk[ctx->csp++] = (CtrlFrame){ 0, ins->dst, 0, pc, end_pc };
          pc = j + 1;
        } else {
          pc = end_pc + 1;
        }
        break;
      }
      case OP_ELSE: pc = (uint32_t)pr->jump[pc] + 1; ctx->csp--; break;
      case OP_END_IF: ctx->csp--; pc++; break;
      case OP_LOOP: {
        uint32_t end_pc = (uint32_t)pr->jump[pc];
        cstk[ctx->csp++] = (CtrlFrame){ 1, ins->dst, ins->a, pc, end_pc };
        pc++; break;
      }
      case OP_END_LOOP: ctx->csp--; pc++; break;
      case OP_SWITCH: {
        uint64_t scr = vals[ins->a];
        int32_t swi = pr->sw_idx[pc];
        if (swi >= 0) {
          SwitchTbl *tbl = &pr->sw_tbls[swi];
          uint32_t npc = (scr <= tbl->max_val) ? tbl->targets[scr] : tbl->def_pc;
          if (npc <= tbl->end_pc) {
            cstk[ctx->csp++] = (CtrlFrame){ 2, ins->dst, 0, pc, tbl->end_pc };
            pc = npc;
          } else {
            pc = npc;
          }
        } else {
          uint32_t end_pc = (uint32_t)pr->jump[pc];
          cstk[ctx->csp++] = (CtrlFrame){ 2, ins->dst, 0, pc, end_pc };
          int32_t cur = pr->next_case[pc];
          uint32_t match_pc = end_pc, def_pc = end_pc;
          while (cur >= 0) {
            uint8_t sop = insts[cur].op;
            if (sop == OP_CASE && insts[cur].imm == scr) { match_pc = (uint32_t)cur + 1; break; }
            if (sop == OP_DEFAULT) def_pc = (uint32_t)cur + 1;
            cur = pr->next_case[cur];
          }
          if (match_pc != end_pc) pc = match_pc;
          else if (def_pc != end_pc) pc = def_pc;
          else { ctx->csp--; pc = end_pc + 1; }
        }
        break;
      }
      case OP_CASE:
      case OP_DEFAULT:
        pc = cstk[ctx->csp - 1].end_pc + 1; ctx->csp--; break;
      case OP_END_SWITCH: ctx->csp--; pc++; break;
      case OP_YIELD:
        if (ctx->csp > base_csp && cstk[ctx->csp - 1].res_dst) vals[cstk[ctx->csp - 1].res_dst] = vals[ins->a];
        pc++; break;
      case OP_BREAK: {
        while (ctx->csp > base_csp && !(cstk[ctx->csp - 1].kind == 1 && cstk[ctx->csp - 1].label == ins->a)) ctx->csp--;
        if (ctx->csp > base_csp) {
          if (cstk[ctx->csp - 1].res_dst && ins->b) vals[cstk[ctx->csp - 1].res_dst] = vals[ins->b];
          pc = cstk[ctx->csp - 1].end_pc + 1;
          ctx->csp--;
        } else pc++;
        break;
      }
      case OP_CONTINUE: {
        while (ctx->csp > base_csp && !(cstk[ctx->csp - 1].kind == 1 && cstk[ctx->csp - 1].label == ins->a)) ctx->csp--;
        pc = (ctx->csp > base_csp) ? (cstk[ctx->csp - 1].loop_pc + 1) : (pc + 1);
        break;
      }
      case OP_RETURN:
        ret_val = ins->a ? vals[ins->a] : 0;
        if (vret && pr->has_vec) *vret = ins->a ? vecs[ins->a] : (Vec128){0, 0};
        pc = pr->n_insts;
        break;
      case OP_ASSUME: if (!vals[ins->a]) abort(); pc++; break;
      case OP_UNREACHABLE:
      case OP_TRAP:
        fprintf(stderr, "lainvm: trap %" PRIu64 " in %s at pc=%u\n", ins->imm, pr->name, pc);
        abort();
      default:
        fprintf(stderr, "lainvm: bad opcode %u in %s\n", op, pr->name);
        abort();
    }
  }
#endif

  if (nalloc > 0) for (uint32_t i = 0; i < nalloc; i++) free(allocs[i]);
  if (saved_val_top + vc <= VAL_STK_CAP) ctx->val_top = saved_val_top;
  else free(vals);
  if (pr->has_vec) {
    if (saved_vec_top + vc <= VEC_STK_CAP) ctx->vec_top = saved_vec_top;
    else free(vecs);
  }
  ctx->alloca_top = saved_alloca;
  ctx->csp = base_csp;
  return ret_val;
}

static const char *ty_str(uint8_t tag, uint16_t bits, char *buf, size_t cap) {
  if (tag == 0) return "void";
  if (tag == 1) { snprintf(buf, cap, "i%u", (unsigned)bits); return buf; }
  if (tag == 2) { snprintf(buf, cap, "f%u", (unsigned)bits); return buf; }
  if (tag == 3) { snprintf(buf, cap, "v%u", (unsigned)bits); return buf; }
  if (tag == 4) return "ptr";
  snprintf(buf, cap, "t%u.%u", (unsigned)tag, (unsigned)bits);
  return buf;
}

static const char *op_name(uint8_t op) {
  switch (op) {
    case OP_CONST: return "const"; case OP_SYM_ADDR: return "sym_addr"; case OP_PARAM: return "param";
    case OP_ADD: return "add"; case OP_SUB: return "sub"; case OP_MUL: return "mul";
    case OP_UDIV: return "udiv"; case OP_SDIV: return "sdiv"; case OP_UREM: return "urem"; case OP_SREM: return "srem";
    case OP_AND: return "and"; case OP_OR: return "or"; case OP_XOR: return "xor";
    case OP_SHL: return "shl"; case OP_LSHR: return "lshr"; case OP_ASHR: return "ashr";
    case OP_EQ: return "eq"; case OP_NE: return "ne"; case OP_ULT: return "ult"; case OP_ULE: return "ule";
    case OP_UGT: return "ugt"; case OP_UGE: return "uge"; case OP_SLT: return "slt"; case OP_SLE: return "sle";
    case OP_SGT: return "sgt"; case OP_SGE: return "sge";
    case OP_BITCAST: return "bitcast"; case OP_ZEXT: return "zext"; case OP_SEXT: return "sext";
    case OP_TRUNC: return "trunc"; case OP_CTZ: return "ctz";
    case OP_ALLOCA: return "alloca"; case OP_LEA: return "lea"; case OP_LOAD: return "load"; case OP_STORE: return "store";
    case OP_CALL: return "call"; case OP_CALL_INDIRECT: return "call_indirect";
    case OP_IF: return "if"; case OP_ELSE: return "else"; case OP_END_IF: return "end_if";
    case OP_LOOP: return "loop"; case OP_END_LOOP: return "end_loop";
    case OP_SWITCH: return "switch"; case OP_CASE: return "case"; case OP_DEFAULT: return "default"; case OP_END_SWITCH: return "end_switch";
    case OP_YIELD: return "yield"; case OP_BREAK: return "break"; case OP_CONTINUE: return "continue";
    case OP_RETURN: return "return"; case OP_UNREACHABLE: return "unreachable"; case OP_ASSUME: return "assume"; case OP_TRAP: return "trap";
    case OP_VEC_SPLAT: return "vec_splat"; case OP_VEC_LOAD: return "vec_load"; case OP_VEC_STORE: return "vec_store";
    case OP_VEC_EXTRACT: return "vec_extract"; case OP_VEC_INSERT: return "vec_insert"; case OP_VEC_ADD: return "vec_add";
    case OP_VEC_SUB: return "vec_sub"; case OP_VEC_MUL: return "vec_mul"; case OP_VEC_DIV: return "vec_div";
    case OP_VEC_FMA: return "vec_fma"; case OP_VEC_BIT: return "vec_bit"; case OP_VEC_CMP: return "vec_cmp";
    case OP_VEC_SELECT: return "vec_select"; case OP_VEC_REDUCE: return "vec_reduce";
    default: return "unknown";
  }
}

static void dump_lir(Module *m, FILE *out, const char *proc_filter, int stats_only) {
  uint64_t total_insts = 0;
  for (uint32_t i = 0; i < m->n_procs; i++) total_insts += m->procs[i].n_insts;
  fprintf(out, "; LAINIR Module: entry=%u datas=%u procs=%u total_insts=%llu\n",
          m->entry_idx, m->n_datas, m->n_procs, (unsigned long long)total_insts);
  if (stats_only) return;
  if (!proc_filter) {
    fprintf(out, "\n; --- Data Segments (%u) ---\n", m->n_datas);
    for (uint32_t i = 0; i < m->n_datas; i++) {
      DataSeg *d = &m->datas[i];
      fprintf(out, "data @%u %s len=%u%s\n", i, d->name, d->len, d->is_tls ? " tls" : "");
    }
  }
  char tb[32];
  for (uint32_t i = 0; i < m->n_procs; i++) {
    Proc *p = &m->procs[i];
    if (proc_filter) {
      char idbuf[32];
      snprintf(idbuf, sizeof(idbuf), "%u", i);
      if (strcmp(proc_filter, idbuf) != 0 && strcmp(proc_filter, p->name) != 0 && strstr(p->name, proc_filter) == NULL) continue;
    }
    fprintf(out, "\nproc #%u %s", i, p->name);
    if (p->link_name && p->link_name[0] && strcmp(p->link_name, p->name) != 0) fprintf(out, " link=\"%s\"", p->link_name);
    fprintf(out, " -> %s (params=%u regs=%u insts=%u%s)\n",
            ty_str(p->ret_tag, p->ret_bits, tb, sizeof(tb)),
            p->n_params, p->val_count, p->n_insts, p->is_extern ? " extern" : "");
    int indent = 1;
    for (uint32_t pc = 0; pc < p->n_insts; pc++) {
      Inst *ins = &p->insts[pc];
      uint8_t op = ins->op;
      if (op == OP_ELSE || op == OP_END_IF || op == OP_END_LOOP || op == OP_END_SWITCH || op == OP_CASE || op == OP_DEFAULT) {
        if (indent > 1) indent--;
      }
      fprintf(out, "  %4u: ", pc);
      for (int k = 1; k < indent; k++) fputs("  ", out);
      if (ins->dst != 0 && op != OP_STORE && op != OP_RETURN && op != OP_ELSE && op != OP_END_IF &&
          op != OP_END_LOOP && op != OP_END_SWITCH && op != OP_CASE && op != OP_DEFAULT &&
          op != OP_BREAK && op != OP_CONTINUE && op != OP_YIELD && op != OP_UNREACHABLE && op != OP_ASSUME && op != OP_TRAP) {
        fprintf(out, "%%%u:%s = ", ins->dst, ty_str(ins->ty_tag, ins->ty_bits, tb, sizeof(tb)));
      }
      fprintf(out, "%s", op_name(op));
      if (op == OP_CONST || op == OP_ALLOCA || op == OP_PARAM || op == OP_CASE) {
        fprintf(out, " imm=%llu", (unsigned long long)ins->imm);
        if (op == OP_ALLOCA) fprintf(out, " ty=%s", ty_str(ins->ty_tag, ins->ty_bits, tb, sizeof(tb)));
        if (ins->a) fprintf(out, " a=%u", ins->a);
      } else if (op == OP_SYM_ADDR) {
        if (ins->aux == 0 && ins->a < m->n_datas) fprintf(out, " @%u (%s)", ins->a, m->datas[ins->a].name);
        else if (ins->aux == 1 && ins->a < m->n_procs) fprintf(out, " proc#%u (%s)", ins->a, m->procs[ins->a].name);
        else fprintf(out, " aux=%u a=%u", ins->aux, ins->a);
      } else if (op == OP_CALL) {
        const char *cname = (ins->a < m->n_procs) ? m->procs[ins->a].name : "?";
        fprintf(out, " #%u(%s) (", ins->a, cname);
        for (uint32_t k = 0; k < ins->c && (ins->b + k) < p->n_call_args; k++) {
          if (k > 0) fputs(", ", out);
          fprintf(out, "%%%u", p->call_args[ins->b + k]);
        }
        fputs(")", out);
      } else if (op == OP_CALL_INDIRECT) {
        fprintf(out, " %%%u (", ins->a);
        for (uint32_t k = 0; k < ins->c && (ins->b + k) < p->n_call_args; k++) {
          if (k > 0) fputs(", ", out);
          fprintf(out, "%%%u", p->call_args[ins->b + k]);
        }
        fputs(")", out);
      } else if (op == OP_LEA) {
        fprintf(out, " %%%u + %llu", ins->a, (unsigned long long)ins->imm);
        if (ins->b) fprintf(out, " + %%%u*%llu", ins->b, (unsigned long long)(ins->c ? ins->c : 1));
      } else if (op == OP_LOAD) {
        fprintf(out, " %%%u", ins->a);
      } else if (op == OP_STORE) {
        fprintf(out, " %%%u -> %%%u", ins->a, ins->b);
      } else if (op == OP_IF || op == OP_SWITCH || op == OP_ASSUME || op == OP_RETURN) {
        if (ins->a) fprintf(out, " %%%u", ins->a);
        if (ins->imm) fprintf(out, " imm=%llu", (unsigned long long)ins->imm);
      } else if (op == OP_YIELD || op == OP_BREAK || op == OP_CONTINUE) {
        if (ins->a) fprintf(out, " %%%u", ins->a);
        if (ins->imm) fprintf(out, " lbl=%llu", (unsigned long long)ins->imm);
      } else {
        if (ins->a) fprintf(out, " %%%u", ins->a);
        if (ins->b) fprintf(out, ", %%%u", ins->b);
        if (ins->c) fprintf(out, ", %%%u", ins->c);
        if (ins->imm) fprintf(out, " imm=%llu", (unsigned long long)ins->imm);
      }
      fputc('\n', out);
      if (op == OP_IF || op == OP_ELSE || op == OP_LOOP || op == OP_SWITCH || op == OP_CASE || op == OP_DEFAULT) {
        indent++;
      }
    }
  }
}

int main(int argc, char **argv) {
  if (argc < 2) { fprintf(stderr, "usage: lainvm <file.lir> [args...] | lainvm --dump <file.lir> [--proc <name|id>] [--out <file>] [--stats]\n"); return 1; }
  if (strcmp(argv[1], "--dump") == 0) {
    if (argc < 3) { fprintf(stderr, "usage: lainvm --dump <file.lir> [--proc <name|id>] [--out <file>] [--stats]\n"); return 1; }
    const char *lir_path = argv[2];
    const char *proc_filter = NULL;
    const char *out_path = NULL;
    int stats_only = 0;
    for (int i = 3; i < argc; i++) {
      if (strcmp(argv[i], "--proc") == 0 && i + 1 < argc) proc_filter = argv[++i];
      else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc) out_path = argv[++i];
      else if (strcmp(argv[i], "--stats") == 0) stats_only = 1;
    }
    Module m = load_lir(lir_path);
    FILE *out = stdout;
    if (out_path) {
      out = fopen(out_path, "wb");
      if (!out) { fprintf(stderr, "lainvm: cannot open %s\n", out_path); return 1; }
    }
    dump_lir(&m, out, proc_filter, stats_only);
    if (out_path) fclose(out);
    return 0;
  }
  g_argc = argc - 1;
  g_argv = argv + 1;
#ifdef LAINVM_PROFILE
  uint64_t t0 = prof_now_ns();
#endif
  Module m = load_lir(argv[1]);
#ifdef LAINVM_PROFILE
  uint64_t t1 = prof_now_ns();
#endif
  g_mod = &m;
  init_tls(&m);
  if (m.entry_idx >= m.n_procs) {
    for (uint32_t i = 0; i < m.n_procs; i++) {
      if (strcmp(m.procs[i].name, "main") == 0 || strcmp(m.procs[i].link_name, "main") == 0) {
        m.entry_idx = i; break;
      }
    }
  }
  if (m.entry_idx >= m.n_procs) { fprintf(stderr, "lainvm: no entry proc (n_procs=%u)\n", m.n_procs); return 1; }
#ifdef LAINVM_HAS_JIT
  if (!getenv("LAINVM_NO_JIT")) jit_compile_module(&m);
#endif
  uint64_t rc = vm_call(&m, m.entry_idx, NULL, NULL, 0, NULL, "main");
#ifdef LAINVM_PROFILE
  uint64_t t2 = prof_now_ns();
  uint64_t total_inst = 0;
  for (int i = 0; i < 96; i++) total_inst += prof_ops[i];
  fprintf(stderr, "\n=== LAINVM PROFILE ===\n");
  fprintf(stderr, "load_lir: %.3f s | vm_exec: %.3f s | total_insts: %llu\n",
          (double)(t1 - t0) / 1e9, (double)(t2 - t1) / 1e9, (unsigned long long)total_inst);
  uint64_t c_mem = prof_ops[OP_ALLOCA] + prof_ops[OP_LEA] + prof_ops[OP_LOAD] + prof_ops[OP_STORE];
  uint64_t c_cf = prof_ops[OP_IF] + prof_ops[OP_ELSE] + prof_ops[OP_END_IF] + prof_ops[OP_LOOP] + prof_ops[OP_END_LOOP] +
                  prof_ops[OP_SWITCH] + prof_ops[OP_CASE] + prof_ops[OP_DEFAULT] + prof_ops[OP_END_SWITCH] +
                  prof_ops[OP_YIELD] + prof_ops[OP_BREAK] + prof_ops[OP_CONTINUE] + prof_ops[OP_RETURN];
  uint64_t c_call = prof_ops[OP_CALL] + prof_ops[OP_CALL_INDIRECT];
  uint64_t c_const = prof_ops[OP_CONST] + prof_ops[OP_SYM_ADDR];
  uint64_t c_alu = total_inst - c_mem - c_cf - c_call - c_const;
  fprintf(stderr, "categories: mem=%.1f%% cf=%.1f%% alu/cmp=%.1f%% call=%.1f%% const/sym=%.1f%%\n",
          100.0 * c_mem / (total_inst ? total_inst : 1),
          100.0 * c_cf / (total_inst ? total_inst : 1),
          100.0 * c_alu / (total_inst ? total_inst : 1),
          100.0 * c_call / (total_inst ? total_inst : 1),
          100.0 * c_const / (total_inst ? total_inst : 1));
  fprintf(stderr, "\nTop opcodes:\n");
  int used_op[96] = {0};
  for (int rank = 0; rank < 15; rank++) {
    int best = -1;
    for (int i = 0; i < 96; i++) if (!used_op[i] && prof_ops[i] > 0 && (best < 0 || prof_ops[i] > prof_ops[best])) best = i;
    if (best < 0) break;
    used_op[best] = 1;
    fprintf(stderr, "  %-14s %12llu (%5.1f%%)\n", op_name((uint8_t)best), (unsigned long long)prof_ops[best], 100.0 * prof_ops[best] / total_inst);
  }
  fprintf(stderr, "\nTop 20 procs (by insts):\n");
  uint8_t *used_p = (uint8_t*)calloc(m.n_procs, 1);
  for (int rank = 0; rank < 20; rank++) {
    int32_t best = -1;
    for (uint32_t i = 0; i < m.n_procs; i++) {
      if (!used_p[i] && m.procs[i].prof_insts > 0 && (best < 0 || m.procs[i].prof_insts > m.procs[best].prof_insts)) best = (int32_t)i;
    }
    if (best < 0) break;
    used_p[best] = 1;
    Proc *bp = &m.procs[best];
    fprintf(stderr, "  #%-4d %-34s insts=%12llu (%5.1f%%) calls=%llu\n",
            best, bp->name, (unsigned long long)bp->prof_insts, 100.0 * bp->prof_insts / total_inst, (unsigned long long)bp->prof_calls);
  }
  free(used_p);
  fprintf(stderr, "\nTop externs:\n");
  for (uint32_t i = 0; i < m.n_procs; i++) {
    if (m.procs[i].is_extern && m.procs[i].prof_calls >= 10000) {
      fprintf(stderr, "  %-28s calls=%llu\n", m.procs[i].name, (unsigned long long)m.procs[i].prof_calls);
    }
  }
#endif
  return (int)(int64_t)rc;
}
