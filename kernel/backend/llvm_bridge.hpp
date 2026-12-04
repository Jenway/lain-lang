#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct LainLlvmBridge LainLlvmBridge;

// Type kinds matching LainIR Ty
enum {
  LAIN_TY_VOID  = 0,
  LAIN_TY_BITS  = 1,
  LAIN_TY_FLOAT = 2,
  LAIN_TY_VEC   = 3,
  LAIN_TY_ADDR  = 4
};

LainLlvmBridge* lain_llvm_create(const char* mod_name, uint64_t mod_name_len);
void lain_llvm_destroy(LainLlvmBridge* b);

uint64_t lain_llvm_add_data(
    LainLlvmBridge* b,
    const char* name, uint64_t name_len,
    const uint8_t* bytes, uint64_t len,
    uint64_t is_mut);

uint64_t lain_llvm_declare_proc(
    LainLlvmBridge* b,
    const char* name, uint64_t name_len,
    uint64_t is_extern,
    uint64_t ret_kind, uint64_t ret_bits,
    const uint64_t* param_kinds, const uint64_t* param_bits, uint64_t param_count);

void lain_llvm_begin_proc(LainLlvmBridge* b, uint64_t proc_idx, uint64_t val_count);

void lain_llvm_emit_inst(
    LainLlvmBridge* b,
    uint64_t op,
    uint64_t ty_kind, uint64_t ty_bits,
    uint64_t dst, uint64_t a, uint64_t cb, uint64_t cc,
    uint64_t imm, uint64_t aux,
    const uint64_t* call_args, uint64_t call_argc);

void lain_llvm_end_proc(LainLlvmBridge* b);

void lain_llvm_add_main_wrapper(LainLlvmBridge* b, uint64_t entry_proc_idx);

uint64_t lain_llvm_emit_obj(LainLlvmBridge* b, const char* out_path, uint64_t out_len, uint64_t opt_level);
uint64_t lain_llvm_emit_ir(LainLlvmBridge* b, const char* out_path, uint64_t out_len, uint64_t opt_level);

#ifdef __cplusplus
}
#endif
