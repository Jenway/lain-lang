#include "llvm_bridge.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

// Opaque LLVM-C types
typedef struct LLVMOpaqueContext* LLVMContextRef;
typedef struct LLVMOpaqueModule* LLVMModuleRef;
typedef struct LLVMOpaqueBuilder* LLVMBuilderRef;
typedef struct LLVMOpaqueType* LLVMTypeRef;
typedef struct LLVMOpaqueValue* LLVMValueRef;
typedef struct LLVMOpaqueBasicBlock* LLVMBasicBlockRef;
typedef struct LLVMOpaqueTarget* LLVMTargetRef;
typedef struct LLVMOpaqueTargetMachine* LLVMTargetMachineRef;
typedef struct LLVMOpaquePassBuilderOptions* LLVMPassBuilderOptionsRef;
typedef struct LLVMOpaqueError* LLVMErrorRef;
typedef int LLVMBool;

enum {
  LLVMIntEQ = 32, LLVMIntNE = 33,
  LLVMIntUGT = 34, LLVMIntUGE = 35, LLVMIntULT = 36, LLVMIntULE = 37,
  LLVMIntSGT = 38, LLVMIntSGE = 39, LLVMIntSLT = 40, LLVMIntSLE = 41
};
enum { LLVMCodeGenLevelNone = 0, LLVMCodeGenLevelLess = 1, LLVMCodeGenLevelDefault = 2, LLVMCodeGenLevelAggressive = 3 };
enum { LLVMRelocDefault = 0, LLVMCodeModelDefault = 0 };
enum { LLVMAssemblyFile = 0, LLVMObjectFile = 1 };
enum { LLVMExternalLinkage = 0, LLVMInternalLinkage = 8 };

struct LlvmApi {
  HMODULE dll = nullptr;
  bool loaded = false;

  LLVMContextRef (*ContextCreate)() = nullptr;
  void (*ContextDispose)(LLVMContextRef) = nullptr;
  LLVMModuleRef (*ModuleCreateWithNameInContext)(const char*, LLVMContextRef) = nullptr;
  void (*DisposeModule)(LLVMModuleRef) = nullptr;
  LLVMBuilderRef (*CreateBuilderInContext)(LLVMContextRef) = nullptr;
  void (*DisposeBuilder)(LLVMBuilderRef) = nullptr;
  void (*PositionBuilderAtEnd)(LLVMBuilderRef, LLVMBasicBlockRef) = nullptr;
  LLVMBasicBlockRef (*GetInsertBlock)(LLVMBuilderRef) = nullptr;
  LLVMValueRef (*GetBasicBlockTerminator)(LLVMBasicBlockRef) = nullptr;

  LLVMTypeRef (*VoidTypeInContext)(LLVMContextRef) = nullptr;
  LLVMTypeRef (*Int1TypeInContext)(LLVMContextRef) = nullptr;
  LLVMTypeRef (*Int8TypeInContext)(LLVMContextRef) = nullptr;
  LLVMTypeRef (*Int16TypeInContext)(LLVMContextRef) = nullptr;
  LLVMTypeRef (*Int32TypeInContext)(LLVMContextRef) = nullptr;
  LLVMTypeRef (*Int64TypeInContext)(LLVMContextRef) = nullptr;
  LLVMTypeRef (*FloatTypeInContext)(LLVMContextRef) = nullptr;
  LLVMTypeRef (*DoubleTypeInContext)(LLVMContextRef) = nullptr;
  LLVMTypeRef (*PointerTypeInContext)(LLVMContextRef, unsigned) = nullptr;
  LLVMTypeRef (*ArrayType2)(LLVMTypeRef, uint64_t) = nullptr;
  LLVMTypeRef (*VectorType)(LLVMTypeRef, unsigned) = nullptr;
  LLVMTypeRef (*FunctionType)(LLVMTypeRef, LLVMTypeRef*, unsigned, LLVMBool) = nullptr;

  LLVMValueRef (*ConstInt)(LLVMTypeRef, unsigned long long, LLVMBool) = nullptr;
  LLVMValueRef (*ConstStringInContext2)(LLVMContextRef, const char*, size_t, LLVMBool) = nullptr;
  LLVMValueRef (*AddGlobal)(LLVMModuleRef, LLVMTypeRef, const char*) = nullptr;
  void (*SetInitializer)(LLVMValueRef, LLVMValueRef) = nullptr;
  void (*SetGlobalConstant)(LLVMValueRef, LLVMBool) = nullptr;
  void (*SetLinkage)(LLVMValueRef, int) = nullptr;
  void (*SetAlignment)(LLVMValueRef, unsigned) = nullptr;
  void (*SetThreadLocal)(LLVMValueRef, LLVMBool) = nullptr;
  LLVMValueRef (*GetUndef)(LLVMTypeRef) = nullptr;
  LLVMValueRef (*ConstNull)(LLVMTypeRef) = nullptr;
  unsigned (*LookupIntrinsicID)(const char*, size_t) = nullptr;
  LLVMValueRef (*GetIntrinsicDeclaration)(LLVMModuleRef, unsigned, LLVMTypeRef*, size_t) = nullptr;
  LLVMValueRef (*BuildMemSet)(LLVMBuilderRef, LLVMValueRef, LLVMValueRef, LLVMValueRef, unsigned) = nullptr;
  LLVMValueRef (*BuildInsertElement)(LLVMBuilderRef, LLVMValueRef, LLVMValueRef, LLVMValueRef, const char*) = nullptr;
  LLVMValueRef (*BuildShuffleVector)(LLVMBuilderRef, LLVMValueRef, LLVMValueRef, LLVMValueRef, const char*) = nullptr;

  LLVMValueRef (*AddFunction)(LLVMModuleRef, const char*, LLVMTypeRef) = nullptr;
  LLVMValueRef (*GetParam)(LLVMValueRef, unsigned) = nullptr;
  LLVMBasicBlockRef (*AppendBasicBlockInContext)(LLVMContextRef, LLVMValueRef, const char*) = nullptr;
  LLVMValueRef (*GetFirstInstruction)(LLVMBasicBlockRef) = nullptr;
  void (*PositionBuilderBefore)(LLVMBuilderRef, LLVMValueRef) = nullptr;

  LLVMValueRef (*BuildAlloca)(LLVMBuilderRef, LLVMTypeRef, const char*) = nullptr;
  LLVMValueRef (*BuildArrayAlloca)(LLVMBuilderRef, LLVMTypeRef, LLVMValueRef, const char*) = nullptr;
  LLVMValueRef (*BuildLoad2)(LLVMBuilderRef, LLVMTypeRef, LLVMValueRef, const char*) = nullptr;
  LLVMValueRef (*BuildStore)(LLVMBuilderRef, LLVMValueRef, LLVMValueRef) = nullptr;
  LLVMValueRef (*BuildInBoundsGEP2)(LLVMBuilderRef, LLVMTypeRef, LLVMValueRef, LLVMValueRef*, unsigned, const char*) = nullptr;
  LLVMValueRef (*BuildAdd)(LLVMBuilderRef, LLVMValueRef, LLVMValueRef, const char*) = nullptr;
  LLVMValueRef (*BuildSub)(LLVMBuilderRef, LLVMValueRef, LLVMValueRef, const char*) = nullptr;
  LLVMValueRef (*BuildMul)(LLVMBuilderRef, LLVMValueRef, LLVMValueRef, const char*) = nullptr;
  LLVMValueRef (*BuildUDiv)(LLVMBuilderRef, LLVMValueRef, LLVMValueRef, const char*) = nullptr;
  LLVMValueRef (*BuildSDiv)(LLVMBuilderRef, LLVMValueRef, LLVMValueRef, const char*) = nullptr;
  LLVMValueRef (*BuildURem)(LLVMBuilderRef, LLVMValueRef, LLVMValueRef, const char*) = nullptr;
  LLVMValueRef (*BuildSRem)(LLVMBuilderRef, LLVMValueRef, LLVMValueRef, const char*) = nullptr;
  LLVMValueRef (*BuildAnd)(LLVMBuilderRef, LLVMValueRef, LLVMValueRef, const char*) = nullptr;
  LLVMValueRef (*BuildOr)(LLVMBuilderRef, LLVMValueRef, LLVMValueRef, const char*) = nullptr;
  LLVMValueRef (*BuildXor)(LLVMBuilderRef, LLVMValueRef, LLVMValueRef, const char*) = nullptr;
  LLVMValueRef (*BuildShl)(LLVMBuilderRef, LLVMValueRef, LLVMValueRef, const char*) = nullptr;
  LLVMValueRef (*BuildLShr)(LLVMBuilderRef, LLVMValueRef, LLVMValueRef, const char*) = nullptr;
  LLVMValueRef (*BuildAShr)(LLVMBuilderRef, LLVMValueRef, LLVMValueRef, const char*) = nullptr;
  LLVMValueRef (*BuildICmp)(LLVMBuilderRef, int, LLVMValueRef, LLVMValueRef, const char*) = nullptr;
  LLVMValueRef (*BuildZExt)(LLVMBuilderRef, LLVMValueRef, LLVMTypeRef, const char*) = nullptr;
  LLVMValueRef (*BuildSExt)(LLVMBuilderRef, LLVMValueRef, LLVMTypeRef, const char*) = nullptr;
  LLVMValueRef (*BuildTrunc)(LLVMBuilderRef, LLVMValueRef, LLVMTypeRef, const char*) = nullptr;
  LLVMValueRef (*BuildPtrToInt)(LLVMBuilderRef, LLVMValueRef, LLVMTypeRef, const char*) = nullptr;
  LLVMValueRef (*BuildIntToPtr)(LLVMBuilderRef, LLVMValueRef, LLVMTypeRef, const char*) = nullptr;
  LLVMValueRef (*BuildBitCast)(LLVMBuilderRef, LLVMValueRef, LLVMTypeRef, const char*) = nullptr;
  LLVMValueRef (*BuildCall2)(LLVMBuilderRef, LLVMTypeRef, LLVMValueRef, LLVMValueRef*, unsigned, const char*) = nullptr;
  LLVMValueRef (*BuildBr)(LLVMBuilderRef, LLVMBasicBlockRef) = nullptr;
  LLVMValueRef (*BuildCondBr)(LLVMBuilderRef, LLVMValueRef, LLVMBasicBlockRef, LLVMBasicBlockRef) = nullptr;
  LLVMValueRef (*BuildSwitch)(LLVMBuilderRef, LLVMValueRef, LLVMBasicBlockRef, unsigned) = nullptr;
  void (*AddCase)(LLVMValueRef, LLVMValueRef, LLVMBasicBlockRef) = nullptr;
  LLVMValueRef (*BuildRet)(LLVMBuilderRef, LLVMValueRef) = nullptr;
  LLVMValueRef (*BuildRetVoid)(LLVMBuilderRef) = nullptr;
  LLVMValueRef (*BuildUnreachable)(LLVMBuilderRef) = nullptr;

  void (*InitializeX86TargetInfo)() = nullptr;
  void (*InitializeX86Target)() = nullptr;
  void (*InitializeX86TargetMC)() = nullptr;
  void (*InitializeX86AsmPrinter)() = nullptr;
  void (*InitializeX86AsmParser)() = nullptr;
  char* (*GetDefaultTargetTriple)() = nullptr;
  LLVMBool (*GetTargetFromTriple)(const char*, LLVMTargetRef*, char**) = nullptr;
  LLVMTargetMachineRef (*CreateTargetMachine)(LLVMTargetRef, const char*, const char*, const char*, int, int, int) = nullptr;
  void (*DisposeTargetMachine)(LLVMTargetMachineRef) = nullptr;
  LLVMPassBuilderOptionsRef (*CreatePassBuilderOptions)() = nullptr;
  void (*DisposePassBuilderOptions)(LLVMPassBuilderOptionsRef) = nullptr;
  LLVMErrorRef (*RunPasses)(LLVMModuleRef, const char*, LLVMTargetMachineRef, LLVMPassBuilderOptionsRef) = nullptr;
  void (*ConsumeError)(LLVMErrorRef) = nullptr;
  LLVMBool (*TargetMachineEmitToFile)(LLVMTargetMachineRef, LLVMModuleRef, const char*, int, char**) = nullptr;
  LLVMBool (*PrintModuleToFile)(LLVMModuleRef, const char*, char**) = nullptr;
  void (*DisposeMessage)(char*) = nullptr;

  template <typename T>
  void load_sym(T& fn, const char* name) {
    fn = reinterpret_cast<T>(GetProcAddress(dll, name));
  }

  bool init() {
    if (loaded) return dll != nullptr;
    loaded = true;
    dll = LoadLibraryA("LLVM-C.dll");
    if (!dll) {
      dll = LoadLibraryA("C:\\Users\\jenway\\scoop\\apps\\llvm\\22.1.0\\bin\\LLVM-C.dll");
    }
    if (!dll) return false;
    load_sym(ContextCreate, "LLVMContextCreate");
    load_sym(ContextDispose, "LLVMContextDispose");
    load_sym(ModuleCreateWithNameInContext, "LLVMModuleCreateWithNameInContext");
    load_sym(DisposeModule, "LLVMDisposeModule");
    load_sym(CreateBuilderInContext, "LLVMCreateBuilderInContext");
    load_sym(DisposeBuilder, "LLVMDisposeBuilder");
    load_sym(PositionBuilderAtEnd, "LLVMPositionBuilderAtEnd");
    load_sym(GetInsertBlock, "LLVMGetInsertBlock");
    load_sym(GetBasicBlockTerminator, "LLVMGetBasicBlockTerminator");
    load_sym(VoidTypeInContext, "LLVMVoidTypeInContext");
    load_sym(Int1TypeInContext, "LLVMInt1TypeInContext");
    load_sym(Int8TypeInContext, "LLVMInt8TypeInContext");
    load_sym(Int16TypeInContext, "LLVMInt16TypeInContext");
    load_sym(Int32TypeInContext, "LLVMInt32TypeInContext");
    load_sym(Int64TypeInContext, "LLVMInt64TypeInContext");
    load_sym(FloatTypeInContext, "LLVMFloatTypeInContext");
    load_sym(DoubleTypeInContext, "LLVMDoubleTypeInContext");
    load_sym(PointerTypeInContext, "LLVMPointerTypeInContext");
    load_sym(ArrayType2, "LLVMArrayType2");
    load_sym(VectorType, "LLVMVectorType");
    load_sym(FunctionType, "LLVMFunctionType");
    load_sym(ConstInt, "LLVMConstInt");
    load_sym(ConstStringInContext2, "LLVMConstStringInContext2");
    load_sym(AddGlobal, "LLVMAddGlobal");
    load_sym(SetInitializer, "LLVMSetInitializer");
    load_sym(SetGlobalConstant, "LLVMSetGlobalConstant");
    load_sym(SetLinkage, "LLVMSetLinkage");
    load_sym(SetAlignment, "LLVMSetAlignment");
    load_sym(SetThreadLocal, "LLVMSetThreadLocal");
    load_sym(GetUndef, "LLVMGetUndef");
    load_sym(ConstNull, "LLVMConstNull");
    load_sym(LookupIntrinsicID, "LLVMLookupIntrinsicID");
    load_sym(GetIntrinsicDeclaration, "LLVMGetIntrinsicDeclaration");
    load_sym(BuildMemSet, "LLVMBuildMemSet");
    load_sym(BuildInsertElement, "LLVMBuildInsertElement");
    load_sym(BuildShuffleVector, "LLVMBuildShuffleVector");
    load_sym(AddFunction, "LLVMAddFunction");
    load_sym(GetParam, "LLVMGetParam");
    load_sym(AppendBasicBlockInContext, "LLVMAppendBasicBlockInContext");
    load_sym(GetFirstInstruction, "LLVMGetFirstInstruction");
    load_sym(PositionBuilderBefore, "LLVMPositionBuilderBefore");
    load_sym(BuildAlloca, "LLVMBuildAlloca");
    load_sym(BuildArrayAlloca, "LLVMBuildArrayAlloca");
    load_sym(BuildLoad2, "LLVMBuildLoad2");
    load_sym(BuildStore, "LLVMBuildStore");
    load_sym(BuildInBoundsGEP2, "LLVMBuildInBoundsGEP2");
    load_sym(BuildAdd, "LLVMBuildAdd");
    load_sym(BuildSub, "LLVMBuildSub");
    load_sym(BuildMul, "LLVMBuildMul");
    load_sym(BuildUDiv, "LLVMBuildUDiv");
    load_sym(BuildSDiv, "LLVMBuildSDiv");
    load_sym(BuildURem, "LLVMBuildURem");
    load_sym(BuildSRem, "LLVMBuildSRem");
    load_sym(BuildAnd, "LLVMBuildAnd");
    load_sym(BuildOr, "LLVMBuildOr");
    load_sym(BuildXor, "LLVMBuildXor");
    load_sym(BuildShl, "LLVMBuildShl");
    load_sym(BuildLShr, "LLVMBuildLShr");
    load_sym(BuildAShr, "LLVMBuildAShr");
    load_sym(BuildICmp, "LLVMBuildICmp");
    load_sym(BuildZExt, "LLVMBuildZExt");
    load_sym(BuildSExt, "LLVMBuildSExt");
    load_sym(BuildTrunc, "LLVMBuildTrunc");
    load_sym(BuildPtrToInt, "LLVMBuildPtrToInt");
    load_sym(BuildIntToPtr, "LLVMBuildIntToPtr");
    load_sym(BuildBitCast, "LLVMBuildBitCast");
    load_sym(BuildCall2, "LLVMBuildCall2");
    load_sym(BuildBr, "LLVMBuildBr");
    load_sym(BuildCondBr, "LLVMBuildCondBr");
    load_sym(BuildSwitch, "LLVMBuildSwitch");
    load_sym(AddCase, "LLVMAddCase");
    load_sym(BuildRet, "LLVMBuildRet");
    load_sym(BuildRetVoid, "LLVMBuildRetVoid");
    load_sym(BuildUnreachable, "LLVMBuildUnreachable");
    load_sym(InitializeX86TargetInfo, "LLVMInitializeX86TargetInfo");
    load_sym(InitializeX86Target, "LLVMInitializeX86Target");
    load_sym(InitializeX86TargetMC, "LLVMInitializeX86TargetMC");
    load_sym(InitializeX86AsmPrinter, "LLVMInitializeX86AsmPrinter");
    load_sym(InitializeX86AsmParser, "LLVMInitializeX86AsmParser");
    load_sym(GetDefaultTargetTriple, "LLVMGetDefaultTargetTriple");
    load_sym(GetTargetFromTriple, "LLVMGetTargetFromTriple");
    load_sym(CreateTargetMachine, "LLVMCreateTargetMachine");
    load_sym(DisposeTargetMachine, "LLVMDisposeTargetMachine");
    load_sym(CreatePassBuilderOptions, "LLVMCreatePassBuilderOptions");
    load_sym(DisposePassBuilderOptions, "LLVMDisposePassBuilderOptions");
    load_sym(RunPasses, "LLVMRunPasses");
    load_sym(ConsumeError, "LLVMConsumeError");
    load_sym(TargetMachineEmitToFile, "LLVMTargetMachineEmitToFile");
    load_sym(PrintModuleToFile, "LLVMPrintModuleToFile");
    load_sym(DisposeMessage, "LLVMDisposeMessage");
    return ContextCreate && ModuleCreateWithNameInContext && RunPasses && TargetMachineEmitToFile;
  }
};

static LlvmApi g_llvm;

struct ProcEntry {
  LLVMValueRef fn = nullptr;
  LLVMTypeRef fn_ty = nullptr;
  LLVMTypeRef ret_ty = nullptr;
  std::vector<LLVMTypeRef> param_tys;
  bool is_extern = false;
  std::string name;
};

struct IfFrame {
  LLVMBasicBlockRef then_bb = nullptr;
  LLVMBasicBlockRef else_bb = nullptr;
  LLVMBasicBlockRef merge_bb = nullptr;
  bool has_else = false;
  uint64_t yield_dst = 0;
  uint64_t ty_kind = 0;
  uint64_t ty_bits = 0;
};

struct LoopFrame {
  LLVMBasicBlockRef head_bb = nullptr;
  LLVMBasicBlockRef exit_bb = nullptr;
  uint64_t yield_dst = 0;
  uint64_t ty_kind = 0;
  uint64_t ty_bits = 0;
};

struct SwitchFrame {
  LLVMValueRef sw_inst = nullptr;
  LLVMBasicBlockRef default_bb = nullptr;
  LLVMBasicBlockRef merge_bb = nullptr;
  bool has_default = false;
  uint64_t yield_dst = 0;
  uint64_t ty_kind = 0;
  uint64_t ty_bits = 0;
};

struct LainLlvmBridge {
  LLVMContextRef ctx = nullptr;
  LLVMModuleRef mod = nullptr;
  LLVMBuilderRef builder = nullptr;
  LLVMBuilderRef entry_builder = nullptr;

  std::vector<LLVMValueRef> globals;
  std::vector<ProcEntry> procs;

  // Per-proc state
  uint64_t cur_proc_idx = 0;
  uint64_t loop_depth = 0;
  LLVMBasicBlockRef entry_bb = nullptr;
  std::vector<LLVMValueRef> slot_allocas;
  std::vector<LLVMTypeRef> slot_tys;
  std::vector<IfFrame> if_stack;
  std::vector<LoopFrame> loop_stack;
  std::vector<SwitchFrame> switch_stack;
  std::vector<int> yield_kind_stack; // 1 = if, 2 = switch

  ~LainLlvmBridge() {
    if (entry_builder) g_llvm.DisposeBuilder(entry_builder);
    if (builder) g_llvm.DisposeBuilder(builder);
    if (mod) g_llvm.DisposeModule(mod);
    if (ctx) g_llvm.ContextDispose(ctx);
  }

  LLVMTypeRef i1_ty() { return g_llvm.Int1TypeInContext(ctx); }
  LLVMTypeRef i8_ty() { return g_llvm.Int8TypeInContext(ctx); }
  LLVMTypeRef i32_ty() { return g_llvm.Int32TypeInContext(ctx); }
  LLVMTypeRef i64_ty() { return g_llvm.Int64TypeInContext(ctx); }
  LLVMTypeRef ptr_ty() { return g_llvm.PointerTypeInContext(ctx, 0); }

  LLVMTypeRef to_llvm_ty(uint64_t kind, uint64_t bits, bool ext_ptr = false) {
    if (kind == LAIN_TY_VOID) return g_llvm.VoidTypeInContext(ctx);
    if (kind == LAIN_TY_BITS) return i64_ty();
    if (kind == LAIN_TY_FLOAT) return bits == 32 ? g_llvm.FloatTypeInContext(ctx) : g_llvm.DoubleTypeInContext(ctx);
    if (kind == LAIN_TY_VEC) return g_llvm.VectorType(i8_ty(), static_cast<unsigned>(bits / 8));
    return ext_ptr ? ptr_ty() : i64_ty();
  }

  LLVMValueRef get_or_create_slot(uint64_t vid, LLVMTypeRef ty) {
    if (vid == 0 || vid >= slot_allocas.size()) return nullptr;
    if (!slot_allocas[vid]) {
      LLVMValueRef first = g_llvm.GetFirstInstruction(entry_bb);
      if (first) g_llvm.PositionBuilderBefore(entry_builder, first);
      else g_llvm.PositionBuilderAtEnd(entry_builder, entry_bb);
      slot_allocas[vid] = g_llvm.BuildAlloca(entry_builder, ty, ("v" + std::to_string(vid)).c_str());
      slot_tys[vid] = ty;
    }
    return slot_allocas[vid];
  }

  LLVMValueRef load_val(uint64_t vid, LLVMTypeRef expected_ty = nullptr) {
    if (vid == 0) {
      LLVMTypeRef t = expected_ty ? expected_ty : i64_ty();
      return g_llvm.ConstInt(t, 0, 0);
    }
    LLVMTypeRef sty = slot_tys[vid] ? slot_tys[vid] : i64_ty();
    LLVMValueRef al = get_or_create_slot(vid, sty);
    LLVMValueRef v = g_llvm.BuildLoad2(builder, sty, al, "ld");
    if (expected_ty && expected_ty != sty) {
      if (expected_ty == i1_ty() && sty == i64_ty()) return g_llvm.BuildTrunc(builder, v, i1_ty(), "tr1");
      if (expected_ty == ptr_ty() && sty == i64_ty()) return g_llvm.BuildIntToPtr(builder, v, ptr_ty(), "i2p");
      if (expected_ty == i64_ty() && sty == ptr_ty()) return g_llvm.BuildPtrToInt(builder, v, i64_ty(), "p2i");
    }
    return v;
  }

  void store_val(uint64_t vid, LLVMValueRef v, LLVMTypeRef ty) {
    if (vid == 0 || !v) return;
    LLVMValueRef al = get_or_create_slot(vid, ty);
    if (slot_tys[vid] == i64_ty() && ty == i1_ty()) {
      v = g_llvm.BuildZExt(builder, v, i64_ty(), "zx");
    } else if (slot_tys[vid] == i64_ty() && ty == ptr_ty()) {
      v = g_llvm.BuildPtrToInt(builder, v, i64_ty(), "p2i");
    }
    g_llvm.BuildStore(builder, v, al);
  }

  bool has_terminator() {
    LLVMBasicBlockRef cur = g_llvm.GetInsertBlock(builder);
    return cur && g_llvm.GetBasicBlockTerminator(cur) != nullptr;
  }

  void ensure_br(LLVMBasicBlockRef target) {
    if (!has_terminator()) g_llvm.BuildBr(builder, target);
  }
};

extern "C" {

LainLlvmBridge* lain_llvm_create(const char* mod_name, uint64_t mod_name_len) {
  if (!g_llvm.init()) return nullptr;
  auto* b = new LainLlvmBridge();
  std::string mname(mod_name ? mod_name : "lain_mod", mod_name_len);
  b->ctx = g_llvm.ContextCreate();
  b->mod = g_llvm.ModuleCreateWithNameInContext(mname.c_str(), b->ctx);
  b->builder = g_llvm.CreateBuilderInContext(b->ctx);
  b->entry_builder = g_llvm.CreateBuilderInContext(b->ctx);
  return b;
}

void lain_llvm_destroy(LainLlvmBridge* b) {
  delete b;
}

uint64_t lain_llvm_add_data(
    LainLlvmBridge* b,
    const char* name, uint64_t name_len,
    const uint8_t* bytes, uint64_t len,
    uint64_t is_mut) {
  std::string gname("d_");
  gname += std::to_string(b->globals.size());
  if (name && name_len > 0) {
    gname += "_";
    gname.append(name, name_len);
  }
  LLVMTypeRef arr_ty = g_llvm.ArrayType2(b->i8_ty(), len > 0 ? len : 1);
  LLVMValueRef gv = g_llvm.AddGlobal(b->mod, arr_ty, gname.c_str());
  std::string buf(reinterpret_cast<const char*>(bytes), len);
  if (len == 0) buf.push_back('\0');
  LLVMValueRef init = g_llvm.ConstStringInContext2(b->ctx, buf.data(), buf.size(), 1);
  g_llvm.SetInitializer(gv, init);
  g_llvm.SetGlobalConstant(gv, is_mut ? 0 : 1);
  g_llvm.SetLinkage(gv, LLVMInternalLinkage);
  g_llvm.SetAlignment(gv, 8);
  if (is_mut && name && ((name_len == 10 && std::memcmp(name, "_eff_state", 10) == 0) || (name_len >= 5 && std::memcmp(name, "_tls_", 5) == 0)) && g_llvm.SetThreadLocal) {
    g_llvm.SetThreadLocal(gv, 1);
  }
  uint64_t id = b->globals.size();
  b->globals.push_back(gv);
  return id;
}

uint64_t lain_llvm_declare_proc(
    LainLlvmBridge* b,
    const char* name, uint64_t name_len,
    uint64_t is_extern,
    uint64_t ret_kind, uint64_t ret_bits,
    const uint64_t* param_kinds, const uint64_t* param_bits, uint64_t param_count) {
  ProcEntry pe;
  pe.is_extern = (is_extern != 0);
  if (pe.is_extern && name && name_len > 0) {
    pe.name.assign(name, name_len);
  } else {
    pe.name = "p_" + std::to_string(b->procs.size());
  }
  bool ext_ptr = pe.is_extern && pe.name.rfind("lain_", 0) != 0;
  pe.ret_ty = b->to_llvm_ty(ret_kind, ret_bits, ext_ptr);
  for (uint64_t i = 0; i < param_count; ++i) {
    pe.param_tys.push_back(b->to_llvm_ty(param_kinds[i], param_bits[i], ext_ptr));
  }
  pe.fn_ty = g_llvm.FunctionType(
      pe.ret_ty,
      pe.param_tys.empty() ? nullptr : pe.param_tys.data(),
      static_cast<unsigned>(pe.param_tys.size()),
      0);
  pe.fn = g_llvm.AddFunction(b->mod, pe.name.c_str(), pe.fn_ty);
  if (!pe.is_extern) g_llvm.SetLinkage(pe.fn, LLVMInternalLinkage);
  uint64_t id = b->procs.size();
  b->procs.push_back(std::move(pe));
  return id;
}

void lain_llvm_begin_proc(LainLlvmBridge* b, uint64_t proc_idx, uint64_t val_count) {
  b->cur_proc_idx = proc_idx;
  b->loop_depth = 0;
  b->slot_allocas.assign(val_count + 1, nullptr);
  b->slot_tys.assign(val_count + 1, nullptr);
  b->if_stack.clear();
  b->loop_stack.clear();
  b->switch_stack.clear();
  b->yield_kind_stack.clear();

  ProcEntry& pe = b->procs[proc_idx];
  b->entry_bb = g_llvm.AppendBasicBlockInContext(b->ctx, pe.fn, "entry");
  g_llvm.PositionBuilderAtEnd(b->builder, b->entry_bb);

  for (uint64_t i = 0; i < pe.param_tys.size(); ++i) {
    LLVMValueRef p = g_llvm.GetParam(pe.fn, static_cast<unsigned>(i));
    b->store_val(i + 1, p, pe.param_tys[i]);
  }
}

void lain_llvm_emit_inst(
    LainLlvmBridge* b,
    uint64_t op,
    uint64_t ty_kind, uint64_t ty_bits,
    uint64_t dst, uint64_t a, uint64_t cb, uint64_t cc,
    uint64_t imm, uint64_t aux,
    const uint64_t* call_args, uint64_t call_argc) {
  // Control-flow ops can create/switch blocks even if previous block was terminated
  if (op == 70) { // If
    LLVMValueRef cond_i64 = b->load_val(a);
    LLVMValueRef cond = g_llvm.BuildICmp(b->builder, LLVMIntNE, cond_i64, g_llvm.ConstInt(b->i64_ty(), 0, 0), "ifcond");
    LLVMValueRef fn = b->procs[b->cur_proc_idx].fn;
    IfFrame fr;
    fr.then_bb = g_llvm.AppendBasicBlockInContext(b->ctx, fn, "then");
    fr.else_bb = g_llvm.AppendBasicBlockInContext(b->ctx, fn, "else");
    fr.merge_bb = g_llvm.AppendBasicBlockInContext(b->ctx, fn, "endif");
    fr.yield_dst = dst;
    fr.ty_kind = ty_kind;
    fr.ty_bits = ty_bits;
    g_llvm.BuildCondBr(b->builder, cond, fr.then_bb, fr.else_bb);
    g_llvm.PositionBuilderAtEnd(b->builder, fr.then_bb);
    b->if_stack.push_back(fr);
    b->yield_kind_stack.push_back(1);
    return;
  }
  if (op == 71) { // Else
    IfFrame& fr = b->if_stack.back();
    b->ensure_br(fr.merge_bb);
    fr.has_else = true;
    g_llvm.PositionBuilderAtEnd(b->builder, fr.else_bb);
    return;
  }
  if (op == 72) { // EndIf
    IfFrame fr = b->if_stack.back();
    b->if_stack.pop_back();
    if (!b->yield_kind_stack.empty()) b->yield_kind_stack.pop_back();
    b->ensure_br(fr.merge_bb);
    if (!fr.has_else) {
      g_llvm.PositionBuilderAtEnd(b->builder, fr.else_bb);
      g_llvm.BuildBr(b->builder, fr.merge_bb);
    }
    g_llvm.PositionBuilderAtEnd(b->builder, fr.merge_bb);
    return;
  }
  if (op == 73) { // Loop
    LLVMValueRef fn = b->procs[b->cur_proc_idx].fn;
    LoopFrame fr;
    fr.head_bb = g_llvm.AppendBasicBlockInContext(b->ctx, fn, "loop");
    fr.exit_bb = g_llvm.AppendBasicBlockInContext(b->ctx, fn, "endloop");
    fr.yield_dst = dst;
    fr.ty_kind = ty_kind;
    fr.ty_bits = ty_bits;
    b->ensure_br(fr.head_bb);
    g_llvm.PositionBuilderAtEnd(b->builder, fr.head_bb);
    b->loop_stack.push_back(fr);
    b->loop_depth++;
    return;
  }
  if (op == 74) { // EndLoop
    LoopFrame fr = b->loop_stack.back();
    b->loop_stack.pop_back();
    if (b->loop_depth > 0) b->loop_depth--;
    b->ensure_br(fr.head_bb);
    g_llvm.PositionBuilderAtEnd(b->builder, fr.exit_bb);
    return;
  }
  if (op == 75) { // Switch
    LLVMValueRef sel = b->load_val(a);
    if (cb > 0 && cb < 64) {
      uint64_t mask = (1ULL << cb) - 1ULL;
      sel = g_llvm.BuildAnd(b->builder, sel, g_llvm.ConstInt(b->i64_ty(), mask, 0), "swm");
    }
    LLVMValueRef fn = b->procs[b->cur_proc_idx].fn;
    SwitchFrame fr;
    fr.default_bb = g_llvm.AppendBasicBlockInContext(b->ctx, fn, "swdef");
    fr.merge_bb = g_llvm.AppendBasicBlockInContext(b->ctx, fn, "endsw");
    fr.yield_dst = dst;
    fr.ty_kind = ty_kind;
    fr.ty_bits = ty_bits;
    fr.sw_inst = g_llvm.BuildSwitch(b->builder, sel, fr.default_bb, 8);
    LLVMBasicBlockRef dead_bb = g_llvm.AppendBasicBlockInContext(b->ctx, fn, "swdead");
    g_llvm.PositionBuilderAtEnd(b->builder, dead_bb);
    b->switch_stack.push_back(fr);
    b->yield_kind_stack.push_back(2);
    return;
  }
  if (op == 76) { // Case
    SwitchFrame& fr = b->switch_stack.back();
    b->ensure_br(fr.merge_bb);
    LLVMValueRef fn = b->procs[b->cur_proc_idx].fn;
    LLVMBasicBlockRef cbb = g_llvm.AppendBasicBlockInContext(b->ctx, fn, "case");
    g_llvm.AddCase(fr.sw_inst, g_llvm.ConstInt(b->i64_ty(), imm, 0), cbb);
    g_llvm.PositionBuilderAtEnd(b->builder, cbb);
    return;
  }
  if (op == 77) { // Default
    SwitchFrame& fr = b->switch_stack.back();
    b->ensure_br(fr.merge_bb);
    fr.has_default = true;
    g_llvm.PositionBuilderAtEnd(b->builder, fr.default_bb);
    return;
  }
  if (op == 78) { // EndSwitch
    SwitchFrame fr = b->switch_stack.back();
    b->switch_stack.pop_back();
    if (!b->yield_kind_stack.empty()) b->yield_kind_stack.pop_back();
    b->ensure_br(fr.merge_bb);
    if (!fr.has_default) {
      g_llvm.PositionBuilderAtEnd(b->builder, fr.default_bb);
      g_llvm.BuildBr(b->builder, fr.merge_bb);
    }
    g_llvm.PositionBuilderAtEnd(b->builder, fr.merge_bb);
    return;
  }

  if (b->has_terminator()) return;

  if (op == 0) { // Const
    b->store_val(dst, g_llvm.ConstInt(b->i64_ty(), imm, 0), b->i64_ty());
  } else if (op == 1) { // SymAddr
    if (aux == 0 && a < b->globals.size()) {
      LLVMValueRef p2i = g_llvm.BuildPtrToInt(b->builder, b->globals[a], b->i64_ty(), "sym");
      b->store_val(dst, p2i, b->i64_ty());
    } else if (aux == 1 && a < b->procs.size()) {
      LLVMValueRef p2i = g_llvm.BuildPtrToInt(b->builder, b->procs[a].fn, b->i64_ty(), "fnptr");
      b->store_val(dst, p2i, b->i64_ty());
    } else {
      b->store_val(dst, g_llvm.ConstInt(b->i64_ty(), 0, 0), b->i64_ty());
    }
  } else if (op >= 10 && op <= 22) { // Arith & bitwise
    LLVMValueRef lv = b->load_val(a);
    LLVMValueRef rv = b->load_val(cb);
    LLVMValueRef res = nullptr;
    switch (op) {
      case 10: res = g_llvm.BuildAdd(b->builder, lv, rv, "add"); break;
      case 11: res = g_llvm.BuildSub(b->builder, lv, rv, "sub"); break;
      case 12: res = g_llvm.BuildMul(b->builder, lv, rv, "mul"); break;
      case 13: res = g_llvm.BuildUDiv(b->builder, lv, rv, "udiv"); break;
      case 14: res = g_llvm.BuildSDiv(b->builder, lv, rv, "sdiv"); break;
      case 15: res = g_llvm.BuildURem(b->builder, lv, rv, "urem"); break;
      case 16: res = g_llvm.BuildSRem(b->builder, lv, rv, "srem"); break;
      case 17: res = g_llvm.BuildAnd(b->builder, lv, rv, "and"); break;
      case 18: res = g_llvm.BuildOr(b->builder, lv, rv, "or"); break;
      case 19: res = g_llvm.BuildXor(b->builder, lv, rv, "xor"); break;
      case 20: res = g_llvm.BuildShl(b->builder, lv, rv, "shl"); break;
      case 21: res = g_llvm.BuildLShr(b->builder, lv, rv, "lshr"); break;
      case 22: res = g_llvm.BuildAShr(b->builder, lv, rv, "ashr"); break;
    }
    b->store_val(dst, res, b->i64_ty());
  } else if (op >= 30 && op <= 39) { // Cmp
    LLVMValueRef lv = b->load_val(a);
    LLVMValueRef rv = b->load_val(cb);
    int pred = LLVMIntEQ;
    switch (op) {
      case 30: pred = LLVMIntEQ; break;
      case 31: pred = LLVMIntNE; break;
      case 32: pred = LLVMIntULT; break;
      case 33: pred = LLVMIntULE; break;
      case 34: pred = LLVMIntUGT; break;
      case 35: pred = LLVMIntUGE; break;
      case 36: pred = LLVMIntSLT; break;
      case 37: pred = LLVMIntSLE; break;
      case 38: pred = LLVMIntSGT; break;
      case 39: pred = LLVMIntSGE; break;
    }
    LLVMValueRef cmp = g_llvm.BuildICmp(b->builder, pred, lv, rv, "cmp");
    LLVMValueRef z = g_llvm.BuildZExt(b->builder, cmp, b->i64_ty(), "cmp64");
    b->store_val(dst, z, b->i64_ty());
  } else if (op >= 40 && op <= 43) { // Bitcast, Zext, Sext, Trunc
    LLVMValueRef v = b->load_val(a);
    b->store_val(dst, v, b->i64_ty());
  } else if (op == 44) { // Ctz
    LLVMValueRef x = g_llvm.BuildTrunc(b->builder, b->load_val(a), b->i32_ty(), "x32");
    unsigned id = g_llvm.LookupIntrinsicID("llvm.ctz", 8);
    LLVMTypeRef it = b->i32_ty();
    LLVMValueRef ctz_fn = g_llvm.GetIntrinsicDeclaration(b->mod, id, &it, 1);
    LLVMValueRef cargs[2] = { x, g_llvm.ConstInt(b->i1_ty(), 0, 0) };
    LLVMTypeRef fty = g_llvm.FunctionType(b->i32_ty(), (LLVMTypeRef[]){ b->i32_ty(), b->i1_ty() }, 2, 0);
    LLVMValueRef r32 = g_llvm.BuildCall2(b->builder, fty, ctz_fn, cargs, 2, "ctz");
    b->store_val(dst, g_llvm.BuildZExt(b->builder, r32, b->i64_ty(), "ctz64"), b->i64_ty());
  } else if (op == 50) { // Alloca
    uint64_t tbytes = (ty_bits + 7) / 8;
    if (tbytes == 0) tbytes = 8;
    uint64_t bytes = imm * tbytes;
    if (bytes == 0) bytes = 8;
    LLVMValueRef first = g_llvm.GetFirstInstruction(b->entry_bb);
    if (first) g_llvm.PositionBuilderBefore(b->entry_builder, first);
    else g_llvm.PositionBuilderAtEnd(b->entry_builder, b->entry_bb);
    LLVMTypeRef arr_ty = g_llvm.ArrayType2(b->i8_ty(), bytes);
    LLVMValueRef al = g_llvm.BuildAlloca(b->entry_builder, arr_ty, "alloca");
    g_llvm.SetAlignment(al, 8);
    if (g_llvm.BuildMemSet) {
      g_llvm.BuildMemSet(b->builder, al, g_llvm.ConstInt(b->i8_ty(), 0, 0), g_llvm.ConstInt(b->i64_ty(), bytes, 0), 8);
    }
    LLVMValueRef p2i = g_llvm.BuildPtrToInt(b->builder, al, b->i64_ty(), "a2i");
    b->store_val(dst, p2i, b->i64_ty());
  } else if (op == 51) { // Lea
    LLVMValueRef base = b->load_val(a);
    LLVMValueRef off = g_llvm.ConstInt(b->i64_ty(), imm, 0);
    if (cb != 0 && cc != 0) {
      LLVMValueRef idx = b->load_val(cb);
      LLVMValueRef scaled = g_llvm.BuildMul(b->builder, idx, g_llvm.ConstInt(b->i64_ty(), cc, 0), "sc");
      off = g_llvm.BuildAdd(b->builder, off, scaled, "off");
    }
    LLVMValueRef res = g_llvm.BuildAdd(b->builder, base, off, "lea");
    b->store_val(dst, res, b->i64_ty());
  } else if (op == 52) { // Load
    LLVMValueRef addr = b->load_val(a);
    LLVMValueRef p = g_llvm.BuildIntToPtr(b->builder, addr, b->ptr_ty(), "lp");
    if (ty_kind == LAIN_TY_VEC && ty_bits == 128) {
      LLVMTypeRef vty = g_llvm.VectorType(b->i8_ty(), 16);
      LLVMValueRef v = g_llvm.BuildLoad2(b->builder, vty, p, "vld");
      g_llvm.SetAlignment(v, 1);
      b->store_val(dst, v, vty);
    } else {
      uint64_t bytes = (ty_bits + 7) / 8;
      LLVMTypeRef lt = b->i64_ty();
      if (bytes == 1) lt = b->i8_ty();
      else if (bytes == 2) lt = g_llvm.Int16TypeInContext(b->ctx);
      else if (bytes == 4) lt = b->i32_ty();
      LLVMValueRef v = g_llvm.BuildLoad2(b->builder, lt, p, "ldv");
      g_llvm.SetAlignment(v, 1);
      if (lt != b->i64_ty()) v = g_llvm.BuildZExt(b->builder, v, b->i64_ty(), "ld64");
      b->store_val(dst, v, b->i64_ty());
    }
  } else if (op == 53) { // Store
    LLVMValueRef addr = b->load_val(cb);
    LLVMValueRef p = g_llvm.BuildIntToPtr(b->builder, addr, b->ptr_ty(), "sp");
    if (ty_kind == LAIN_TY_VEC && ty_bits == 128) {
      LLVMTypeRef vty = g_llvm.VectorType(b->i8_ty(), 16);
      LLVMValueRef val = b->load_val(a, vty);
      LLVMValueRef st = g_llvm.BuildStore(b->builder, val, p);
      g_llvm.SetAlignment(st, 1);
    } else {
      LLVMValueRef val = b->load_val(a);
      uint64_t bytes = (ty_bits + 7) / 8;
      LLVMTypeRef st = b->i64_ty();
      if (bytes == 1) st = b->i8_ty();
      else if (bytes == 2) st = g_llvm.Int16TypeInContext(b->ctx);
      else if (bytes == 4) st = b->i32_ty();
      if (st != b->i64_ty()) val = g_llvm.BuildTrunc(b->builder, val, st, "sttr");
      LLVMValueRef st_inst = g_llvm.BuildStore(b->builder, val, p);
      g_llvm.SetAlignment(st_inst, 1);
    }
  } else if (op == 60) { // Call
    ProcEntry& callee = b->procs[a];
    std::vector<LLVMValueRef> args;
    for (uint64_t i = 0; i < call_argc; ++i) {
      LLVMTypeRef pt = i < callee.param_tys.size() ? callee.param_tys[i] : b->i64_ty();
      args.push_back(b->load_val(call_args[i], pt));
    }
    LLVMValueRef r = g_llvm.BuildCall2(
        b->builder, callee.fn_ty, callee.fn,
        args.empty() ? nullptr : args.data(),
        static_cast<unsigned>(args.size()),
        dst != 0 ? "call" : "");
    if (dst != 0) b->store_val(dst, r, callee.ret_ty);
  } else if (op == 61) { // CallIndirect
    LLVMValueRef fp = g_llvm.BuildIntToPtr(b->builder, b->load_val(a), b->ptr_ty(), "fnp");
    LLVMTypeRef rt = b->to_llvm_ty(ty_kind, ty_bits);
    std::vector<LLVMTypeRef> ptys(call_argc, b->i64_ty());
    std::vector<LLVMValueRef> args;
    for (uint64_t i = 0; i < call_argc; ++i) {
      args.push_back(b->load_val(call_args[i], b->i64_ty()));
    }
    LLVMTypeRef fty = g_llvm.FunctionType(rt, ptys.empty() ? nullptr : ptys.data(), static_cast<unsigned>(ptys.size()), 0);
    LLVMValueRef r = g_llvm.BuildCall2(b->builder, fty, fp, args.empty() ? nullptr : args.data(), static_cast<unsigned>(args.size()), dst != 0 ? "icall" : "");
    if (dst != 0) b->store_val(dst, r, rt);
  } else if (op == 80) { // Yield
    if (a != 0 && !b->yield_kind_stack.empty()) {
      int kind = b->yield_kind_stack.back();
      uint64_t ydst = 0;
      if (kind == 1 && !b->if_stack.empty()) ydst = b->if_stack.back().yield_dst;
      else if (kind == 2 && !b->switch_stack.empty()) ydst = b->switch_stack.back().yield_dst;
      if (ydst != 0) {
        LLVMValueRef v = b->load_val(a);
        b->store_val(ydst, v, b->i64_ty());
      }
    }
  } else if (op == 81) { // Break
    if (!b->loop_stack.empty()) {
      LoopFrame& fr = b->loop_stack.back();
      if (cb != 0 && fr.yield_dst != 0) {
        LLVMValueRef v = b->load_val(cb);
        b->store_val(fr.yield_dst, v, b->i64_ty());
      }
      g_llvm.BuildBr(b->builder, fr.exit_bb);
    }
  } else if (op == 82) { // Continue
    if (!b->loop_stack.empty()) {
      g_llvm.BuildBr(b->builder, b->loop_stack.back().head_bb);
    }
  } else if (op == 83) { // Return
    LLVMTypeRef rt = b->procs[b->cur_proc_idx].ret_ty;
    if (rt == g_llvm.VoidTypeInContext(b->ctx)) {
      g_llvm.BuildRetVoid(b->builder);
    } else {
      g_llvm.BuildRet(b->builder, b->load_val(a, rt));
    }
  } else if (op == 84) { // Unreachable
    g_llvm.BuildUnreachable(b->builder);
  } else if (op == 90) { // VecSplat
    LLVMTypeRef vty = g_llvm.VectorType(b->i8_ty(), 16);
    LLVMValueRef scalar = g_llvm.BuildTrunc(b->builder, b->load_val(a), b->i8_ty(), "sb");
    LLVMValueRef ins = g_llvm.BuildInsertElement(b->builder, g_llvm.GetUndef(vty), scalar, g_llvm.ConstInt(b->i32_ty(), 0, 0), "ins");
    LLVMValueRef mask = g_llvm.ConstNull(g_llvm.VectorType(b->i32_ty(), 16));
    LLVMValueRef splat = g_llvm.BuildShuffleVector(b->builder, ins, g_llvm.GetUndef(vty), mask, "splat");
    b->store_val(dst, splat, vty);
  } else if (op == 91) { // VecLoad
    LLVMTypeRef vty = g_llvm.VectorType(b->i8_ty(), 16);
    LLVMValueRef p = g_llvm.BuildIntToPtr(b->builder, b->load_val(a), b->ptr_ty(), "vp");
    LLVMValueRef v = g_llvm.BuildLoad2(b->builder, vty, p, "vld");
    g_llvm.SetAlignment(v, 1);
    b->store_val(dst, v, vty);
  } else if (op == 92) { // VecEqMask
    LLVMTypeRef vty = g_llvm.VectorType(b->i8_ty(), 16);
    LLVMValueRef va = b->load_val(a, vty);
    LLVMValueRef vb = b->load_val(cb, vty);
    LLVMValueRef cmp = g_llvm.BuildICmp(b->builder, LLVMIntEQ, va, vb, "veq");
    LLVMValueRef m16 = g_llvm.BuildBitCast(b->builder, cmp, g_llvm.Int16TypeInContext(b->ctx), "m16");
    LLVMValueRef m64 = g_llvm.BuildZExt(b->builder, m16, b->i64_ty(), "m64");
    b->store_val(dst, m64, b->i64_ty());
  } else if (op == 93 || op == 94 || op == 95) { // VecAnd, VecOr, VecXor
    LLVMTypeRef vty = g_llvm.VectorType(b->i8_ty(), 16);
    LLVMValueRef va = b->load_val(a, vty);
    LLVMValueRef vb = b->load_val(cb, vty);
    LLVMValueRef r = op == 93 ? g_llvm.BuildAnd(b->builder, va, vb, "vand")
                   : (op == 94 ? g_llvm.BuildOr(b->builder, va, vb, "vor")
                               : g_llvm.BuildXor(b->builder, va, vb, "vxor"));
    b->store_val(dst, r, vty);
  }
}

void lain_llvm_end_proc(LainLlvmBridge* b) {
  if (!b->has_terminator()) {
    LLVMTypeRef rt = b->procs[b->cur_proc_idx].ret_ty;
    if (rt == g_llvm.VoidTypeInContext(b->ctx)) {
      g_llvm.BuildRetVoid(b->builder);
    } else {
      g_llvm.BuildRet(b->builder, g_llvm.ConstInt(rt, 0, 0));
    }
  }
}

void lain_llvm_add_main_wrapper(LainLlvmBridge* b, uint64_t entry_proc_idx) {
  if (entry_proc_idx >= b->procs.size()) return;
  LLVMTypeRef main_ty = g_llvm.FunctionType(b->i64_ty(), nullptr, 0, 0);
  LLVMValueRef main_fn = g_llvm.AddFunction(b->mod, "lain_entry", main_ty);
  LLVMBasicBlockRef bb = g_llvm.AppendBasicBlockInContext(b->ctx, main_fn, "entry");
  g_llvm.PositionBuilderAtEnd(b->builder, bb);
  ProcEntry& ep = b->procs[entry_proc_idx];
  LLVMValueRef r = g_llvm.BuildCall2(b->builder, ep.fn_ty, ep.fn, nullptr, 0, "rv");
  if (ep.ret_ty == g_llvm.VoidTypeInContext(b->ctx)) {
    g_llvm.BuildRet(b->builder, g_llvm.ConstInt(b->i64_ty(), 0, 0));
  } else {
    g_llvm.BuildRet(b->builder, r);
  }
}

static LLVMTargetMachineRef create_host_tm(uint64_t opt_level) {
  g_llvm.InitializeX86TargetInfo();
  g_llvm.InitializeX86Target();
  g_llvm.InitializeX86TargetMC();
  g_llvm.InitializeX86AsmPrinter();
  g_llvm.InitializeX86AsmParser();

  char* triple = g_llvm.GetDefaultTargetTriple();
  LLVMTargetRef target = nullptr;
  char* err = nullptr;
  if (g_llvm.GetTargetFromTriple(triple, &target, &err) != 0) {
    if (err) g_llvm.DisposeMessage(err);
    g_llvm.DisposeMessage(triple);
    return nullptr;
  }
  int lvl = opt_level >= 2 ? LLVMCodeGenLevelDefault : LLVMCodeGenLevelNone;
  LLVMTargetMachineRef tm = g_llvm.CreateTargetMachine(
      target, triple, "generic", "", lvl, LLVMRelocDefault, LLVMCodeModelDefault);
  g_llvm.DisposeMessage(triple);
  return tm;
}

static void run_opt_passes(LLVMModuleRef mod, LLVMTargetMachineRef tm, uint64_t opt_level) {
  const char* pipeline = opt_level >= 2 ? "default<O2>" : "mem2reg";
  LLVMPassBuilderOptionsRef opts = g_llvm.CreatePassBuilderOptions();
  LLVMErrorRef err = g_llvm.RunPasses(mod, pipeline, tm, opts);
  if (err) g_llvm.ConsumeError(err);
  g_llvm.DisposePassBuilderOptions(opts);
}

uint64_t lain_llvm_emit_obj(LainLlvmBridge* b, const char* out_path, uint64_t out_len, uint64_t opt_level) {
  LLVMTargetMachineRef tm = create_host_tm(opt_level);
  if (!tm) return 0;
  run_opt_passes(b->mod, tm, opt_level);
  std::string path(out_path, out_len);
  char* err = nullptr;
  LLVMBool fail = g_llvm.TargetMachineEmitToFile(tm, b->mod, path.c_str(), LLVMObjectFile, &err);
  if (err) g_llvm.DisposeMessage(err);
  g_llvm.DisposeTargetMachine(tm);
  return fail == 0 ? 1 : 0;
}

uint64_t lain_llvm_emit_ir(LainLlvmBridge* b, const char* out_path, uint64_t out_len, uint64_t opt_level) {
  LLVMTargetMachineRef tm = create_host_tm(opt_level);
  if (!tm) return 0;
  run_opt_passes(b->mod, tm, opt_level);
  std::string path(out_path, out_len);
  char* err = nullptr;
  LLVMBool fail = g_llvm.PrintModuleToFile(b->mod, path.c_str(), &err);
  if (err) g_llvm.DisposeMessage(err);
  g_llvm.DisposeTargetMachine(tm);
  return fail == 0 ? 1 : 0;
}

} // extern "C"
