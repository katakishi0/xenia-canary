/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2022 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#ifndef XENIA_CPU_BACKEND_X64_X64_EMITTER_H_
#define XENIA_CPU_BACKEND_X64_X64_EMITTER_H_

#include <deque>
#include <vector>

#include "xenia/base/arena.h"
#include "xenia/cpu/backend/code_cache_base.h"
#include "xenia/cpu/function.h"
#include "xenia/cpu/function_trace_data.h"
#include "xenia/cpu/hir/hir_builder.h"
#include "xenia/cpu/hir/instr.h"
#include "xenia/cpu/hir/value.h"
#include "xenia/cpu/xex_module.h"
#include "xenia/memory.h"
// NOTE: must be included last as it expects windows.h to already be included.
#include "third_party/xbyak/xbyak/xbyak.h"
#include "third_party/xbyak/xbyak/xbyak_util.h"
#include "x64_amdfx_extensions.h"
namespace xe {
namespace cpu {
class Processor;
}  // namespace cpu
}  // namespace xe

namespace xe {
namespace cpu {
namespace backend {
namespace x64 {
using namespace amd64;
class X64Backend;
class X64CodeCache;

enum RegisterFlags {
  REG_DEST = (1 << 0),
  REG_ABCD = (1 << 1),
};
/*
    SSE/AVX/AVX512 has seperate move instructions/shuffle instructions for float
   data and int data for a reason most processors implement two distinct
   pipelines, one for the integer domain and one for the floating point domain
    currently, xenia makes no distinction between the two. Crossing domains is
   expensive. On Zen processors the penalty is one cycle each time you cross,
   plus the two pipelines need to synchronize Often xenia will emit an integer
   instruction, then a floating instruction, then integer again. this
   effectively adds at least two cycles to the time taken These values will in
   the future be used as tags to operations that tell them which domain to
   operate in, if its at all possible to avoid crossing
*/
enum class SimdDomain : uint32_t {
  FLOATING,
  INTEGER,
  DONTCARE,
  CONFLICTING  // just used as a special result for PickDomain, different from
               // dontcare (dontcare means we just dont know the domain,
               // CONFLICTING means its used in multiple domains)
};

enum class MXCSRMode : uint32_t { Unknown, Fpu, Vmx };
XE_MAYBE_UNUSED
static SimdDomain PickDomain2(SimdDomain dom1, SimdDomain dom2) {
  if (dom1 == dom2) {
    return dom1;
  }
  if (dom1 == SimdDomain::DONTCARE) {
    return dom2;
  }
  if (dom2 == SimdDomain::DONTCARE) {
    return dom1;
  }
  return SimdDomain::CONFLICTING;
}
enum XmmConst {
  XMMZero = 0,
  XMMByteSwapMask,
  XMMOne,
  XMMOnePD,
  XMMNegativeOne,
  XMMFFFF,
  XMMMaskX16Y16,
  XMMFlipX16Y16,
  XMMFixX16Y16,
  XMMNormalizeX16Y16,
  XMM0001,
  XMM3301,
  XMM3331,
  XMM3333,
  XMMSignMaskPS,
  XMMSignMaskPD,
  XMMAbsMaskPS,
  XMMAbsMaskPD,

  XMMByteOrderMask,
  XMMPermuteControl15,
  XMMPermuteByteMask,
  XMMPackD3DCOLORSat,
  XMMPackD3DCOLOR,
  XMMUnpackD3DCOLOR,
  XMMPackFLOAT16_2,
  XMMUnpackFLOAT16_2,
  XMMPackFLOAT16_4,
  XMMUnpackFLOAT16_4,
  XMMPackSHORT_Min,
  XMMPackSHORT_Max,
  XMMPackSHORT_NaN,
  XMMPackSHORT_2,
  XMMPackSHORT_4,
  XMMUnpackSHORT_2,
  XMMUnpackSHORT_4,
  XMMUnpackSHORT_Overflow,
  XMMPackUINT_2101010_MinUnpacked,
  XMMPackUINT_2101010_MaxUnpacked,
  XMMPackUINT_2101010_NaN,
  XMMPackUINT_2101010_MaskUnpacked,
  XMMPackUINT_2101010_MaskPacked,
  XMMPackUINT_2101010_Shift,
  XMMUnpackUINT_2101010_Overflow,
  XMMPackULONG_4202020_MinUnpacked,
  XMMPackULONG_4202020_MaxUnpacked,
  XMMPackULONG_4202020_NaN,
  XMMPackULONG_4202020_MaskUnpacked,
  XMMPackULONG_4202020_PermuteXZ,
  XMMPackULONG_4202020_PermuteYW,
  XMMUnpackULONG_4202020_Permute,
  XMMUnpackULONG_4202020_Overflow,
  XMMOneOver255,
  XMMMaskEvenPI16,
  XMMShiftMaskEvenPI16,
  XMMShiftMaskPS,
  XMMShiftByteMask,
  XMMSwapWordMask,
  XMMUnsignedDwordMax,
  XMM255,
  XMMPI32,
  XMMSignMaskI8,
  XMMSignMaskI16,
  XMMSignMaskI32,
  XMMSignMaskF32,
  XMMShortMinPS,
  XMMShortMaxPS,
  XMMIntMin,
  XMMIntMax,
  XMMIntMaxPD,
  XMMPosIntMinPS,
  XMMQNaN,
  XMMInt127,
  XMM2To32,
  XMMFloatInf,
  XMMDoubleInf,
  XMMIntsToBytes,
  XMMShortsToBytes,
  XMMLVSLTableBase,
  XMMLVSRTableBase,
  XMMSingleDenormalMask,
  XMMThreeFloatMask,  // for clearing the fourth float prior to DOT_PRODUCT_3
  XMMF16UnpackLCPI2,  // 0x38000000, 1/ 32768
  XMMF16UnpackLCPI3,  // 0x0x7fe000007fe000
  XMMF16PackLCPI0,
  XMMF16PackLCPI2,
  XMMF16PackLCPI3,
  XMMF16PackLCPI4,
  XMMF16PackLCPI5,
  XMMF16PackLCPI6,
  XMMXOPByteShiftMask,
  XMMXOPWordShiftMask,
  XMMXOPDwordShiftMask,
  XMMLVLShuffle,
  XMMLVRCmp16,
  XMMSTVLShuffle,
  XMMSTVRSwapMask,  // swapwordmask with bit 7 set
  XMMQuietBit,      // 0x00400000
  // Clears the bits of a double below single precision, so converting it to
  // single rounds toward zero
  XMMDoubleToSingleTruncateMask,
  // For ARITHMETIC_SINGLE_RANGE, see EmitSingleRangeCheck
  XMMSingleRangeBias,
  XMMSingleRangeLimit,
  // For vmsum3fp128 and vmsum4fp128, see EmitVectorMultiplySum
  XMMVmsumInverseGridBase,
  XMMVmsumGridSum,
  XMMVmsum3Adjust,  // 4 entries, by the number of negative products
  XMMVmsum4Adjust = XMMVmsum3Adjust + 4,  // 5 entries
  // For the inline vrefp, see RECIP_V128
  XMMVRefpStepMask = XMMVmsum4Adjust + 5,
  XMMVRefpSlopeMask,
  XMMVRefpMantissaMask,
  XMMVRefpExponentBias,
  XMMVRefpLargeLimit,
  XMMVRefpSmallestNormal,
  // For the inline vlogefp and vexptefp, see LOG2_V128 and POW2_V128
  XMMEstimateIndexMask,
  XMMEstimateExponentMask,
  XMMVLogeExponentBias,
  XMMVLogeScale,
  XMMVLogeZeroResult,
  XMMVExpteShiftBase,
  XMMVExpteExponentBias,
  XMMVExpteSmallestExponent,
  XMMVExpteLargestInputExponent,
  XMMVRefpTable,
  XMMVRsqrteTableStart = XMMVRefpTable + (32 / 4),
  XMMVRsqrteTableBase =
      XMMVRsqrteTableStart +
      (32 /
       4),  // 32 4-byte elements in table, 4 4-byte elements fit in each xmm

};
using amdfx::xopcompare_e;
using Xbyak::Xmm;
// X64Backend specific Instr->runtime_flags
enum : uint32_t {
  INSTR_X64_FLAGS_ELIMINATED =
      1,  // another sequence marked this instruction as not needing codegen,
          // meaning they likely already handled it
};

// Unfortunately due to the design of xbyak we have to pass this to the ctor.
class XbyakAllocator : public Xbyak::Allocator {
 public:
  virtual bool useProtect() const { return false; }
};

class X64Emitter;
using TailEmitCallback = std::function<void(X64Emitter& e, Xbyak::Label& lbl)>;
struct TailEmitter {
  Xbyak::Label label;
  uint32_t alignment;
  TailEmitCallback func;
};

class X64Emitter : public Xbyak::CodeGenerator {
 public:
  X64Emitter(X64Backend* backend, XbyakAllocator* allocator);
  virtual ~X64Emitter();

  Processor* processor() const { return processor_; }
  X64Backend* backend() const { return backend_; }

  static uintptr_t PlaceConstData();
  static void FreeConstData(uintptr_t data);

  bool Emit(GuestFunction* function, hir::HIRBuilder* builder,
            uint32_t debug_info_flags, FunctionDebugInfo* debug_info,
            void** out_code_address, size_t* out_code_size,
            std::vector<SourceMapEntry>* out_source_map);

 public:
  // Reserved:  rsp, rsi, rdi
  // Scratch:   rax/rcx/rdx
  //            xmm0-2
  // Available: rbx, r10-r15
  //            xmm4-xmm15 (save to get xmm3)
  static constexpr int GPR_COUNT = 7;
  static constexpr int XMM_COUNT = 12;
  static constexpr size_t kStashOffset = 32;
  static void SetupReg(const hir::Value* v, Xbyak::Reg8& r) {
    auto idx = gpr_reg_map_[v->reg.index];
    r = Xbyak::Reg8(idx);
  }
  static void SetupReg(const hir::Value* v, Xbyak::Reg16& r) {
    auto idx = gpr_reg_map_[v->reg.index];
    r = Xbyak::Reg16(idx);
  }
  static void SetupReg(const hir::Value* v, Xbyak::Reg32& r) {
    auto idx = gpr_reg_map_[v->reg.index];
    r = Xbyak::Reg32(idx);
  }
  static void SetupReg(const hir::Value* v, Xbyak::Reg64& r) {
    auto idx = gpr_reg_map_[v->reg.index];
    r = Xbyak::Reg64(idx);
  }
  static void SetupReg(const hir::Value* v, Xbyak::Xmm& r) {
    auto idx = xmm_reg_map_[v->reg.index];
    r = Xbyak::Xmm(idx);
  }

  Xbyak::Label& epilog_label() { return *epilog_label_; }

  void MarkSourceOffset(const hir::Instr* i);

  void DebugBreak();
  void Trap(uint16_t trap_type = 0);
  void UnimplementedInstr(const hir::Instr* i);

  void Call(const hir::Instr* instr, GuestFunction* function);
  // Emits a PPC __savegprlr_N/__restgprlr_N helper body inline instead of
  // calling it. Returns false when the callee is not a GPR saverest helper.
  bool TryInlinePPCGprLrSaveRestore(const hir::Instr* instr,
                                    const GuestFunction* function);
  void CallIndirect(const hir::Instr* instr, const Xbyak::Reg64& reg,
                    bool is_return = false);
  void CallExtern(const hir::Instr* instr, const Function* function);
  void CallNative(void* fn);
  void CallNative(uint64_t (*fn)(void* raw_context));
  void CallNative(uint64_t (*fn)(void* raw_context, uint64_t arg0));
  void CallNative(uint64_t (*fn)(void* raw_context, uint64_t arg0),
                  uint64_t arg0);
  void CallNativeSafe(void* fn);
  void SetReturnAddress(uint64_t value);

  Xbyak::Reg64 GetNativeParam(uint32_t param);

  Xbyak::Reg64 GetContextReg() const;
  Xbyak::Reg64 GetMembaseReg() const;
  bool CanUseMembaseLow32As0() const { return may_use_membase32_as_zero_reg_; }
  // Whether SOURCE_OFFSET emits nothing that changes the flags.
  bool SourceOffsetsPreserveFlags() const {
    return !(debug_info_flags_ &
             DebugInfoFlags::kDebugInfoTraceFunctionCoverage);
  }
  void ReloadMembase();

  void nop(size_t length = 1);

  // Moves a 64bit immediate into memory.
  bool ConstantFitsIn32Reg(uint64_t v);
  void MovMem64(const Xbyak::RegExp& addr, uint64_t v);

  Xbyak::Address GetXmmConstPtr(XmmConst id);
  Xbyak::Address GetBackendCtxPtr(int offset_in_x64backendctx) const;

  void LoadConstantXmm(Xbyak::Xmm dest, float v);
  void LoadConstantXmm(Xbyak::Xmm dest, double v);
  void LoadConstantXmm(Xbyak::Xmm dest, const vec128_t& v);
  Xbyak::Address StashXmm(int index, const Xbyak::Xmm& r);
  Xbyak::Address StashConstantXmm(int index, float v);
  Xbyak::Address StashConstantXmm(int index, double v);
  Xbyak::Address StashConstantXmm(int index, const vec128_t& v);
  Xbyak::Address GetBackendFlagsPtr() const;
  void* FindByteConstantOffset(unsigned bytevalue);
  void* FindWordConstantOffset(unsigned wordvalue);
  void* FindDwordConstantOffset(unsigned bytevalue);
  void* FindQwordConstantOffset(uint64_t bytevalue);
  bool IsFeatureEnabled(uint64_t feature_flag) const {
    return (feature_flags_ & feature_flag) == feature_flag;
  }

#if defined(XENIA_NO_AVX)
  // Xbyak's v* methods emit VEX even when all operands are XMM registers.
  // In the No-AVX configuration, keep the normal emitter call sites but
  // lower the common two- and three-operand XMM forms to destructive SSE.
  // The three-operand form first copies src1 to dest, preserving VEX's
  // non-destructive source semantics. YMM and special instructions are not
  // covered here and must use an explicit fallback before the AVX gate can be
  // removed from the backend.
#define XE_NO_AVX_SSE_BINARY(name, legacy, move)                            \
  using Xbyak::CodeGenerator::name;                                         \
  template <typename T>                                                      \
  void name(const Xmm& dest, const T& src) { this->legacy(dest, src); }      \
  template <typename T, typename U>                                          \
  void name(const Xmm& dest, const T& src1, const U& src2) {                \
    this->move(dest, src1);                                                  \
    this->legacy(dest, src2);                                                \
  }

#define XE_NO_AVX_SSE_IMMEDIATE(name, legacy, move)                         \
  using Xbyak::CodeGenerator::name;                                          \
  template <typename T, typename U>                                          \
  void name(const Xmm& dest, const T& src1, const U& src2,                  \
            uint8_t imm8) {                                                   \
    this->move(dest, src1);                                                    \
    this->legacy(dest, src2, imm8);                                            \
  }

  XE_NO_AVX_SSE_BINARY(vaddps, addps, movaps)
  XE_NO_AVX_SSE_BINARY(vaddpd, addpd, movapd)
  XE_NO_AVX_SSE_BINARY(vsubps, subps, movaps)
  XE_NO_AVX_SSE_BINARY(vmulps, mulps, movaps)
  XE_NO_AVX_SSE_BINARY(vmulpd, mulpd, movapd)
  XE_NO_AVX_SSE_BINARY(vdivps, divps, movaps)
  XE_NO_AVX_SSE_BINARY(vaddss, addss, movaps)
  XE_NO_AVX_SSE_BINARY(vsubss, subss, movaps)
  XE_NO_AVX_SSE_BINARY(vmulss, mulss, movaps)
  XE_NO_AVX_SSE_BINARY(vdivss, divss, movaps)
  XE_NO_AVX_SSE_BINARY(vaddsd, addsd, movapd)
  XE_NO_AVX_SSE_BINARY(vsubsd, subsd, movapd)
  XE_NO_AVX_SSE_BINARY(vmulsd, mulsd, movapd)
  XE_NO_AVX_SSE_BINARY(vdivsd, divsd, movapd)
  XE_NO_AVX_SSE_BINARY(vandps, andps, movaps)
  XE_NO_AVX_SSE_BINARY(vorps, orps, movaps)
  XE_NO_AVX_SSE_BINARY(vxorps, xorps, movaps)
  XE_NO_AVX_SSE_BINARY(vandpd, andpd, movapd)
  XE_NO_AVX_SSE_BINARY(vorpd, orpd, movapd)
  XE_NO_AVX_SSE_BINARY(vxorpd, xorpd, movapd)
  XE_NO_AVX_SSE_BINARY(vpand, pand, movdqa)
  XE_NO_AVX_SSE_BINARY(vpandn, pandn, movdqa)
  XE_NO_AVX_SSE_BINARY(vpor, por, movdqa)
  XE_NO_AVX_SSE_BINARY(vpxor, pxor, movdqa)
  XE_NO_AVX_SSE_BINARY(vpaddb, paddb, movdqa)
  XE_NO_AVX_SSE_BINARY(vpaddd, paddd, movdqa)
  XE_NO_AVX_SSE_BINARY(vpaddq, paddq, movdqa)
  XE_NO_AVX_SSE_BINARY(vpsubb, psubb, movdqa)
  XE_NO_AVX_SSE_BINARY(vpsubd, psubd, movdqa)
  XE_NO_AVX_SSE_BINARY(vpsubq, psubq, movdqa)
  XE_NO_AVX_SSE_BINARY(vpshufb, pshufb, movdqa)
  XE_NO_AVX_SSE_IMMEDIATE(vpshufd, pshufd, movdqa)
  XE_NO_AVX_SSE_IMMEDIATE(vpshuflw, pshuflw, movdqa)
  XE_NO_AVX_SSE_IMMEDIATE(vpshufhw, pshufhw, movdqa)
  XE_NO_AVX_SSE_BINARY(vpslld, pslld, movdqa)
  XE_NO_AVX_SSE_BINARY(vpsrld, psrld, movdqa)
  XE_NO_AVX_SSE_BINARY(vpsrad, psrad, movdqa)
  XE_NO_AVX_SSE_BINARY(vpsllw, psllw, movdqa)
  XE_NO_AVX_SSE_BINARY(vpsrlw, psrlw, movdqa)
  XE_NO_AVX_SSE_BINARY(vpsraw, psraw, movdqa)
  XE_NO_AVX_SSE_BINARY(vpsllq, psllq, movdqa)
  XE_NO_AVX_SSE_BINARY(vpsrlq, psrlq, movdqa)
  XE_NO_AVX_SSE_BINARY(vpslldq, pslldq, movdqa)
  XE_NO_AVX_SSE_BINARY(vpsrldq, psrldq, movdqa)
  XE_NO_AVX_SSE_BINARY(vpaddw, paddw, movdqa)
  XE_NO_AVX_SSE_BINARY(vpaddusw, paddusw, movdqa)
  XE_NO_AVX_SSE_BINARY(vpsubw, psubw, movdqa)
  XE_NO_AVX_SSE_BINARY(vpsubusw, psubusw, movdqa)
  XE_NO_AVX_SSE_BINARY(vpminsd, pminsd, movdqa)
  XE_NO_AVX_SSE_BINARY(vpmaxsd, pmaxsd, movdqa)
  XE_NO_AVX_SSE_BINARY(vpminud, pminud, movdqa)
  XE_NO_AVX_SSE_BINARY(vpmaxud, pmaxud, movdqa)
  XE_NO_AVX_SSE_BINARY(vpminub, pminub, movdqa)
  XE_NO_AVX_SSE_BINARY(vpmaxub, pmaxub, movdqa)
  XE_NO_AVX_SSE_BINARY(vpminuw, pminuw, movdqa)
  XE_NO_AVX_SSE_BINARY(vpmaxuw, pmaxuw, movdqa)
  XE_NO_AVX_SSE_BINARY(vpackssdw, packssdw, movdqa)
  XE_NO_AVX_SSE_BINARY(vpackusdw, packusdw, movdqa)
  XE_NO_AVX_SSE_BINARY(vpackuswb, packuswb, movdqa)
  XE_NO_AVX_SSE_BINARY(vpacksswb, packsswb, movdqa)
  XE_NO_AVX_SSE_BINARY(vpmovzxbd, pmovzxbd, movdqa)
  XE_NO_AVX_SSE_BINARY(vpmovzxbw, pmovzxbw, movdqa)
  XE_NO_AVX_SSE_BINARY(vpmovsxbw, pmovsxbw, movdqa)
  XE_NO_AVX_SSE_BINARY(vpmovsxbd, pmovsxbd, movdqa)
  XE_NO_AVX_SSE_BINARY(vpmovsxwd, pmovsxwd, movdqa)
  XE_NO_AVX_SSE_BINARY(vpmovzxdq, pmovzxdq, movdqa)
  XE_NO_AVX_SSE_BINARY(vpmovzxwd, pmovzxwd, movdqa)
  XE_NO_AVX_SSE_BINARY(vpmovzxwq, pmovzxwq, movdqa)
  XE_NO_AVX_SSE_BINARY(vpmovsxdq, pmovsxdq, movdqa)
  XE_NO_AVX_SSE_IMMEDIATE(vshufps, shufps, movaps)
  XE_NO_AVX_SSE_IMMEDIATE(vshufpd, shufpd, movapd)
  XE_NO_AVX_SSE_BINARY(vunpcklps, unpcklps, movaps)
  XE_NO_AVX_SSE_BINARY(vunpckhps, unpckhps, movaps)
  XE_NO_AVX_SSE_BINARY(vunpcklpd, unpcklpd, movapd)
  XE_NO_AVX_SSE_BINARY(vunpckhpd, unpckhpd, movapd)
  XE_NO_AVX_SSE_BINARY(vpunpcklbw, punpcklbw, movdqa)
  XE_NO_AVX_SSE_BINARY(vpunpcklwd, punpcklwd, movdqa)
  XE_NO_AVX_SSE_BINARY(vpunpckldq, punpckldq, movdqa)
  XE_NO_AVX_SSE_BINARY(vpunpcklqdq, punpcklqdq, movdqa)
  XE_NO_AVX_SSE_BINARY(vpunpckhbw, punpckhbw, movdqa)
  XE_NO_AVX_SSE_BINARY(vpunpckhwd, punpckhwd, movdqa)
  XE_NO_AVX_SSE_BINARY(vpunpckhdq, punpckhdq, movdqa)
  XE_NO_AVX_SSE_BINARY(vpunpckhqdq, punpckhqdq, movdqa)
  XE_NO_AVX_SSE_BINARY(vpsignb, psignb, movdqa)
  XE_NO_AVX_SSE_BINARY(vpsignw, psignw, movdqa)
  XE_NO_AVX_SSE_BINARY(vpsignd, psignd, movdqa)
  XE_NO_AVX_SSE_BINARY(vpavgb, pavgb, movdqa)
  XE_NO_AVX_SSE_BINARY(vpavgw, pavgw, movdqa)
  XE_NO_AVX_SSE_BINARY(vpxord, pxor, movdqa)
  XE_NO_AVX_SSE_BINARY(vpcmpeqb, pcmpeqb, movdqa)
  XE_NO_AVX_SSE_BINARY(vpcmpeqw, pcmpeqw, movdqa)
  XE_NO_AVX_SSE_BINARY(vpcmpeqd, pcmpeqd, movdqa)
  XE_NO_AVX_SSE_BINARY(vpcmpgtb, pcmpgtb, movdqa)
  XE_NO_AVX_SSE_BINARY(vpcmpgtw, pcmpgtw, movdqa)
  XE_NO_AVX_SSE_BINARY(vpcmpgtd, pcmpgtd, movdqa)
  XE_NO_AVX_SSE_BINARY(vmaxps, maxps, movaps)
  XE_NO_AVX_SSE_BINARY(vminps, minps, movaps)
  XE_NO_AVX_SSE_BINARY(vmaxss, maxss, movaps)
  XE_NO_AVX_SSE_BINARY(vminss, minss, movaps)
  XE_NO_AVX_SSE_BINARY(vmaxsd, maxsd, movapd)
  XE_NO_AVX_SSE_BINARY(vminsd, minsd, movapd)
  XE_NO_AVX_SSE_BINARY(vcmpeqps, cmpeqps, movaps)
  XE_NO_AVX_SSE_BINARY(vcmpunordps, cmpunordps, movaps)
  XE_NO_AVX_SSE_BINARY(vcmpeqpd, cmpeqpd, movapd)
  XE_NO_AVX_SSE_BINARY(vcmpunordpd, cmpunordpd, movapd)
  XE_NO_AVX_SSE_IMMEDIATE(vroundps, roundps, movaps)
  XE_NO_AVX_SSE_IMMEDIATE(vroundpd, roundpd, movapd)
  XE_NO_AVX_SSE_IMMEDIATE(vroundss, roundss, movaps)
  XE_NO_AVX_SSE_IMMEDIATE(vroundsd, roundsd, movapd)
  XE_NO_AVX_SSE_BINARY(vcvtdq2ps, cvtdq2ps, movdqa)
  XE_NO_AVX_SSE_BINARY(vcvtps2dq, cvtps2dq, movaps)
  XE_NO_AVX_SSE_BINARY(vcvtps2pd, cvtps2pd, movaps)
  XE_NO_AVX_SSE_BINARY(vcvtpd2ps, cvtpd2ps, movapd)
  XE_NO_AVX_SSE_BINARY(vcvtss2sd, cvtss2sd, movaps)
  XE_NO_AVX_SSE_BINARY(vcvtsd2ss, cvtsd2ss, movapd)
  XE_NO_AVX_SSE_BINARY(vsqrtss, sqrtss, movaps)

  using Xbyak::CodeGenerator::vpextrd;
  using Xbyak::CodeGenerator::vpextrq;
  void vpextrd(const Xbyak::Reg32& dest, const Xmm& src, uint8_t imm8) {
    pextrd(dest, src, imm8);
  }
  void vpextrq(const Xbyak::Reg64& dest, const Xmm& src, uint8_t imm8) {
    pextrq(dest, src, imm8);
  }
  void vcvttsd2si(const Xbyak::Reg32& dest, const Xmm& src) {
    cvttsd2si(dest, src);
  }
  void vcvttsd2si(const Xbyak::Reg64& dest, const Xmm& src) {
    cvttsd2si(dest, src);
  }
  void vcvtsd2si(const Xbyak::Reg32& dest, const Xmm& src) {
    cvtsd2si(dest, src);
  }
  void vcvtsd2si(const Xbyak::Reg64& dest, const Xmm& src) {
    cvtsd2si(dest, src);
  }

  using Xbyak::CodeGenerator::vmovmskps;
  using Xbyak::CodeGenerator::vmovmskpd;
  using Xbyak::CodeGenerator::vpmovmskb;
  void vmovmskps(const Xbyak::Reg32& dest, const Xmm& src) {
    movmskps(dest, src);
  }
  void vmovmskpd(const Xbyak::Reg32& dest, const Xmm& src) {
    movmskpd(dest, src);
  }
  void vpmovmskb(const Xbyak::Reg32& dest, const Xmm& src) {
    pmovmskb(dest, src);
  }

  using Xbyak::CodeGenerator::vcomiss;
  using Xbyak::CodeGenerator::vucomiss;
  using Xbyak::CodeGenerator::vcomisd;
  using Xbyak::CodeGenerator::vucomisd;
  template <typename T>
  void vcomiss(const Xmm& src1, const T& src2) {
    comiss(src1, src2);
  }
  template <typename T>
  void vucomiss(const Xmm& src1, const T& src2) {
    ucomiss(src1, src2);
  }
  template <typename T>
  void vcomisd(const Xmm& src1, const T& src2) {
    comisd(src1, src2);
  }
  template <typename T>
  void vucomisd(const Xmm& src1, const T& src2) {
    ucomisd(src1, src2);
  }

  void vshufps(const Xmm& dest, const Xmm& src1, const Xmm& src2,
               uint8_t imm8) {
    movaps(dest, src1);
    shufps(dest, src2, imm8);
  }
  void vshufpd(const Xmm& dest, const Xmm& src1, const Xmm& src2,
               uint8_t imm8) {
    movapd(dest, src1);
    shufpd(dest, src2, imm8);
  }

#define XE_NO_AVX_SSE_MOVE(name, legacy)                                     \
  using Xbyak::CodeGenerator::name;                                         \
  template <typename T>                                                      \
  void name(const Xmm& dest, const T& src) { this->legacy(dest, src); }

  XE_NO_AVX_SSE_MOVE(vmovaps, movaps)
  XE_NO_AVX_SSE_MOVE(vmovapd, movapd)
  XE_NO_AVX_SSE_MOVE(vmovups, movups)
  XE_NO_AVX_SSE_MOVE(vmovupd, movupd)
  XE_NO_AVX_SSE_MOVE(vmovdqa, movdqa)
  XE_NO_AVX_SSE_MOVE(vmovdqu, movdqu)

  template <typename T>
  void vmovd(const Xmm& dest, const T& src) {
    movd(dest, src);
  }
  template <typename T>
  void vmovd(const T& dest, const Xmm& src) {
    movd(dest, src);
  }
  template <typename T>
  void vmovq(const Xmm& dest, const T& src) {
    movq(dest, src);
  }
  void vmovq(const Xmm& dest, const Xmm& src) { movq(dest, src); }
  template <typename T>
  void vmovq(const T& dest, const Xmm& src) {
    movq(dest, src);
  }

  using Xbyak::CodeGenerator::vmovss;
  template <typename T>
  void vmovss(const Xmm& dest, const T& src) {
    movss(dest, src);
  }
  template <typename T>
  void vmovss(const Xmm& dest, const Xmm& src1, const T& src2) {
    movaps(dest, src1);
    movss(dest, src2);
  }
  using Xbyak::CodeGenerator::vmovsd;
  template <typename T>
  void vmovsd(const Xmm& dest, const T& src) {
    movsd(dest, src);
  }
  template <typename T>
  void vmovsd(const Xmm& dest, const Xmm& src1, const T& src2) {
    movapd(dest, src1);
    movsd(dest, src2);
  }

  template <typename T>
  Xbyak::Address StashNoAvxOperand(int index, const T& src) {
    movups(xmm2, src);
    return StashXmm(index, xmm2);
  }
  Xbyak::Address StashNoAvxOperand(int index, const Xmm& src) {
    return StashXmm(index, src);
  }

  // SSE4.1 blendv* instructions use XMM0 as an implicit mask. Stash all
  // operands first so the lowering remains correct when the destination or a
  // source is itself XMM0.
  template <typename T, typename U>
  void vblendvps(const Xmm& dest, const T& src1, const U& src2,
                 const Xmm& mask) {
    auto mask_stash = StashXmm(2, mask);
    auto src1_stash = StashNoAvxOperand(0, src1);
    auto src2_stash = StashNoAvxOperand(1, src2);
    movaps(xmm0, mask_stash);
    if (dest.getIdx() == xmm0.getIdx()) {
      movaps(xmm1, src1_stash);
      blendvps(xmm1, src2_stash);
      movaps(dest, xmm1);
    } else {
      movaps(dest, src1_stash);
      blendvps(dest, src2_stash);
    }
  }
  template <typename T, typename U>
  void vpblendvb(const Xmm& dest, const T& src1, const U& src2,
                 const Xmm& mask) {
    auto mask_stash = StashXmm(2, mask);
    auto src1_stash = StashNoAvxOperand(0, src1);
    auto src2_stash = StashNoAvxOperand(1, src2);
    movaps(xmm0, mask_stash);
    if (dest.getIdx() == xmm0.getIdx()) {
      movdqa(xmm1, src1_stash);
      pblendvb(xmm1, src2_stash);
      movdqa(dest, xmm1);
    } else {
      movdqa(dest, src1_stash);
      pblendvb(dest, src2_stash);
    }
  }

#undef XE_NO_AVX_SSE_MOVE

  void vptest(const Xmm& src1, const Xmm& src2) { ptest(src1, src2); }
  void vptest(const Xmm& src1, const Xbyak::Address& src2) {
    ptest(src1, src2);
  }
  void vldmxcsr(const Xbyak::Address& src) { ldmxcsr(src); }

#undef XE_NO_AVX_SSE_BINARY
#endif

  // The label stays valid for the whole function, even as more tails are
  // added, and a tail's callback may add tails of its own.
  Xbyak::Label& AddToTail(TailEmitCallback callback, uint32_t alignment = 0);
  Xbyak::Label& NewCachedLabel();

  void PushStackpoint();
  void PopStackpoint();

  void EnsureSynchronizedGuestAndHostStack();
  FunctionDebugInfo* debug_info() const { return debug_info_; }

  size_t stack_size() const { return stack_size_; }
  SimdDomain DeduceSimdDomain(const hir::Value* for_value);

  void ForgetMxcsrMode() { mxcsr_mode_ = MXCSRMode::Unknown; }
  /*
        returns true if had to load mxcsr. DOT_PRODUCT can use this to skip
     clearing the overflow flag, as it will never be set in the vmx fpscr
  */
  bool ChangeMxcsrMode(
      MXCSRMode new_mode,
      bool already_set = false);  // already_set means that the caller already
                                  // did vldmxcsr, used for SET_ROUNDING_MODE

  void LoadFpuMxcsrDirect();  // unsafe, does not change mxcsr_mode_
  void LoadVmxMxcsrDirect();  // unsafe, does not change mxcsr_mode_

  XexModule* GuestModule() { return guest_module_; }

  void EmitProfilerEpilogue();

  void EmitXOP(amdfx::xop_t xoperation) {
    xoperation.ForeachByte([this](uint8_t b) { this->db(b); });
  }

  void vpcmov(Xmm dest, Xmm src1, Xmm src2, Xmm selector) {
    auto xop_bytes = amdfx::operations::vpcmov(
        dest.getIdx(), src1.getIdx(), src2.getIdx(), selector.getIdx());
    EmitXOP(xop_bytes);
  }

  void vpperm(Xmm dest, Xmm src1, Xmm src2, Xmm selector) {
    auto xop_bytes = amdfx::operations::vpperm(
        dest.getIdx(), src1.getIdx(), src2.getIdx(), selector.getIdx());
    EmitXOP(xop_bytes);
  }

#define DEFINECOMPARE(name)                                                \
  void name(Xmm dest, Xmm src1, Xmm src2, xopcompare_e compareop) {        \
    auto xop_bytes = amdfx::operations::name(dest.getIdx(), src1.getIdx(), \
                                             src2.getIdx(), compareop);    \
    EmitXOP(xop_bytes);                                                    \
  }
  DEFINECOMPARE(vpcomb);
  DEFINECOMPARE(vpcomub);
  DEFINECOMPARE(vpcomw);
  DEFINECOMPARE(vpcomuw);
  DEFINECOMPARE(vpcomd);
  DEFINECOMPARE(vpcomud);
  DEFINECOMPARE(vpcomq);
  DEFINECOMPARE(vpcomuq);
#undef DEFINECOMPARE

#define DEFINESHIFTER(name)                                                   \
  void name(Xmm dest, Xmm src1, Xmm src2) {                                   \
    auto xop_bytes =                                                          \
        amdfx::operations::name(dest.getIdx(), src1.getIdx(), src2.getIdx()); \
    EmitXOP(xop_bytes);                                                       \
  }

  DEFINESHIFTER(vprotb)
  DEFINESHIFTER(vprotw)
  DEFINESHIFTER(vprotd)
  DEFINESHIFTER(vprotq)

  DEFINESHIFTER(vpshab)
  DEFINESHIFTER(vpshaw)
  DEFINESHIFTER(vpshad)
  DEFINESHIFTER(vpshaq)

  DEFINESHIFTER(vpshlb)
  DEFINESHIFTER(vpshlw)
  DEFINESHIFTER(vpshld)
  DEFINESHIFTER(vpshlq)

 protected:
  void* Emplace(const EmitFunctionInfo& func_info,
                GuestFunction* function = nullptr);
  bool Emit(hir::HIRBuilder* builder, EmitFunctionInfo& func_info);
  void EmitGetCurrentThreadId();
  void EmitTraceUserCallReturn();
  static void HandleStackpointOverflowError(ppc::PPCContext* context);

 protected:
  Processor* processor_ = nullptr;
  X64Backend* backend_ = nullptr;
  X64CodeCache* code_cache_ = nullptr;
  XbyakAllocator* allocator_ = nullptr;
  XexModule* guest_module_ = nullptr;
  bool synchronize_stack_on_next_instruction_ = false;
  Xbyak::util::Cpu cpu_;
  uint64_t feature_flags_ = 0;
  uint32_t current_guest_function_ = 0;
  Xbyak::Label* epilog_label_ = nullptr;

  hir::Instr* current_instr_ = nullptr;

  FunctionDebugInfo* debug_info_ = nullptr;
  uint32_t debug_info_flags_ = 0;
  FunctionTraceData* trace_data_ = nullptr;
  Arena source_map_arena_;

  size_t stack_size_ = 0;

  static const uint32_t gpr_reg_map_[GPR_COUNT];
  static const uint32_t xmm_reg_map_[XMM_COUNT];
  /*
    set to true if the low 32 bits of membase == 0.
    only really advantageous if you are storing 32 bit 0 to a displaced address,
    which would have to represent 0 as 4 bytes
  */
  bool may_use_membase32_as_zero_reg_;
  // A deque, so adding a tail doesn't move the labels already handed out
  std::deque<TailEmitter> tail_code_;
  std::vector<Xbyak::Label*>
      label_cache_;  // for creating labels that need to be referenced much
                     // later by tail emitters
  MXCSRMode mxcsr_mode_ = MXCSRMode::Unknown;
};

}  // namespace x64
}  // namespace backend
}  // namespace cpu
}  // namespace xe

#endif  // XENIA_CPU_BACKEND_X64_X64_EMITTER_H_
