/*
 * PROJECT:     LiberNT Direct3D 9 on 12
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DXBC container hash: MD5 with its own final block
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace DxbcHash
{
    static const size_t HashOffset = 4;
    static const size_t HashedOffset = 20;
    static const size_t BlockSize = 64;

    inline uint32_t RotateLeft(uint32_t value, unsigned count)
    {
        return (value << count) | (value >> (32 - count));
    }

    inline void Transform(uint32_t state[4], const uint8_t block[BlockSize])
    {
        static const uint8_t shifts[4][4] = {{7, 12, 17, 22}, {5, 9, 14, 20}, {4, 11, 16, 23}, {6, 10, 15, 21}};
        static const uint32_t sines[64] = {
            0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
            0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
            0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
            0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
            0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
            0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
            0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
            0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391};
        uint32_t words[16];
        memcpy(words, block, sizeof(words));

        uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
        for (unsigned i = 0; i < 64; ++i)
        {
            uint32_t mix;
            unsigned word;
            switch (i / 16)
            {
                case 0: mix = (b & c) | (~b & d); word = i; break;
                case 1: mix = (d & b) | (~d & c); word = (5 * i + 1) % 16; break;
                case 2: mix = b ^ c ^ d; word = (3 * i + 5) % 16; break;
                default: mix = c ^ (b | ~d); word = (7 * i) % 16; break;
            }
            const uint32_t next = b + RotateLeft(a + mix + sines[i] + words[word], shifts[i / 16][i % 4]);
            a = d;
            d = c;
            c = b;
            b = next;
        }
        state[0] += a;
        state[1] += b;
        state[2] += c;
        state[3] += d;
    }

    inline void Compute(const uint8_t* data, size_t size, uint32_t hash[4])
    {
        hash[0] = 0x67452301;
        hash[1] = 0xefcdab89;
        hash[2] = 0x98badcfe;
        hash[3] = 0x10325476;

        const uint32_t bits = static_cast<uint32_t>(size) * 8;
        const uint32_t trailer = (bits >> 2) | 1;
        for (; size >= BlockSize; data += BlockSize, size -= BlockSize)
            Transform(hash, data);

        uint8_t block[BlockSize] = {};
        if (size < BlockSize - 8)
        {
            memcpy(block + sizeof(bits), data, size);
            block[sizeof(bits) + size] = 0x80;
        }
        else
        {
            memcpy(block, data, size);
            block[size] = 0x80;
            Transform(hash, block);
            memset(block, 0, sizeof(block));
        }
        memcpy(block, &bits, sizeof(bits));
        memcpy(block + BlockSize - sizeof(trailer), &trailer, sizeof(trailer));
        Transform(hash, block);
    }

    inline bool Sign(uint8_t* container, size_t size)
    {
        uint32_t hash[4];
        if (container == nullptr || size <= HashedOffset || memcmp(container, "DXBC", 4) != 0)
            return false;
        Compute(container + HashedOffset, size - HashedOffset, hash);
        memcpy(container + HashOffset, hash, sizeof(hash));
        return true;
    }
}
