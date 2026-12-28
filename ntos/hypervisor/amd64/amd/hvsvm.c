/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Checks of the offsets that the SVM entry code uses
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "hvcompat.h"
#include "svm.h"
#include "svm_assym.h"

C_ASSERT(FIELD_OFFSET(struct svm_regctx, sctx_rbp) == SCTX_RBP);
C_ASSERT(FIELD_OFFSET(struct svm_regctx, sctx_rbx) == SCTX_RBX);
C_ASSERT(FIELD_OFFSET(struct svm_regctx, sctx_rcx) == SCTX_RCX);
C_ASSERT(FIELD_OFFSET(struct svm_regctx, sctx_rdx) == SCTX_RDX);
C_ASSERT(FIELD_OFFSET(struct svm_regctx, sctx_rdi) == SCTX_RDI);
C_ASSERT(FIELD_OFFSET(struct svm_regctx, sctx_rsi) == SCTX_RSI);
C_ASSERT(FIELD_OFFSET(struct svm_regctx, sctx_r8) == SCTX_R8);
C_ASSERT(FIELD_OFFSET(struct svm_regctx, sctx_r9) == SCTX_R9);
C_ASSERT(FIELD_OFFSET(struct svm_regctx, sctx_r10) == SCTX_R10);
C_ASSERT(FIELD_OFFSET(struct svm_regctx, sctx_r11) == SCTX_R11);
C_ASSERT(FIELD_OFFSET(struct svm_regctx, sctx_r12) == SCTX_R12);
C_ASSERT(FIELD_OFFSET(struct svm_regctx, sctx_r13) == SCTX_R13);
C_ASSERT(FIELD_OFFSET(struct svm_regctx, sctx_r14) == SCTX_R14);
C_ASSERT(FIELD_OFFSET(struct svm_regctx, sctx_r15) == SCTX_R15);
