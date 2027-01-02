/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Native Alpha integer compiler-runtime contracts
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once
#include <stdint.h>

#define ALPHA_ARITHMETIC_OVERFLOW (-INT64_C(1))
#define ALPHA_ARITHMETIC_DIVIDE_BY_ZERO (-INT64_C(2))

#ifdef __cplusplus
extern "C" {
#endif
void KiAlphaArithmeticFault(int64_t Code) __attribute__((noreturn));
int64_t _OtsDivide64(int64_t Numerator, int64_t Denominator);
int64_t _OtsRemainder64(int64_t Numerator, int64_t Denominator);
uint64_t _OtsDivide64Unsigned(uint64_t Numerator, uint64_t Denominator);
uint64_t _OtsRemainder64Unsigned(uint64_t Numerator, uint64_t Denominator);
int32_t _OtsDivide32(int32_t Numerator, int32_t Denominator);
int32_t _OtsRemainder32(int32_t Numerator, int32_t Denominator);
uint32_t _OtsDivide32Unsigned(uint32_t Numerator, uint32_t Denominator);
uint32_t _OtsRemainder32Unsigned(uint32_t Numerator, uint32_t Denominator);
#ifdef __cplusplus
}
#endif
