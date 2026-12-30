/* -*-  mode:c; tab-width:8; c-basic-offset:8; indent-tabs-mode:nil;  -*- */
/*
   Copyright (C) 2019 by Ronnie Sahlberg <ronniesahlberg@gmail.com>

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
#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#ifdef HAVE_STDINT_H
#include <stdint.h>
#endif

#ifdef HAVE_ARPA_INET_H
#include <arpa/inet.h>
#endif 

#include <stdio.h>
#include <string.h>

#include "compat.h"

#include "portable-endian.h"
#include "aes.h"
#ifdef __LIBERNT__
#include "aes_reference.h"
#include "aesni.h"
#endif
#include "aes128ccm.h"

#ifndef HAVE_OPENSSL

#ifdef __LIBERNT__
struct ccm_key {
        uint8_t round[AES128_EXPANDED_LEN];
#ifdef SMB2_HAVE_AESNI
        int aesni;
        __m128i rk[11];
#endif
};

static void ccm_key_init(struct ccm_key *k, const unsigned char *key)
{
#ifdef SMB2_HAVE_AESNI
        k->aesni = smb2_aesni_available();
        if (k->aesni) {
                smb2_aesni_key(key, k->rk);
                return;
        }
#endif
        AES128_expand_reference(key, k->round);
#else
static void aes_ccm_generate_b0(unsigned char *nonce, size_t nlen,
                                size_t alen, size_t plen, size_t mlen,
                                unsigned char *buf)
{
        uint32_t len;

        memset(buf, 0, 16);
        if (alen) {
                buf[0] |= 0x40;                   /* Adata */
        }
        buf[0] |= (((mlen - 2) / 2) << 3) & 0x38; /* M' */
        buf[0] |= (15 - nlen - 1) & 0x07;         /* L' */

        len = htobe32((uint32_t)plen);
        memcpy(&buf[12], &len, 4);
        memcpy(&buf[1], nonce, nlen);
#endif
}

#ifdef __LIBERNT__
#ifdef SMB2_HAVE_AESNI
SMB2_AESNI static void ccm_aesni_block(const struct ccm_key *k, unsigned char *b)
{
        __m128i x = _mm_loadu_si128((const __m128i *)(const void *)b);

        _mm_storeu_si128((__m128i *)(void *)b, smb2_aesni_encrypt(x, k->rk));
}
#endif

static void ccm_block(struct ccm_key *k, unsigned char *b)
{
#ifdef SMB2_HAVE_AESNI
        if (k->aesni) {
                ccm_aesni_block(k, b);
                return;
        }
#endif
        AES128_ECB_encrypt_expanded_reference(b, k->round);
}

static inline void bxory(unsigned char *b, const unsigned char *y, size_t num)
{
        size_t i;

        for (i = 0; i < num; i++) {
#else
static inline void bxory(unsigned char *b, unsigned char *y, size_t num)
{
        int i;

        for(i = 0; i < (int)num; i++) {
#endif
                b[i] = b[i] ^ y[i];
        }
}

#ifdef __LIBERNT__
/* the authentication of what comes before the payload, which the payload goes on from */
static void ccm_mac_start(struct ccm_key *k,
                          const unsigned char *nonce, size_t nlen,
                          const unsigned char *aad, size_t alen,
                          size_t plen, size_t mlen, unsigned char *y)
{
        uint32_t len;
        size_t l;

        memset(y, 0, 16);
        if (alen) {
                y[0] |= 0x40;                   /* Adata */
        }
        y[0] |= (((mlen - 2) / 2) << 3) & 0x38; /* M' */
        y[0] |= (15 - nlen - 1) & 0x07;         /* L' */
        len = htobe32((uint32_t)plen);
        memcpy(&y[12], &len, 4);
        memcpy(&y[1], nonce, nlen);
        ccm_block(k, y);

        if (alen == 0) {
                return;
        }
        y[0] ^= (unsigned char)(alen >> 8);
        y[1] ^= (unsigned char)alen;
        l = (alen > 14) ? 14 : alen;
        bxory(&y[2], aad, l);
        ccm_block(k, y);
        for (aad += l, alen -= l; alen; aad += l, alen -= l) {
                l = (alen > 16) ? 16 : alen;
                bxory(y, aad, l);
                ccm_block(k, y);
        }
}

/* the counter block; number 0 is for the authentication, the payload starts at 1 */
static void ccm_counter(const unsigned char *nonce, size_t nlen, uint32_t i, unsigned char *s)
{
        memset(s, 0, 16);
        s[0] |= (15 - nlen - 1) & 0x07;
        i = htobe32(i);
        memcpy(&s[12], &i, 4);
        memcpy(&s[1], nonce, nlen);
}

#ifdef SMB2_HAVE_AESNI
/* The whole blocks of the payload. The authentication of a block waits for the one before it, so the
 * counter is encrypted next to it at no cost. Returns the bytes done. */
SMB2_AESNI static size_t ccm_aesni_payload(const struct ccm_key *k, int enc, const unsigned char *counter,
                                           size_t nlen, unsigned char *p, size_t plen, unsigned char *y)
{
        __m128i mac = _mm_loadu_si128((const __m128i *)(const void *)y);
        const __m128i *rk = k->rk;
        unsigned char c[16];
        /* a longer nonce leaves less of the block to the counter */
        size_t skip = (nlen > 11) ? nlen - 11 : 0, done;
        uint32_t i = 1, n;
        int r;

        memcpy(c, counter, 16);
        for (done = 0; plen - done >= 16; done += 16) {
                __m128i data = _mm_loadu_si128((const __m128i *)(const void *)(p + done));
                __m128i ctr;

                n = htobe32(i);
                i++;
                memcpy(&c[12 + skip], (const unsigned char *)&n + skip, 4 - skip);
                ctr = _mm_xor_si128(_mm_loadu_si128((const __m128i *)(const void *)c), rk[0]);
                if (enc) {
                        mac = _mm_xor_si128(_mm_xor_si128(mac, data), rk[0]);
                        for (r = 1; r < 10; r++) {
                                ctr = _mm_aesenc_si128(ctr, rk[r]);
                                mac = _mm_aesenc_si128(mac, rk[r]);
                        }
                        mac = _mm_aesenclast_si128(mac, rk[10]);
                        data = _mm_xor_si128(data, _mm_aesenclast_si128(ctr, rk[10]));
                } else {
                        for (r = 1; r < 10; r++) {
                                ctr = _mm_aesenc_si128(ctr, rk[r]);
                        }
                        data = _mm_xor_si128(data, _mm_aesenclast_si128(ctr, rk[10]));
                        mac = smb2_aesni_encrypt(_mm_xor_si128(mac, data), rk);
                }
                _mm_storeu_si128((__m128i *)(void *)(p + done), data);
        }
        _mm_storeu_si128((__m128i *)(void *)y, mac);
        return done;
}
#endif

/* encrypts or decrypts the payload in place and leaves its tag in m */
static void ccm_crypt(int enc, const unsigned char *key,
                      const unsigned char *nonce, size_t nlen,
                      const unsigned char *aad, size_t alen,
                      unsigned char *p, size_t plen,
                      unsigned char *m, size_t mlen)
{
        struct ccm_key k;
        unsigned char y[16], s[16];
        size_t done = 0, l;

        ccm_key_init(&k, key);
        ccm_mac_start(&k, nonce, nlen, aad, alen, plen, mlen, y);
#ifdef SMB2_HAVE_AESNI
        if (k.aesni) {
                ccm_counter(nonce, nlen, 0, s);
                done = ccm_aesni_payload(&k, enc, s, nlen, p, plen, y);
        }
#endif
        for (; done < plen; done += l) {
                l = (plen - done > 16) ? 16 : plen - done;
                ccm_counter(nonce, nlen, (uint32_t)(done / 16) + 1, s);
                ccm_block(&k, s);
                if (enc) {
                        bxory(y, p + done, l);
                }
                bxory(p + done, s, l);
                if (!enc) {
                        bxory(y, p + done, l);
                }
                ccm_block(&k, y);
        }
        ccm_counter(nonce, nlen, 0, s);
        ccm_block(&k, s);
        bxory(y, s, 16);
#else
static void ccm_generate_T(unsigned char *key,
                           unsigned char *nonce, size_t nlen,
                           unsigned char *aad, size_t alen,
                           unsigned char *p, size_t plen,
                           unsigned char *m, size_t mlen)
{
        unsigned char b[16] _U_, y[16]_U_;
        uint16_t l;

        aes_ccm_generate_b0(nonce, nlen, alen, plen, mlen, &b[0]);
        AES128_ECB_encrypt(b, key, y);

        /* Create Aad */
        if (alen) {
                /* First block */
                memset(b, 0, 16);
                l = htobe16((uint16_t)alen);
                memcpy(b, &l, 2);

                l = (alen > 14) ? 14 : (uint16_t)alen;
                memcpy(&b[2], aad, l);
                aad  += l;
                alen -= l;

                bxory(b, y, 16);
                AES128_ECB_encrypt(b, key, y);

                while (alen) {
                        memset(b, 0, 16);
                        l = (alen > 16) ? 16 : (uint16_t)alen;
                        memcpy(b, aad, l);
                        aad  += l;
                        alen -= l;

                        bxory(b, y, 16);
                        AES128_ECB_encrypt(b, key, y);
                }
        }

        /* Create Payload */
        while (plen) {
                memset(b, 0, 16);
                l = (plen > 16) ? 16 : (uint16_t)plen;
                memcpy(b, p, l);
                p    += l;
                plen -= l;

                bxory(b, y, 16);
                AES128_ECB_encrypt(b, key, y);
        }

#endif
        memcpy(m, y, mlen);
}

#ifdef __LIBERNT__
int aes128ccm_encrypt(unsigned char *key,
                       unsigned char *nonce, size_t nlen,
                       unsigned char *aad, size_t alen,
                       unsigned char *p, size_t plen,
                       unsigned char *m, size_t mlen)
{
        ccm_crypt(1, key, nonce, nlen, aad, alen, p, plen, m, mlen);
#else
static void ccm_generate_s(unsigned char *key, unsigned char *nonce, size_t nlen,
                           size_t plen, int i, unsigned char *s)
{
        uint32_t l;

        memset(s, 0, 16);
        s[0] |= (15 - nlen - 1) & 0x07;

        l = htobe32(i);
        memcpy(&s[12], &l, 4);

        memcpy(&s[1], nonce, nlen);

        AES128_ECB_encrypt(s, key, s);
}

static void aes_ccm_crypt(unsigned char *key,
                          unsigned char *nonce, size_t nlen,
                          unsigned char *p, size_t plen)
{
        int j;
        size_t l;
        unsigned char s[16] _U_;

        j = 0;
        while (plen) {
                l = (plen > 16) ? 16 : plen;
                ccm_generate_s(key, nonce, nlen, plen, j + 1, &s[0]);
                bxory(&p[j * 16], &s[0], l);

                j++;
                plen -= l;
        }
}

int aes128ccm_encrypt(unsigned char *key,
                       unsigned char *nonce, size_t nlen,
                       unsigned char *aad, size_t alen,
                       unsigned char *p, size_t plen,
                       unsigned char *m, size_t mlen)
{
        unsigned char s[16] _U_;

        ccm_generate_T(key, nonce, nlen, aad, alen, p, plen, m, mlen);
        ccm_generate_s(key, nonce, nlen, plen, 0, &s[0]);
        bxory(m, &s[0], mlen);

        aes_ccm_crypt(key, nonce, nlen, p, plen);

#endif
        return 0;
}

#ifdef __LIBERNT__
int aes128ccm_decrypt(unsigned char *key,
                      unsigned char *nonce, size_t nlen,
                      unsigned char *aad, size_t alen,
                      unsigned char *p, size_t plen,
                      unsigned char *m, size_t mlen)
{
        unsigned char tmp[16];
        unsigned char diff = 0;
        size_t i;

        ccm_crypt(0, key, nonce, nlen, aad, alen, p, plen, tmp, mlen);
        /* how long this takes must not tell how much of a forged tag was right */
        for (i = 0; i < mlen; i++) {
                diff |= tmp[i] ^ m[i];
        }
        return diff;
}
#else
int aes128ccm_decrypt(unsigned char *key,
                      unsigned char *nonce, size_t nlen,
                      unsigned char *aad, size_t alen,
                      unsigned char *p, size_t plen,
                      unsigned char *m, size_t mlen)
{
        unsigned char s[16] _U_;
        unsigned char tmp[16];

        aes_ccm_crypt(key, nonce, nlen, p, plen);

        ccm_generate_T(key, nonce, nlen, aad, alen, p, plen, tmp, mlen);
        ccm_generate_s(key, nonce, nlen, plen, 0, &s[0]);
        bxory(tmp, &s[0], mlen);

        return memcmp(tmp, m, mlen);
}
#endif

#else /* HAVE_OPENSSL */

#include <limits.h>
#include <openssl/evp.h>

static int aes128ccm_openssl(int enc, unsigned char *key,
                             unsigned char *nonce, size_t nlen,
                             unsigned char *aad, size_t alen,
                             unsigned char *p, size_t plen,
                             unsigned char *m, size_t mlen)
{
        EVP_CIPHER_CTX *ctx;
        int outl, rc = -1;

        if (plen > INT_MAX || alen > INT_MAX) {
                return -1;
        }
        ctx = EVP_CIPHER_CTX_new();
        if (ctx == NULL) {
                return -1;
        }
        if (EVP_CipherInit_ex(ctx, EVP_aes_128_ccm(), NULL, NULL, NULL, enc) != 1 ||
            EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_AEAD_SET_IVLEN, (int)nlen, NULL) != 1 ||
            EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_AEAD_SET_TAG, (int)mlen, enc ? NULL : m) != 1 ||
            EVP_CipherInit_ex(ctx, NULL, NULL, key, nonce, enc) != 1 ||
            EVP_CipherUpdate(ctx, NULL, &outl, NULL, (int)plen) != 1 ||
            EVP_CipherUpdate(ctx, NULL, &outl, aad, (int)alen) != 1 ||
            EVP_CipherUpdate(ctx, p, &outl, p, (int)plen) != 1) {
                goto out;
        }
        if (enc && (EVP_CipherFinal_ex(ctx, p + outl, &outl) != 1 ||
                    EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_AEAD_GET_TAG, (int)mlen, m) != 1)) {
                goto out;
        }
        rc = 0;
 out:
        EVP_CIPHER_CTX_free(ctx);
        return rc;
}

int aes128ccm_encrypt(unsigned char *key,
                      unsigned char *nonce, size_t nlen,
                      unsigned char *aad, size_t alen,
                      unsigned char *p, size_t plen,
                      unsigned char *m, size_t mlen)
{
        return aes128ccm_openssl(1, key, nonce, nlen, aad, alen, p, plen, m, mlen);
}

int aes128ccm_decrypt(unsigned char *key,
                      unsigned char *nonce, size_t nlen,
                      unsigned char *aad, size_t alen,
                      unsigned char *p, size_t plen,
                      unsigned char *m, size_t mlen)
{
        return aes128ccm_openssl(0, key, nonce, nlen, aad, alen, p, plen, m, mlen);
}

#endif /* HAVE_OPENSSL */
