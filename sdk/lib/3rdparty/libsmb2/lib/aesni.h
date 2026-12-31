/* -*-  mode:c; tab-width:8; c-basic-offset:8; indent-tabs-mode:nil;  -*- */
/*
   Copyright (C) 2025 by Ronnie Sahlberg <ronniesahlberg@gmail.com>

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU Lesser General Public License as published by
   the Free Software Foundation; either version 2.1 of the License, or
   (at your option) any later version.

   This program is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
   GNU Lesser General Public License for more details.

   You should have received a copy of the GNU Lesser General Public License
   along with this program; if not, see <http://www.gnu.org/licenses/>.
*/

#ifndef _AESNI_H_
#define _AESNI_H_

/* AES-128 with the CPU's AES instructions, for the signatures and the encryption of SMB3 */
#if defined(__x86_64__) && (defined(__clang__) || defined(__GNUC__))
#define SMB2_HAVE_AESNI 1

#include <emmintrin.h>
#include <wmmintrin.h>
#ifndef __AES__
#ifdef _WIN32
#include <intrin.h>
#else
#include <cpuid.h>
#endif
#endif

#define SMB2_AESNI __attribute__((target("aes,sse2")))

/* 1 or 0 once the processor was asked, -1 before */
static int smb2_aesni_known = -1;

SMB2_AESNI static __m128i smb2_aesni_expand(__m128i key, __m128i assist)
{
        assist = _mm_shuffle_epi32(assist, 0xff);
        key = _mm_xor_si128(key, _mm_slli_si128(key, 4));
        key = _mm_xor_si128(key, _mm_slli_si128(key, 4));
        key = _mm_xor_si128(key, _mm_slli_si128(key, 4));
        return _mm_xor_si128(key, assist);
}

#define SMB2_AESNI_ROUND(i, rcon) \
        rk[i] = smb2_aesni_expand(rk[i - 1], _mm_aeskeygenassist_si128(rk[i - 1], rcon))

SMB2_AESNI static void smb2_aesni_key(const uint8_t key[16], __m128i rk[11])
{
        rk[0] = _mm_loadu_si128((const __m128i *)(const void *)key);
        SMB2_AESNI_ROUND(1, 0x01);
        SMB2_AESNI_ROUND(2, 0x02);
        SMB2_AESNI_ROUND(3, 0x04);
        SMB2_AESNI_ROUND(4, 0x08);
        SMB2_AESNI_ROUND(5, 0x10);
        SMB2_AESNI_ROUND(6, 0x20);
        SMB2_AESNI_ROUND(7, 0x40);
        SMB2_AESNI_ROUND(8, 0x80);
        SMB2_AESNI_ROUND(9, 0x1b);
        SMB2_AESNI_ROUND(10, 0x36);
}

SMB2_AESNI static __m128i smb2_aesni_encrypt(__m128i b, const __m128i rk[11])
{
        int r;

        b = _mm_xor_si128(b, rk[0]);
        for (r = 1; r < 10; r++) {
                b = _mm_aesenc_si128(b, rk[r]);
        }
        return _mm_aesenclast_si128(b, rk[10]);
}

static int smb2_aesni_available(void)
{
#ifdef __AES__
        if (smb2_aesni_known < 0) {
                smb2_aesni_known = 1;
        }
        return smb2_aesni_known;
#else
        /* contexts on several threads ask at once: every one finds the same
         * answer, but the cache still has to be atomic */
        int v = __atomic_load_n(&smb2_aesni_known, __ATOMIC_RELAXED);
        unsigned int c = 0;

        if (v < 0) {
#ifdef _WIN32
                int info[4];

                __cpuid(info, 1);
                c = info[2];
#else
                unsigned int a, b, d;

                if (!__get_cpuid(1, &a, &b, &c, &d)) {
                        c = 0;
                }
#endif
                v = (c & (1u << 25)) != 0;
                __atomic_store_n(&smb2_aesni_known, v, __ATOMIC_RELAXED);
        }
        return v;
#endif
}

#endif /* __x86_64__ */

#endif /* _AESNI_H_ */
