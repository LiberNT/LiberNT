/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests the asymmetric key algorithms of the software key storage provider
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <ncrypt.h>
#include <bcrypt.h>

static BYTE RsaKey[] =
{
    0x52, 0x53, 0x41, 0x33, 0x00, 0x02, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x40, 0x00, 0x00, 0x00,
    0x20, 0x00, 0x00, 0x00, 0x20, 0x00, 0x00, 0x00, 0x01, 0x00, 0x01, 0xcf, 0x62, 0xb9, 0x14, 0x41,
    0x58, 0x1b, 0xc5, 0x0c, 0x95, 0x55, 0xb2, 0xd1, 0xfb, 0xd6, 0x46, 0xa5, 0x8c, 0x44, 0xfb, 0x32,
    0xe4, 0xd9, 0x82, 0x15, 0x35, 0xc4, 0xce, 0x26, 0x5f, 0xab, 0x2f, 0x4c, 0xf4, 0x93, 0xd2, 0x40,
    0xb9, 0xa8, 0x90, 0xda, 0x4e, 0xae, 0x8b, 0x62, 0x86, 0xdf, 0x82, 0x3d, 0xe7, 0x04, 0xcb, 0x28,
    0x1b, 0x2d, 0x41, 0x93, 0x51, 0x32, 0xbf, 0x2d, 0x58, 0x55, 0x17, 0xfc, 0x88, 0xa0, 0x20, 0xe1,
    0x26, 0x21, 0x4d, 0x90, 0x37, 0x4c, 0xaa, 0xe6, 0x15, 0x6b, 0xcb, 0x91, 0x9f, 0x07, 0x50, 0xab,
    0x7b, 0x25, 0x8e, 0xcb, 0x21, 0x83, 0x24, 0xf2, 0x8c, 0x64, 0xdd, 0xd2, 0x3b, 0x73, 0xcd, 0xca,
    0x79, 0xc8, 0xfc, 0x5f, 0x6a, 0x24, 0x18, 0xe3, 0xb7, 0x37, 0x40, 0x8c, 0x3d, 0xda, 0x49, 0x79,
    0xd2, 0x4e, 0x5a, 0x97, 0xc5, 0x4d, 0xc3, 0x07, 0x7c, 0x18, 0x83, 0xa0, 0xb3, 0xac, 0xfa, 0xdf,
    0x6c, 0x2d, 0x5b, 0x37, 0x80, 0x09, 0x58, 0xe3, 0xcc, 0x13, 0xe9, 0xda, 0x84, 0x51, 0xda, 0x63,
    0x15, 0x9d, 0xc3, 0xed, 0xbe, 0x28, 0xbf, 0x95, 0x5e, 0x04, 0x3d, 0xbb, 0x2a, 0xf9, 0x17, 0xcf,
    0x5b, 0x0b, 0xa8, 0x3c, 0x9e, 0x77, 0xd2, 0xbc, 0xf1, 0xc2, 0x3c, 0x32, 0x5f, 0x62, 0xf7, 0x25,
    0x81, 0x2a, 0x07, 0x17, 0xb6, 0x2e, 0x5c, 0x23, 0x4e, 0xc5, 0x57, 0x93, 0xb9, 0xc6, 0x5d, 0xb1,
    0x7e, 0x0c, 0x1f, 0x56, 0xfa, 0xd8, 0xa0, 0xd1, 0x18, 0x58, 0xdf, 0xf1, 0x10, 0x78, 0x36, 0x1b,
    0x38, 0x2f, 0x19, 0xbf, 0xb5, 0x70, 0x7e, 0x58, 0x03, 0x25, 0x6e, 0x55, 0xfe, 0x22, 0xae, 0x72,
    0x75, 0xfd, 0x75, 0xd4, 0xc4, 0xeb, 0x77, 0x2d, 0xb9, 0x16, 0x5d, 0xce, 0xf1, 0x7d, 0xfd, 0x07,
    0x5a, 0x7b, 0x92, 0x84, 0x06, 0xfa, 0xa7, 0x5c, 0xa4, 0x18, 0xcf, 0xd1, 0x5e, 0x7c, 0xf9, 0x3a,
    0x6f, 0x25, 0x46, 0x34, 0xb3, 0x47, 0x45, 0xc7, 0x5f, 0x9a, 0x08, 0x85, 0x3a, 0x8e, 0xe3, 0x18,
    0xbd, 0x83, 0x58, 0x3d, 0x23, 0x2f, 0x94, 0xd3, 0x73, 0x0d, 0x09,
};

static BYTE EccKey[] =
{
    0x45, 0x43, 0x53, 0x32, 0x20, 0x00, 0x00, 0x00, 0x70, 0xca, 0x75, 0x4e, 0xf6, 0x78, 0x1d, 0xa7,
    0x8c, 0x4e, 0xae, 0xce, 0x12, 0xdc, 0x1f, 0xfc, 0x6b, 0x90, 0xae, 0x1f, 0xe9, 0xd4, 0x63, 0x37,
    0x4d, 0xc2, 0x5c, 0xbc, 0x6a, 0x6c, 0xab, 0xe3, 0x81, 0x85, 0x4a, 0x09, 0x2e, 0x38, 0xa2, 0x26,
    0xae, 0x21, 0xa9, 0x06, 0x2a, 0x03, 0x56, 0xab, 0x4a, 0x6f, 0x83, 0x63, 0xf3, 0x2e, 0xf1, 0x42,
    0x72, 0x5d, 0x78, 0x15, 0x93, 0xf3, 0xb3, 0x42, 0xa7, 0xae, 0x52, 0xec, 0xcf, 0x49, 0x39, 0xc1,
    0x4f, 0x73, 0x43, 0xe0, 0x88, 0x02, 0x33, 0x17, 0x31, 0x81, 0x73, 0x13, 0xad, 0xf2, 0xdc, 0x8c,
    0xe7, 0xc5, 0x14, 0x8b, 0xf7, 0x1c, 0x72, 0x59,
};

static BYTE BrainpoolKey[] =
{
    0x45, 0x43, 0x44, 0x56, 0x20, 0x00, 0x00, 0x00, 0xa3, 0x20, 0x0f, 0x03, 0x80, 0x69, 0xc1, 0x7e,
    0x50, 0xd4, 0x01, 0xf9, 0x9b, 0xdc, 0xb6, 0x46, 0x4e, 0x57, 0x9b, 0xc1, 0xe8, 0x52, 0x13, 0x19,
    0xa3, 0x8c, 0x4a, 0x2b, 0x09, 0x91, 0xa1, 0xb2, 0x90, 0x75, 0x5d, 0x42, 0x56, 0x7b, 0x49, 0x7b,
    0x1b, 0xff, 0xb2, 0xe6, 0x9d, 0x32, 0xe7, 0x10, 0xda, 0xe1, 0x29, 0xf9, 0x93, 0xf2, 0x10, 0xc4,
    0xf3, 0xb9, 0xd9, 0x0c, 0x38, 0x6f, 0xd7, 0xd3, 0x62, 0x2b, 0xa2, 0xa2, 0x93, 0xb1, 0x7f, 0x70,
    0x68, 0x05, 0x59, 0x33, 0x1f, 0xe6, 0x09, 0x09, 0xf4, 0x8d, 0x64, 0x13, 0xae, 0xb5, 0xa7, 0x26,
    0xc4, 0xdd, 0x22, 0xd0, 0xca, 0x14, 0xca, 0xb6,
};

static const char *const Expected[] =
{
    "ECDSA_P256 - 0: 0 0 0 ECDSA_P256/22 ECDSA/12 256 256 64 80090029 80090011 256-256/0/256",
    " | ECCPUBLICBLOB 0 72 1 ECS1 | ECCPRIVATEBLOB 0 104 1 ECS2 | ECCFULLPUBLICBLOB 0 289 1 ECS1 | ECCFULLPRIVATEBLOB 0 321 1 ECS2",
    " | PUBLICBLOB 0 72 1 ECS1 0 | PRIVATEBLOB 0 104 1 ECS2 0",
    " | sign 0 64 0 64 | public 0 0 80090006 8009000d ECDSA_P256/22 ECDSA/12 256 256 64 80090029 80090011 256-256/0/256",
    "ECDSA_P384 - 0: 0 0 0 ECDSA_P384/22 ECDSA/12 384 384 96 80090029 80090011 384-384/0/384",
    " | ECCPUBLICBLOB 0 104 1 ECS3 | ECCPRIVATEBLOB 0 152 1 ECS4 | ECCFULLPUBLICBLOB 0 417 1 ECS3 | ECCFULLPRIVATEBLOB 0 465 1 ECS4",
    " | PUBLICBLOB 0 104 1 ECS3 0 | PRIVATEBLOB 0 152 1 ECS4 0",
    " | sign 0 96 0 96 | public 0 0 80090006 8009000d ECDSA_P384/22 ECDSA/12 384 384 96 80090029 80090011 384-384/0/384",
    "ECDSA_P521 - 0: 0 0 0 ECDSA_P521/22 ECDSA/12 521 521 132 80090029 80090011 521-521/0/521",
    " | ECCPUBLICBLOB 0 140 1 ECS5 | ECCPRIVATEBLOB 0 206 1 ECS6 | ECCFULLPUBLICBLOB 0 561 1 ECS5 | ECCFULLPRIVATEBLOB 0 627 1 ECS6",
    " | PUBLICBLOB 0 140 1 ECS5 0 | PRIVATEBLOB 0 206 1 ECS6 0",
    " | sign 0 132 0 132 | public 0 0 80090006 8009000d ECDSA_P521/22 ECDSA/12 521 521 132 80090029 80090011 521-521/0/521",
    "ECDSA nistP256 0: 0 0 0 0 ECDSA/12 ECDSA/12 256 256 64 80090029 nistP256/18 256-256/0/256",
    " | ECCPUBLICBLOB 0 72 1 ECS1 | ECCPRIVATEBLOB 0 104 1 ECS2 | ECCFULLPUBLICBLOB 0 289 1 ECS1 | ECCFULLPRIVATEBLOB 0 321 1 ECS2",
    " | PUBLICBLOB 0 72 1 ECS1 0 | PRIVATEBLOB 0 104 1 ECS2 0",
    " | sign 0 64 0 64 | public 0 0 80090006 8009000d ECDSA_P256/22 ECDSA/12 256 256 64 80090029 80090011 256-256/0/256",
    "ECDSA nistP384 0: 0 0 0 0 ECDSA/12 ECDSA/12 384 384 96 80090029 nistP384/18 384-384/0/384",
    " | ECCPUBLICBLOB 0 104 1 ECS3 | ECCPRIVATEBLOB 0 152 1 ECS4 | ECCFULLPUBLICBLOB 0 417 1 ECS3 | ECCFULLPRIVATEBLOB 0 465 1 ECS4",
    " | PUBLICBLOB 0 104 1 ECS3 0 | PRIVATEBLOB 0 152 1 ECS4 0",
    " | sign 0 96 0 96 | public 0 0 80090006 8009000d ECDSA_P384/22 ECDSA/12 384 384 96 80090029 80090011 384-384/0/384",
    "ECDSA nistP521 0: 0 0 0 0 ECDSA/12 ECDSA/12 521 521 132 80090029 nistP521/18 521-521/0/521",
    " | ECCPUBLICBLOB 0 140 1 ECS5 | ECCPRIVATEBLOB 0 206 1 ECS6 | ECCFULLPUBLICBLOB 0 561 1 ECS5 | ECCFULLPRIVATEBLOB 0 627 1 ECS6",
    " | PUBLICBLOB 0 140 1 ECS5 0 | PRIVATEBLOB 0 206 1 ECS6 0",
    " | sign 0 132 0 132 | public 0 0 80090006 8009000d ECDSA_P521/22 ECDSA/12 521 521 132 80090029 80090011 521-521/0/521",
    "ECDSA secP256r1 0: 0 0 0 0 ECDSA/12 ECDSA/12 256 256 64 80090029 secP256r1/20 256-256/0/256",
    " | ECCPUBLICBLOB 0 72 1 ECS1 | ECCPRIVATEBLOB 0 104 1 ECS2 | ECCFULLPUBLICBLOB 0 289 1 ECS1 | ECCFULLPRIVATEBLOB 0 321 1 ECS2",
    " | PUBLICBLOB 0 72 1 ECS1 0 | PRIVATEBLOB 0 104 1 ECS2 0",
    " | sign 0 64 0 64 | public 0 0 80090006 8009000d ECDSA_P256/22 ECDSA/12 256 256 64 80090029 80090011 256-256/0/256",
    "ECDSA brainpoolP256r1 0: 0 0 0 0 ECDSA/12 ECDSA/12 256 256 64 80090029 brainpoolP256r1/32 256-256/0/256",
    " | ECCPUBLICBLOB 0 72 1 ECDP | ECCPRIVATEBLOB 0 104 1 ECDV | ECCFULLPUBLICBLOB 0 289 1 ECDP | ECCFULLPRIVATEBLOB 0 321 1 ECDV",
    " | PUBLICBLOB 0 289 1 ECDP 0 | PRIVATEBLOB 0 321 1 ECDV 0",
    " | sign 0 64 0 64 | public 0 0 80090006 8009000d ECDSA/12 ECDSA/12 256 256 64 80090029 brainpoolP256r1/32 256-256/0/256",
    "ECDSA brainpoolP384r1 0: 0 0 0 0 ECDSA/12 ECDSA/12 384 384 96 80090029 brainpoolP384r1/32 384-384/0/384",
    " | ECCPUBLICBLOB 0 104 1 ECDP | ECCPRIVATEBLOB 0 152 1 ECDV | ECCFULLPUBLICBLOB 0 417 1 ECDP | ECCFULLPRIVATEBLOB 0 465 1 ECDV",
    " | PUBLICBLOB 0 417 1 ECDP 0 | PRIVATEBLOB 0 465 1 ECDV 0",
    " | sign 0 96 0 96 | public 0 0 80090006 8009000d ECDSA/12 ECDSA/12 384 384 96 80090029 brainpoolP384r1/32 384-384/0/384",
    "ECDH_P256 - 0: 0 0 0 ECDH_P256/20 ECDH/10 256 256 80090026 80090029 80090011 256-256/0/256",
    " | ECCPUBLICBLOB 0 72 1 ECK1 | ECCPRIVATEBLOB 0 104 1 ECK2 | ECCFULLPUBLICBLOB 0 289 1 ECK1 | ECCFULLPRIVATEBLOB 0 321 1 ECK2",
    " | PUBLICBLOB 0 72 1 ECK1 0 | PRIVATEBLOB 0 104 1 ECK2 0",
    " | sign 0 64 0 64 | public 0 0 80090006 8009000d ECDH_P256/20 ECDH/10 256 256 80090026 80090029 80090011 256-256/0/256",
    "ECDH_P384 - 0: 0 0 0 ECDH_P384/20 ECDH/10 384 384 80090026 80090029 80090011 384-384/0/384",
    " | ECCPUBLICBLOB 0 104 1 ECK3 | ECCPRIVATEBLOB 0 152 1 ECK4 | ECCFULLPUBLICBLOB 0 417 1 ECK3 | ECCFULLPRIVATEBLOB 0 465 1 ECK4",
    " | PUBLICBLOB 0 104 1 ECK3 0 | PRIVATEBLOB 0 152 1 ECK4 0",
    " | sign 0 96 0 96 | public 0 0 80090006 8009000d ECDH_P384/20 ECDH/10 384 384 80090026 80090029 80090011 384-384/0/384",
    "ECDH_P521 - 0: 0 0 0 ECDH_P521/20 ECDH/10 521 521 80090026 80090029 80090011 521-521/0/521",
    " | ECCPUBLICBLOB 0 140 1 ECK5 | ECCPRIVATEBLOB 0 206 1 ECK6 | ECCFULLPUBLICBLOB 0 561 1 ECK5 | ECCFULLPRIVATEBLOB 0 627 1 ECK6",
    " | PUBLICBLOB 0 140 1 ECK5 0 | PRIVATEBLOB 0 206 1 ECK6 0",
    " | sign 0 132 0 132 | public 0 0 80090006 8009000d ECDH_P521/20 ECDH/10 521 521 80090026 80090029 80090011 521-521/0/521",
    "ECDH nistP384 0: 0 0 0 0 ECDH/10 ECDH/10 384 384 80090026 80090029 nistP384/18 384-384/0/384",
    " | ECCPUBLICBLOB 0 104 1 ECK3 | ECCPRIVATEBLOB 0 152 1 ECK4 | ECCFULLPUBLICBLOB 0 417 1 ECK3 | ECCFULLPRIVATEBLOB 0 465 1 ECK4",
    " | PUBLICBLOB 0 104 1 ECK3 0 | PRIVATEBLOB 0 152 1 ECK4 0",
    " | sign 0 96 0 96 | public 0 0 80090006 8009000d ECDH_P384/20 ECDH/10 384 384 80090026 80090029 80090011 384-384/0/384",
    "ECDH brainpoolP256r1 0: 0 0 0 0 ECDH/10 ECDH/10 256 256 80090026 80090029 brainpoolP256r1/32 256-256/0/256",
    " | ECCPUBLICBLOB 0 72 1 ECKP | ECCPRIVATEBLOB 0 104 1 ECKV | ECCFULLPUBLICBLOB 0 289 1 ECKP | ECCFULLPRIVATEBLOB 0 321 1 ECKV",
    " | PUBLICBLOB 0 289 1 ECKP 0 | PRIVATEBLOB 0 321 1 ECKV 0",
    " | sign 0 64 0 64 | public 0 0 80090006 8009000d ECDH/10 ECDH/10 256 256 80090026 80090029 brainpoolP256r1/32 256-256/0/256",
    "RSA - 0: 0 0 0 RSA/8 RSA/8 1024 1024 128 128 80090011 512-16384/8/1024",
    " | RSAPUBLICBLOB 0 155 1 RSA1 | RSAFULLPRIVATEBLOB 0 603 1 RSA3 | NOTHING 80090027 | ECCPUBLICBLOB 8009000a",
    " | PUBLICBLOB 0 155 1 RSA1 0 | PRIVATEBLOB 0 283 1 RSA2 0",
    " | sign 0 128 0 128 | public 0 0 80090006 8009000d RSA/8 RSA/8 1024 1024 128 128 80090011 512-16384/8/1024",
    "RSA - 512: 0 0 0 0 RSA/8 RSA/8 512 512 64 64 80090011 512-16384/8/1024",
    " | RSAPUBLICBLOB 0 91 1 RSA1 | RSAFULLPRIVATEBLOB 0 315 1 RSA3 | NOTHING 80090027 | ECCPUBLICBLOB 8009000a",
    " | PUBLICBLOB 0 91 1 RSA1 0 | PRIVATEBLOB 0 155 1 RSA2 0",
    " | sign 0 64 0 64 | public 0 0 80090006 8009000d RSA/8 RSA/8 512 512 64 64 80090011 512-16384/8/1024",
    "RSA - 1024: 0 0 0 0 RSA/8 RSA/8 1024 1024 128 128 80090011 512-16384/8/1024",
    " | RSAPUBLICBLOB 0 155 1 RSA1 | RSAFULLPRIVATEBLOB 0 603 1 RSA3 | NOTHING 80090027 | ECCPUBLICBLOB 8009000a",
    " | PUBLICBLOB 0 155 1 RSA1 0 | PRIVATEBLOB 0 283 1 RSA2 0",
    " | sign 0 128 0 128 | public 0 0 80090006 8009000d RSA/8 RSA/8 1024 1024 128 128 80090011 512-16384/8/1024",
    "RSA - 1536: 0 0 0 0 RSA/8 RSA/8 1536 1536 192 192 80090011 512-16384/8/1024",
    " | RSAPUBLICBLOB 0 219 1 RSA1 | RSAFULLPRIVATEBLOB 0 891 1 RSA3 | NOTHING 80090027 | ECCPUBLICBLOB 8009000a",
    " | PUBLICBLOB 0 219 1 RSA1 0 | PRIVATEBLOB 0 411 1 RSA2 0",
    " | sign 0 192 0 192 | public 0 0 80090006 8009000d RSA/8 RSA/8 1536 1536 192 192 80090011 512-16384/8/1024",
    "DSA - 0: 0 0 0 DSA/8 DSA/8 1024 1024 40 80090029 80090011 512-3072/64/1024",
    " | DSAPUBLICBLOB 0 436 1 DSPB | DSAPRIVATEBLOB 0 456 1 DSPV | NOTHING 80090027 | ECCPUBLICBLOB 8009000a",
    " | PUBLICBLOB 0 436 1 DSPB 0 | PRIVATEBLOB 0 456 1 DSPV 0",
    " | sign 0 40 0 40 | public 0 0 80090006 8009000d DSA/8 DSA/8 1024 1024 40 80090029 80090011 512-3072/64/1024",
    "DSA - 1024: 0 0 0 0 DSA/8 DSA/8 1024 1024 40 80090029 80090011 512-3072/64/1024",
    " | DSAPUBLICBLOB 0 436 1 DSPB | DSAPRIVATEBLOB 0 456 1 DSPV | NOTHING 80090027 | ECCPUBLICBLOB 8009000a",
    " | PUBLICBLOB 0 436 1 DSPB 0 | PRIVATEBLOB 0 456 1 DSPV 0",
    " | sign 0 40 0 40 | public 0 0 80090006 8009000d DSA/8 DSA/8 1024 1024 40 80090029 80090011 512-3072/64/1024",
    "DSA - 512: 0 0 0 0 DSA/8 DSA/8 512 512 40 80090029 80090011 512-3072/64/1024",
    " | DSAPUBLICBLOB 0 244 1 DSPB | DSAPRIVATEBLOB 0 264 1 DSPV | NOTHING 80090027 | ECCPUBLICBLOB 8009000a",
    " | PUBLICBLOB 0 244 1 DSPB 0 | PRIVATEBLOB 0 264 1 DSPV 0",
    " | sign 0 40 0 40 | public 0 0 80090006 8009000d DSA/8 DSA/8 512 512 40 80090029 80090011 512-3072/64/1024",
    "ECDH_P256 - 0: 0 0 0ECDH_P256 - 0: 0 0 0 | agree 0 0 0 0 32 1 | hmac key 0 0 32 1 | ECDSA_P256 - 0: 0 0 0 agree 80090027 80090008",
    "ECDH_P521 - 0: 0 0 0ECDH_P521 - 0: 0 0 0 | agree 0 0 0 0 32 1 | hmac key 0 0 32 1 | ECDSA_P256 - 0: 0 0 0 agree 80090027 80090008",
    "ECDH nistP256 0: 0 0 0 0ECDH nistP256 0: 0 0 0 0 | agree 0 0 0 0 32 1 | hmac key 0 0 32 1 | ECDSA_P256 - 0: 0 0 0 agree 80090027 80090008",
    "ECDH brainpoolP256r1 0: 0 0 0 0ECDH brainpoolP256r1 0: 0 0 0 0 | agree 0 0 0 0 32 1 | hmac key 0 0 32 1 | ECDSA_P256 - 0: 0 0 0 agree 80090027 80090008",
    "known 0: 0 0 0 ECDSA_P256/22 ECDSA/12 256 256 64 80090029 80090011 256-256/0/256",
    "ECCPUBLICBLOB 0 72 454353312000000070ca754ef6781da78c4eaece12dc1ffc6b90ae1fe9d463374dc25cbc6a6cabe381854a092e38a226ae21a9062a0356ab4a6f8363f32ef142725d781593f3b342",
    "ECCPRIVATEBLOB 0 104 454353322000000070ca754ef6781da78c4eaece12dc1ffc6b90ae1fe9d463374dc25cbc6a6cabe381854a092e38a226ae21a9062a0356ab4a6f8363f32ef142725d781593f3b342a7ae52eccf4939c14f7343e08802331731817313adf2dc8ce7c5148bf71c7259",
    "ECCFULLPUBLICBLOB 0 289 4543533101000000010000000000000020000000200000000100000000000000ffffffff00000001000000000000000000000000ffffffffffffffffffffffffffffffff00000001000000000000000000000000fffffffffffffffffffffffc5ac635d8aa3a93e7b3ebbd55769886bc651d06b0cc53b0f63bce3c3e27d2604b6b17d1f2e12c4247f8bce6e563a440f277037d812deb33a0f4a13945d898c2964fe342e2fe1a7f9b8ee7eb4a7c0f9e162bce33576b315ececbb6406837bf51f5ffffffff00000000ffffffffffffffffbce6faada7179e84f3b9cac2fc6325510170ca754ef6781da78c4eaece12dc1ffc6b90ae1fe9d463374dc25cbc6a6cabe381854a092e38a226ae21a9062a0356ab4a6f8363f32ef142725d781593f3b342",
    "ECCFULLPRIVATEBLOB 0 321 4543533201000000010000000000000020000000200000000100000000000000ffffffff00000001000000000000000000000000ffffffffffffffffffffffffffffffff00000001000000000000000000000000fffffffffffffffffffffffc5ac635d8aa3a93e7b3ebbd55769886bc651d06b0cc53b0f63bce3c3e27d2604b6b17d1f2e12c4247f8bce6e563a440f277037d812deb33a0f4a13945d898c2964fe342e2fe1a7f9b8ee7eb4a7c0f9e162bce33576b315ececbb6406837bf51f5ffffffff00000000ffffffffffffffffbce6faada7179e84f3b9cac2fc6325510170ca754ef6781da78c4eaece12dc1ffc6b90ae1fe9d463374dc25cbc6a6cabe381854a092e38a226ae21a9062a0356ab4a6f8363f32ef142725d781593f3b342a7ae52eccf4939c14f7343e08802331731817313adf2dc8ce7c5148bf71c7259",
    "PKCS8_PRIVATEKEY 0 165 3081a2020100301306072a8648ce3d020106082a8648ce3d030107047930770201010420a7ae52eccf4939c14f7343e08802331731817313adf2dc8ce7c5148bf71c7259a00a06082a8648ce3d030107a1440342000470ca754ef6781da78c4eaece12dc1ffc6b90ae1fe9d463374dc25cbc6a6cabe381854a092e38a226ae21a9062a0356ab4a6f8363f32ef142725d781593f3b342a00d300b0603551d0f310403020080",
    "again 0 ECDSA_P256/22 ECDSA/12 256 256 64 80090029 80090011 256-256/0/256 broken 80092002",
    "known 1: 0 0 0 RSA/8 RSA/8 512 512 64 64 80090011 512-16384/8/1024",
    "PKCS8_PRIVATEKEY 0 346 30820156020100300d06092a864886f70d0101010500048201403082013c020100024100cf62b91441581bc50c9555b2d1fbd646a58c44fb32e4d9821535c4ce265fab2f4cf493d240b9a890da4eae8b6286df823de704cb281b2d41935132bf2d5855170203010001024055fe22ae7275fd75d4c4eb772db9165dcef17dfd075a7b928406faa75ca418cfd15e7cf93a6f254634b34745c75f9a08853a8ee318bd83583d232f94d3730d09022100fc88a020e126214d90374caae6156bcb919f0750ab7b258ecb218324f28c64dd022100d23b73cdca79c8fc5f6a2418e3b737408c3dda4979d24e5a97c54dc3077c1883022100a0b3acfadf6c2d5b37800958e3cc13e9da8451da63159dc3edbe28bf955e043d022100bb2af917cf5b0ba83c9e77d2bcf1c23c325f62f725812a0717b62e5c234ec55702210093b9c65db17e0c1f56fad8a0d11858dff11078361b382f19bfb5707e5803256e",
    "again 0 RSA/8 RSA/8 512 512 64 64 80090011 512-16384/8/1024 broken 80092002",
    "known 2: 0 0 0 ECDH_P256/20 ECDH/10 256 256 80090026 80090029 80090011 256-256/0/256",
    "PKCS8_PRIVATEKEY 0 165 3081a2020100301306072a8648ce3d020106082a8648ce3d030107047930770201010420a7ae52eccf4939c14f7343e08802331731817313adf2dc8ce7c5148bf71c7259a00a06082a8648ce3d030107a1440342000470ca754ef6781da78c4eaece12dc1ffc6b90ae1fe9d463374dc25cbc6a6cabe381854a092e38a226ae21a9062a0356ab4a6f8363f32ef142725d781593f3b342a00d300b0603551d0f310403020088",
    "again 0 ECDH_P256/20 ECDH/10 256 256 80090026 80090029 80090011 256-256/0/256 broken 80092002",
    "known 3: 0 0 0 ECDSA/12 ECDSA/12 256 256 64 80090029 brainpoolP256r1/32 256-256/0/256",
    "PKCS8_PRIVATEKEY 0 167 3081a4020100301406072a8648ce3d020106092b2403030208010107047a30780201010420622ba2a293b17f70680559331fe60909f48d6413aeb5a726c4dd22d0ca14cab6a00b06092b2403030208010107a14403420004a3200f038069c17e50d401f99bdcb6464e579bc1e8521319a38c4a2b0991a1b290755d42567b497b1bffb2e69d32e710dae129f993f210c4f3b9d90c386fd7d3a00d300b0603551d0f310403020080",
    "again 0 ECDSA/12 ECDSA/12 256 256 64 80090029 brainpoolP256r1/32 256-256/0/256 broken 80092002",
    "import 0 -: 80090029",
    "import 0 nistP256: 80090029",
    "import 0 brainpoolP384r1: 80090029",
    "import 0 nosuchcurve: 80090027",
    "import 0 brainpoolP256r1: 0 ECDSA/12 ECDSA/12 256 256 64 80090029 brainpoolP256r1/32 256-256/0/256",
    "import 1 -: 0 ECDSA_P256/22 ECDSA/12 256 256 64 80090029 80090011 256-256/0/256",
    "import 1 nistP256: 0 ECDSA_P256/22 ECDSA/12 256 256 64 80090029 80090011 256-256/0/256",
    "import 1 brainpoolP384r1: 0 ECDSA_P256/22 ECDSA/12 256 256 64 80090029 80090011 256-256/0/256",
    "import 1 nosuchcurve: 0 ECDSA_P256/22 ECDSA/12 256 256 64 80090029 80090011 256-256/0/256",
    "import 1 brainpoolP256r1: 0 ECDSA_P256/22 ECDSA/12 256 256 64 80090029 80090011 256-256/0/256",
    "import size 103: 80090029 80090027 80092002",
    "import size 8: 80090029 80090027 80092002",
    "import size 4: 80090029 80090027 80092002",
    "import size 0: 80090027 80090027 80090027",
    "stored 0: 0 0 0 open 0 0 1 ECDSA_P384/22 ECDSA/12 384 384 96 80090029 80090011 384-384/0/384 | sign 0 96 0 96 | public 0 0 80090006 8009000d ECDSA_P384/22 ECDSA/12 384 384 96 80090029 80090011 384-384/0/384 | delete 0",
    "stored 1: 0 0 0 0 open 0 0 1 ECDSA/12 ECDSA/12 256 256 64 80090029 brainpoolP256r1/32 256-256/0/256 | sign 0 64 0 64 | public 0 0 80090006 8009000d ECDSA/12 ECDSA/12 256 256 64 80090029 brainpoolP256r1/32 256-256/0/256 | delete 0",
    "stored 2: 0 0 0 open 0 0 1 ECDH_P521/20 ECDH/10 521 521 80090026 80090029 80090011 521-521/0/521 | sign 0 132 0 132 | public 0 0 80090006 8009000d ECDH_P521/20 ECDH/10 521 521 80090026 80090029 80090011 521-521/0/521 | delete 0",
    "stored 3: 0 0 0 0 open 0 0 1 ECDSA/12 ECDSA/12 256 256 64 80090029 nistP256/18 256-256/0/256 | sign 0 64 0 64 | public 0 0 80090006 8009000d ECDSA_P256/22 ECDSA/12 256 256 64 80090029 80090011 256-256/0/256 | delete 0",
    "stored 4: 0 0 0 0 open 0 0 1 DSA/8 DSA/8 1024 1024 40 80090029 80090011 512-3072/64/1024 | sign 0 40 0 40 | public 0 0 80090006 8009000d DSA/8 DSA/8 1024 1024 40 80090029 80090011 512-3072/64/1024 | delete 0",
    "stored 5: 0 0 0 0 open 0 0 1 RSA/8 RSA/8 1536 1536 192 192 80090011 512-16384/8/1024 | sign 0 192 0 192 | public 0 0 80090006 8009000d RSA/8 RSA/8 1536 1536 192 192 80090011 512-16384/8/1024 | delete 0",
    "RSA - 1024: 0 0 0 0 | length 0 0 RSA/8 RSA/8 1024 1024 128 128 80090011 512-16384/8/1024 | finalize 80090026",
    "ECDSA nistP256 256: 0 0 0 0 0 | curve 80090026 ECDSA/12 ECDSA/12 256 256 64 80090029 nistP256/18 256-256/0/256",
    "without a curve: ECDSA/12 ECDSA/12 0 80090027 80090027 80090029 80090011 112-528/1/0 | sign 80090027 | export 8009000b",
    "named import: 0 open 0 ECDH_P256/20 ECDH/10 256 256 80090026 80090029 80090011 256-256/0/256 | delete 0",
    "generic magic: 0 0 ECDSA 0 nistP256",
    "ECDSA nistP256 0: 0 0 0 0 | 0 import 0 ECDSA_P256/22 ECDSA/12 256 256 64 80090029 80090011 256-256/0/256 short 80090028 other curve 80090027 | 0 import 0 ECDSA_P256/22 ECDSA/12 256 256 64 80090029 80090011 256-256/0/256 short 80090029 other curve 80090029",
    "ECDSA brainpoolP256r1 0: 0 0 0 0 | 0 import 0 ECDSA/12 ECDSA/12 256 256 64 80090029 80090011 256-256/0/256 short 80090028 other curve 80090027 | 0 import 0 ECDSA/12 ECDSA/12 256 256 64 80090029 80090011 256-256/0/256 short 80090029 other curve 80090029",
    "algorithms 0: 0 RSA/3/14/0 DSA/5/10/0 ECDH/4/18/0 ECDH_P256/4/18/0 ECDH_P384/4/18/0 ECDH_P521/4/18/0 ECDSA/5/10/0 ECDSA_P256/5/10/0 ECDSA_P384/5/10/0 ECDSA_P521/5/10/0 AES/1/1/0 RC2/1/1/0 3DES/1/1/0 DES/1/1/0 DESX/1/1/0 3DES_112/1/1/0",
    "algorithms 4: 0 RSA/3/14/0",
    "algorithms 8: 0 ECDH/4/18/0 ECDH_P256/4/18/0 ECDH_P384/4/18/0 ECDH_P521/4/18/0",
    "algorithms 10: 0 RSA/3/14/0 DSA/5/10/0 ECDSA/5/10/0 ECDSA_P256/5/10/0 ECDSA_P384/5/10/0 ECDSA_P521/5/10/0",
    "RSA - 1024: 0 0 0 0",
    "MD5: oaep 0 128 0 3 0 3 1 80090027 | pss 0 128 0 80090006 | pkcs1 0 128 0 | pkcs1 80090027 128 | pss short 0",
    "SHA1: oaep 0 128 0 3 0 3 1 80090027 | pss 0 128 0 80090006 | pkcs1 0 128 0 | pkcs1 80090027 128 | pss short 0",
    "SHA256: oaep 0 128 0 3 0 3 1 80090027 | pss 0 128 0 80090006 | pkcs1 0 128 0 | pkcs1 80090027 128 | pss short 0",
    "SHA384: oaep 0 128 0 3 0 3 1 80090027 | pss 0 128 0 80090006 | pkcs1 0 128 0 | pkcs1 80090027 128 | pss short 0",
    "SHA512: oaep 80090027 128 | pss 80090027 128 | pkcs1 0 128 0 | pkcs1 80090027 128 | pss short 80090027",
    "NOTHING: oaep 80090027 128 | pss 80090027 128 | pkcs1 80090029 128 | pkcs1 80090029 128 | pss short 80090027",
    "(null): oaep 80090027 128 | pss 80090027 128 | pkcs1 0 128 0 | pkcs1 0 128 0 | pss short 80090027",
    "encrypt 0: 80090027 0",
    "encrypt 117: 0 128 0 117",
    "encrypt 118: 80090027 128",
    "no output: 0 128 | short output: 80090028 128 | rubbish: 80090027 | short input: 80090027",
    "RSA - 511: 0 80090029 0 0",
    "RSA - 520: 0 80090029 0 0",
    "RSA - 384: 0 80090029 0 0",
    "RSA - 16392: 0 80090029 0 0",
    "ECDSA_P256 - 256: 0 0 0 0",
    "ECDSA_P256 - 384: 0 80090029 0 0",
    "ECDSA - 256: 0 80090027 0 80090027",
    "ECDSA - 0: 0 0 80090027",
    "ECDH - 0: 0 0 80090027",
    "DSA - 500: 0 80090029 0 0",
    "DSA - 576: 0 0 0 0",
    "ECDSA_P224 - 0: 80090029",
    " - 0: 80090029",
    "ECDSA nosuchcurve 0: 0 80090027 0 80090027",
    "ECDSA_P256 nistP256 0: 0 80090026 0 0",
    "RSA nistP256 0: 0 80090026 0 0",
};

static NCRYPT_PROV_HANDLE Provider;
static ULONG Line;
static char Text[2048];

static
VOID
Add(
    _In_ PCSTR Format,
    ...)
{
    SIZE_T Length = strlen(Text);
    va_list Arguments;

    va_start(Arguments, Format);
    _vsnprintf(Text + Length, sizeof(Text) - 1 - Length, Format, Arguments);
    va_end(Arguments);
}

static
VOID
AddBytes(
    _In_ const BYTE *Data,
    _In_ ULONG Size)
{
    ULONG i;

    for (i = 0; i < Size; i++)
        Add("%02x", Data[i]);
}

static
VOID
Check(VOID)
{
    PCSTR Want = Line < _countof(Expected) ? Expected[Line] : "(nothing)";

    ok(!strcmp(Text, Want), "line %lu:\n    got  %s\n    want %s\n", Line, Text, Want);
    Line++;
    Text[0] = 0;
}

static
SECURITY_STATUS
SetDword(
    _In_ NCRYPT_KEY_HANDLE Key,
    _In_ PCWSTR Name,
    _In_ DWORD Value)
{
    return NCryptSetProperty(Key, Name, (PBYTE)&Value, sizeof(Value), 0);
}

static
VOID
AddProperties(
    _In_ NCRYPT_KEY_HANDLE Key)
{
    static const PCWSTR Names[] = { L"Algorithm Name", L"Algorithm Group", L"Length", L"PublicKeyLength", L"SignatureLength", L"Block Length", L"ECCCurveName", L"Lengths" };
    BYTE Value[128];
    ULONG i;

    for (i = 0; i < _countof(Names); i++)
    {
        DWORD Size = 0;
        SECURITY_STATUS Status = NCryptGetProperty(Key, Names[i], Value, sizeof(Value), &Size, 0);

        if (Status)
            Add(" %lx", Status);
        else if (i < 2 || i == 6)
            Add(" %ls/%lu", (PWSTR)Value, Size);
        else if (Size == sizeof(NCRYPT_SUPPORTED_LENGTHS))
            Add(" %lu-%lu/%lu/%lu", ((DWORD *)Value)[0], ((DWORD *)Value)[1], ((DWORD *)Value)[2], ((DWORD *)Value)[3]);
        else
            Add(" %lu", *(DWORD *)Value);
    }
}

static
VOID
AddBlob(
    _In_ NCRYPT_KEY_HANDLE Key,
    _In_ PCWSTR Type)
{
    BYTE Blob[1024];
    DWORD Size = 0, Needed = 0;
    SECURITY_STATUS Status;

    Status = NCryptExportKey(Key, 0, Type, NULL, NULL, 0, &Needed, 0);
    Add(" | %ls %lx", Type, Status);
    if (Status)
        return;
    Status = NCryptExportKey(Key, 0, Type, NULL, Blob, sizeof(Blob), &Size, 0);
    if (Status)
        Add(" %lx", Status);
    else
        Add(" %lu %d %.4s", Size, Size == Needed, (char *)Blob);
}

static
VOID
AddGenericBlobs(
    _In_ NCRYPT_KEY_HANDLE Key)
{
    static const PCWSTR Types[] = { BCRYPT_PUBLIC_KEY_BLOB, BCRYPT_PRIVATE_KEY_BLOB };
    BYTE Blob[1024];
    ULONG i;

    for (i = 0; i < _countof(Types); i++)
    {
        NCRYPT_KEY_HANDLE Copy = 0;
        DWORD Size = 0;

        AddBlob(Key, Types[i]);
        if (NCryptExportKey(Key, 0, Types[i], NULL, Blob, sizeof(Blob), &Size, 0))
            continue;
        Add(" %lx", NCryptImportKey(Provider, 0, Types[i], NULL, &Copy, Blob, Size, 0));
        if (Copy)
            NCryptFreeObject(Copy);
    }
}

static
NCRYPT_KEY_HANDLE
Create(
    _In_ PCWSTR Algorithm,
    _In_opt_ PCWSTR Curve,
    _In_ DWORD Length)
{
    NCRYPT_KEY_HANDLE Key = 0;
    SECURITY_STATUS Status;

    Status = NCryptCreatePersistedKey(Provider, &Key, Algorithm, NULL, 0, 0);
    Add("%ls %ls %lu: %lx", Algorithm, Curve ? Curve : L"-", Length, Status);
    if (Status)
        return 0;
    if (Curve)
        Add(" %lx", NCryptSetProperty(Key, NCRYPT_ECC_CURVE_NAME_PROPERTY, (PBYTE)Curve, (lstrlenW(Curve) + 1) * sizeof(WCHAR), 0));
    if (Length)
        Add(" %lx", SetDword(Key, NCRYPT_LENGTH_PROPERTY, Length));
    Add(" %lx", SetDword(Key, NCRYPT_EXPORT_POLICY_PROPERTY, NCRYPT_ALLOW_PLAINTEXT_EXPORT_FLAG));
    Status = NCryptFinalizeKey(Key, 0);
    Add(" %lx", Status);
    if (!Status)
        return Key;
    NCryptFreeObject(Key);
    return 0;
}

static
VOID
TestSignature(
    _In_ NCRYPT_KEY_HANDLE Key,
    _In_opt_ PCWSTR Curve,
    _In_ PCWSTR BlobType)
{
    BCRYPT_PKCS1_PADDING_INFO Pkcs1 = { BCRYPT_SHA256_ALGORITHM };
    BOOL Rsa = BlobType[0] == 'R';
    PVOID Padding = Rsa ? &Pkcs1 : NULL;
    DWORD Flags = Rsa ? BCRYPT_PAD_PKCS1 : 0;
    NCryptBuffer Buffer = { Curve ? (lstrlenW(Curve) + 1) * sizeof(WCHAR) : 0, NCRYPTBUFFER_ECC_CURVE_NAME, (PVOID)Curve };
    NCryptBufferDesc Parameters = { NCRYPTBUFFER_VERSION, 1, &Buffer };
    BYTE Hash[32], Signature[512], Blob[1024];
    NCRYPT_KEY_HANDLE Public = 0;
    DWORD Size = 0, BlobSize = 0;
    SECURITY_STATUS Status;

    memset(Hash, 0x11, sizeof(Hash));
    Status = NCryptSignHash(Key, Padding, Hash, BlobType[0] == 'D' ? 20 : 32, NULL, 0, &Size, Flags);
    Add(" | sign %lx %lu", Status, Size);
    Status = NCryptSignHash(Key, Padding, Hash, BlobType[0] == 'D' ? 20 : 32, Signature, sizeof(Signature), &Size, Flags);
    Add(" %lx %lu", Status, Size);
    if (Status)
        return;
    if (NCryptExportKey(Key, 0, BlobType, NULL, Blob, sizeof(Blob), &BlobSize, 0))
        return;
    Status = NCryptImportKey(Provider, 0, BlobType, Curve ? &Parameters : NULL, &Public, Blob, BlobSize, 0);
    Add(" | public %lx", Status);
    if (Status)
        return;
    Add(" %lx", NCryptVerifySignature(Public, Padding, Hash, BlobType[0] == 'D' ? 20 : 32, Signature, Size, Flags));
    Hash[0] ^= 1;
    Add(" %lx", NCryptVerifySignature(Public, Padding, Hash, BlobType[0] == 'D' ? 20 : 32, Signature, Size, Flags));
    Add(" %lx", NCryptSignHash(Public, Padding, Hash, BlobType[0] == 'D' ? 20 : 32, Signature, sizeof(Signature), &Size, Flags));
    AddProperties(Public);
    NCryptFreeObject(Public);
}

static
VOID
TestAlgorithm(
    _In_ PCWSTR Algorithm,
    _In_opt_ PCWSTR Curve,
    _In_ DWORD Length)
{
    PCWSTR Type = Algorithm[0] == 'R' ? BCRYPT_RSAPUBLIC_BLOB : Algorithm[0] == 'D' ? BCRYPT_DSA_PUBLIC_BLOB : BCRYPT_ECCPUBLIC_BLOB;
    NCRYPT_KEY_HANDLE Key = Create(Algorithm, Curve, Length);

    if (!Key)
    {
        Check();
        return;
    }
    AddProperties(Key);
    Check();
    AddBlob(Key, Type);
    AddBlob(Key, Algorithm[0] == 'R' ? BCRYPT_RSAFULLPRIVATE_BLOB : Algorithm[0] == 'D' ? BCRYPT_DSA_PRIVATE_BLOB : BCRYPT_ECCPRIVATE_BLOB);
    AddBlob(Key, Algorithm[0] == 'E' ? BCRYPT_ECCFULLPUBLIC_BLOB : L"NOTHING");
    AddBlob(Key, Algorithm[0] == 'E' ? BCRYPT_ECCFULLPRIVATE_BLOB : BCRYPT_ECCPUBLIC_BLOB);
    Check();
    AddGenericBlobs(Key);
    Check();
    TestSignature(Key, Curve, Type);
    Check();
    NCryptFreeObject(Key);
}

static
VOID
TestAgreement(
    _In_ PCWSTR Algorithm,
    _In_opt_ PCWSTR Curve)
{
    NCRYPT_KEY_HANDLE A = Create(Algorithm, Curve, 0), B = Create(Algorithm, Curve, 0), Other;
    BCryptBuffer Hash = { sizeof(BCRYPT_SHA256_ALGORITHM), KDF_HASH_ALGORITHM, (PVOID)BCRYPT_SHA256_ALGORITHM };
    BCryptBufferDesc Parameters = { BCRYPTBUFFER_VERSION, 1, &Hash };
    NCRYPT_SECRET_HANDLE X = 0, Y = 0;
    BYTE KeyA[64], KeyB[64];
    DWORD Size = 0, SizeB = 0;

    if (A && B)
    {
        Add(" | agree %lx", NCryptSecretAgreement(A, B, &X, 0));
        Add(" %lx", NCryptSecretAgreement(B, A, &Y, 0));
        Add(" %lx", NCryptDeriveKey(X, BCRYPT_KDF_HASH, &Parameters, KeyA, sizeof(KeyA), &Size, 0));
        Add(" %lx", NCryptDeriveKey(Y, BCRYPT_KDF_HASH, &Parameters, KeyB, sizeof(KeyB), &SizeB, 0));
        Add(" %lu %d", Size, Size == SizeB && !memcmp(KeyA, KeyB, Size));
        Add(" | hmac key %lx", NCryptDeriveKey(X, BCRYPT_KDF_HMAC, &Parameters, KeyA, sizeof(KeyA), &Size, KDF_USE_SECRET_AS_HMAC_KEY_FLAG));
        Add(" %lx", NCryptDeriveKey(Y, BCRYPT_KDF_HMAC, &Parameters, KeyB, sizeof(KeyB), &SizeB, KDF_USE_SECRET_AS_HMAC_KEY_FLAG));
        Add(" %lu %d", Size, Size == SizeB && !memcmp(KeyA, KeyB, Size));
        NCryptFreeObject(X);
        NCryptFreeObject(Y);
        Add(" | ");
        Other = Create(BCRYPT_ECDSA_P256_ALGORITHM, NULL, 0);
        X = 0;
        Add(" agree %lx", NCryptSecretAgreement(A, Other, &X, 0));
        Add(" %lx", NCryptSecretAgreement(Other, Other, &X, 0));
        NCryptFreeObject(Other);
    }
    Check();
    if (A)
        NCryptFreeObject(A);
    if (B)
        NCryptFreeObject(B);
}

static
VOID
TestKnownKeys(VOID)
{
    static const PCWSTR EccTypes[] = { BCRYPT_ECCPUBLIC_BLOB, BCRYPT_ECCPRIVATE_BLOB, BCRYPT_ECCFULLPUBLIC_BLOB, BCRYPT_ECCFULLPRIVATE_BLOB, NCRYPT_PKCS8_PRIVATE_KEY_BLOB };
    static const PCWSTR Pkcs8Types[] = { NCRYPT_PKCS8_PRIVATE_KEY_BLOB };
    NCryptBuffer Curve = { sizeof(BCRYPT_ECC_CURVE_BRAINPOOLP256R1), NCRYPTBUFFER_ECC_CURVE_NAME, (PVOID)BCRYPT_ECC_CURVE_BRAINPOOLP256R1 };
    NCryptBufferDesc Parameters = { NCRYPTBUFFER_VERSION, 1, &Curve };
    BYTE EcdhKey[sizeof(EccKey)];
    struct { BYTE *Blob; DWORD Size; PCWSTR Type; NCryptBufferDesc *Parameters; } Keys[] =
    {
        { EccKey, sizeof(EccKey), BCRYPT_ECCPRIVATE_BLOB, NULL },
        { RsaKey, sizeof(RsaKey), BCRYPT_RSAFULLPRIVATE_BLOB, NULL },
        { EcdhKey, sizeof(EcdhKey), BCRYPT_ECCPRIVATE_BLOB, NULL },
        { BrainpoolKey, sizeof(BrainpoolKey), BCRYPT_ECCPRIVATE_BLOB, &Parameters },
    };
    NCRYPT_KEY_HANDLE Key;
    BYTE Blob[512];
    DWORD Size;
    SECURITY_STATUS Status;
    ULONG i, Pass;

    memcpy(EcdhKey, EccKey, sizeof(EcdhKey));
    ((BCRYPT_ECCKEY_BLOB *)EcdhKey)->dwMagic = BCRYPT_ECDH_PRIVATE_P256_MAGIC;
    for (Pass = 0; Pass < _countof(Keys); Pass++)
    {
        const PCWSTR *Types = Pass ? Pkcs8Types : EccTypes;
        ULONG Count = Pass ? _countof(Pkcs8Types) : _countof(EccTypes);

        Key = 0;
        Status = NCryptImportKey(Provider, 0, Keys[Pass].Type, Keys[Pass].Parameters, &Key, Keys[Pass].Blob, Keys[Pass].Size, NCRYPT_DO_NOT_FINALIZE_FLAG);
        Add("known %lu: %lx", Pass, Status);
        if (Status)
        {
            Check();
            continue;
        }
        Add(" %lx", SetDword(Key, NCRYPT_EXPORT_POLICY_PROPERTY, NCRYPT_ALLOW_PLAINTEXT_EXPORT_FLAG));
        Add(" %lx", NCryptFinalizeKey(Key, 0));
        AddProperties(Key);
        Check();
        for (i = 0; i < Count; i++)
        {
            Size = 0;
            Status = NCryptExportKey(Key, 0, Types[i], NULL, Blob, sizeof(Blob), &Size, 0);
            Add("%ls %lx %lu ", Types[i], Status, Size);
            if (!Status)
                AddBytes(Blob, Size);
            Check();
            if (!Status && !lstrcmpW(Types[i], NCRYPT_PKCS8_PRIVATE_KEY_BLOB))
            {
                NCRYPT_KEY_HANDLE Copy = 0;

                Status = NCryptImportKey(Provider, 0, NCRYPT_PKCS8_PRIVATE_KEY_BLOB, NULL, &Copy, Blob, Size, 0);
                Add("again %lx", Status);
                if (!Status)
                {
                    AddProperties(Copy);
                    NCryptFreeObject(Copy);
                }
                Blob[Size / 2]++;
                Blob[1]++;
                Copy = 0;
                Status = NCryptImportKey(Provider, 0, NCRYPT_PKCS8_PRIVATE_KEY_BLOB, NULL, &Copy, Blob, Size, 0);
                Add(" broken %lx", Status);
                if (!Status)
                    NCryptFreeObject(Copy);
                Check();
            }
        }
        NCryptFreeObject(Key);
    }
}

static
SECURITY_STATUS
SignPss(
    _In_ NCRYPT_KEY_HANDLE Key,
    _In_ BCRYPT_PSS_PADDING_INFO *Padding,
    _In_ BYTE *Hash,
    _In_ DWORD HashSize,
    _Out_ BYTE *Signature,
    _In_ DWORD SignatureSize,
    _Out_ DWORD *Size)
{
    SECURITY_STATUS Status;

    _SEH2_TRY
    {
        Status = NCryptSignHash(Key, Padding, Hash, HashSize, Signature, SignatureSize, Size, NCRYPT_PAD_PSS_FLAG);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

static
VOID
TestStates(VOID)
{
    static const PCWSTR Types[] = { BCRYPT_ECCFULLPUBLIC_BLOB, BCRYPT_ECCFULLPRIVATE_BLOB };
    static const PCWSTR Curves[] = { BCRYPT_ECC_CURVE_NISTP256, BCRYPT_ECC_CURVE_BRAINPOOLP256R1 };
    static const WCHAR Name[] = L"LiberNT named import";
    NCryptBuffer Buffers[] =
    {
        { sizeof(Name), NCRYPTBUFFER_PKCS_KEY_NAME, (PVOID)Name },
        { sizeof(BCRYPT_ECC_CURVE_NISTP256), NCRYPTBUFFER_ECC_CURVE_NAME, (PVOID)BCRYPT_ECC_CURVE_NISTP256 },
    };
    NCryptBufferDesc Named = { NCRYPTBUFFER_VERSION, 1, Buffers }, Curve = { NCRYPTBUFFER_VERSION, 1, Buffers + 1 };
    BYTE Blob[1024], Generic[sizeof(EccKey)];
    NCRYPT_KEY_HANDLE Key;
    SECURITY_STATUS Status;
    DWORD Size;
    ULONG i, j;

    Key = Create(BCRYPT_RSA_ALGORITHM, NULL, 1024);
    if (Key)
    {
        Add(" | length %lx", SetDword(Key, NCRYPT_LENGTH_PROPERTY, 2048));
        Add(" %lx", SetDword(Key, NCRYPT_LENGTH_PROPERTY, 1024));
        AddProperties(Key);
        Add(" | finalize %lx", NCryptFinalizeKey(Key, 0));
        NCryptFreeObject(Key);
    }
    Check();
    Key = Create(BCRYPT_ECDSA_ALGORITHM, BCRYPT_ECC_CURVE_NISTP256, 256);
    if (Key)
    {
        Add(" | curve %lx", NCryptSetProperty(Key, NCRYPT_ECC_CURVE_NAME_PROPERTY, (PBYTE)BCRYPT_ECC_CURVE_NISTP384, sizeof(BCRYPT_ECC_CURVE_NISTP384), 0));
        AddProperties(Key);
        NCryptFreeObject(Key);
    }
    Check();
    Key = 0;
    if (!NCryptCreatePersistedKey(Provider, &Key, BCRYPT_ECDSA_ALGORITHM, NULL, 0, 0))
    {
        Add("without a curve:");
        AddProperties(Key);
        Size = 0;
        Add(" | sign %lx", NCryptSignHash(Key, NULL, Blob, 32, Blob, 64, &Size, 0));
        Add(" | export %lx", NCryptExportKey(Key, 0, BCRYPT_ECCPUBLIC_BLOB, NULL, Blob, sizeof(Blob), &Size, 0));
        NCryptFreeObject(Key);
    }
    Check();

    memcpy(Generic, EccKey, sizeof(Generic));
    ((BCRYPT_ECCKEY_BLOB *)Generic)->dwMagic = BCRYPT_ECDH_PRIVATE_P256_MAGIC;
    Key = 0;
    Status = NCryptImportKey(Provider, 0, BCRYPT_ECCPRIVATE_BLOB, &Named, &Key, Generic, sizeof(Generic), NCRYPT_OVERWRITE_KEY_FLAG);
    Add("named import: %lx", Status);
    if (!Status)
    {
        NCryptFreeObject(Key);
        Key = 0;
        Status = NCryptOpenKey(Provider, &Key, Name, 0, 0);
        Add(" open %lx", Status);
        if (!Status)
        {
            AddProperties(Key);
            Add(" | delete %lx", NCryptDeleteKey(Key, 0));
        }
    }
    Check();
    ((BCRYPT_ECCKEY_BLOB *)Generic)->dwMagic = BCRYPT_ECDSA_PRIVATE_GENERIC_MAGIC;
    Key = 0;
    Status = NCryptImportKey(Provider, 0, BCRYPT_ECCPRIVATE_BLOB, &Curve, &Key, Generic, sizeof(Generic), 0);
    Add("generic magic: %lx", Status);
    if (!Status)
    {
        BYTE Value[64];

        Status = NCryptGetProperty(Key, NCRYPT_ALGORITHM_PROPERTY, Value, sizeof(Value), &Size, 0);
        Add(" %lx %ls", Status, Status ? L"" : (PWSTR)Value);
        Status = NCryptGetProperty(Key, NCRYPT_ECC_CURVE_NAME_PROPERTY, Value, sizeof(Value), &Size, 0);
        Add(" %lx %ls", Status, Status ? L"" : (PWSTR)Value);
        NCryptFreeObject(Key);
    }
    Check();

    for (i = 0; i < _countof(Curves); i++)
    {
        Key = Create(BCRYPT_ECDSA_ALGORITHM, Curves[i], 0);
        for (j = 0; Key && j < _countof(Types); j++)
        {
            NCRYPT_KEY_HANDLE Copy = 0;

            Size = 0;
            Status = NCryptExportKey(Key, 0, Types[j], NULL, Blob, sizeof(Blob), &Size, 0);
            Add(" | %lx", Status);
            if (Status)
                continue;
            Status = NCryptImportKey(Provider, 0, Types[j], NULL, &Copy, Blob, Size, 0);
            Add(" import %lx", Status);
            if (!Status)
            {
                AddProperties(Copy);
                NCryptFreeObject(Copy);
            }
            Add(" short %lx", NCryptImportKey(Provider, 0, Types[j], NULL, &Copy, Blob, Size - 1, 0));
            Blob[40] ^= 1;
            Add(" other curve %lx", NCryptImportKey(Provider, 0, Types[j], NULL, &Copy, Blob, Size, 0));
        }
        Check();
        if (Key)
            NCryptFreeObject(Key);
    }
}

static
VOID
TestList(VOID)
{
    static const DWORD Operations[] = { 0, NCRYPT_ASYMMETRIC_ENCRYPTION_OPERATION, NCRYPT_SECRET_AGREEMENT_OPERATION, NCRYPT_SIGNATURE_OPERATION };
    ULONG i;

    for (i = 0; i < _countof(Operations); i++)
    {
        NCryptAlgorithmName *Names = NULL;
        DWORD Count = 0, j;
        SECURITY_STATUS Status = NCryptEnumAlgorithms(Provider, Operations[i], &Count, &Names, 0);

        Add("algorithms %lx: %lx", Operations[i], Status);
        for (j = 0; !Status && j < Count; j++)
        {
            /* TODO: DH and the key derivation algorithms are missing in LiberNT */
            if (lstrcmpW(Names[j].pszName, NCRYPT_DH_ALGORITHM) && Names[j].dwClass <= BCRYPT_SIGNATURE_INTERFACE)
                Add(" %ls/%lx/%lx/%lx", Names[j].pszName, Names[j].dwClass, Names[j].dwAlgOperations, Names[j].dwFlags);
        }
        if (!Status)
            NCryptFreeBuffer(Names);
        Check();
    }
}

static
VOID
TestRsaPadding(VOID)
{
    static const PCWSTR Hashes[] = { BCRYPT_MD5_ALGORITHM, BCRYPT_SHA1_ALGORITHM, BCRYPT_SHA256_ALGORITHM, BCRYPT_SHA384_ALGORITHM, BCRYPT_SHA512_ALGORITHM, L"NOTHING", NULL };
    static const DWORD Lengths[] = { 16, 20, 32, 48, 64, 32, 32 };
    NCRYPT_KEY_HANDLE Key = Create(BCRYPT_RSA_ALGORITHM, NULL, 1024);
    BYTE Data[256], Output[256], Plain[256];
    DWORD Size, PlainSize, i, j;

    Check();
    if (!Key)
        return;
    memset(Data, 0x22, sizeof(Data));
    for (i = 0; i < _countof(Hashes); i++)
    {
        BCRYPT_OAEP_PADDING_INFO Oaep = { Hashes[i], (PUCHAR)"label", 5 };
        BCRYPT_PKCS1_PADDING_INFO Pkcs1 = { Hashes[i] };
        BCRYPT_PSS_PADDING_INFO Pss = { Hashes[i], Lengths[i] };
        SECURITY_STATUS Status;

        Size = PlainSize = 0;
        Status = NCryptEncrypt(Key, Data, 3, &Oaep, Output, sizeof(Output), &Size, NCRYPT_PAD_OAEP_FLAG);
        Add("%ls: oaep %lx %lu", Hashes[i] ? Hashes[i] : L"(null)", Status, Size);
        if (!Status)
        {
            Add(" %lx", NCryptDecrypt(Key, Output, Size, &Oaep, NULL, 0, &PlainSize, NCRYPT_PAD_OAEP_FLAG));
            Add(" %lu", PlainSize);
            Add(" %lx", NCryptDecrypt(Key, Output, Size, &Oaep, Plain, sizeof(Plain), &PlainSize, NCRYPT_PAD_OAEP_FLAG));
            Add(" %lu %d", PlainSize, !memcmp(Plain, Data, 3));
            Oaep.cbLabel = 4;
            Add(" %lx", NCryptDecrypt(Key, Output, Size, &Oaep, Plain, sizeof(Plain), &PlainSize, NCRYPT_PAD_OAEP_FLAG));
        }
        Size = 0;
        Status = SignPss(Key, &Pss, Data, Lengths[i], Output, sizeof(Output), &Size);
        Add(" | pss %lx %lu", Status, Size);
        if (!Status)
        {
            Add(" %lx", NCryptVerifySignature(Key, &Pss, Data, Lengths[i], Output, Size, NCRYPT_PAD_PSS_FLAG));
            Output[5] ^= 1;
            Add(" %lx", NCryptVerifySignature(Key, &Pss, Data, Lengths[i], Output, Size, NCRYPT_PAD_PSS_FLAG));
        }
        for (j = 0; j < 2; j++)
        {
            Size = 0;
            Status = NCryptSignHash(Key, &Pkcs1, Data, Lengths[i] - j, Output, sizeof(Output), &Size, NCRYPT_PAD_PKCS1_FLAG);
            Add(" | pkcs1 %lx %lu", Status, Size);
            if (!Status)
                Add(" %lx", NCryptVerifySignature(Key, &Pkcs1, Data, Lengths[i] - j, Output, Size, NCRYPT_PAD_PKCS1_FLAG));
        }
        Add(" | pss short %lx", SignPss(Key, &Pss, Data, Lengths[i] - 1, Output, sizeof(Output), &Size));
        Check();
    }
    for (i = 0; i < 3; i++)
    {
        static const DWORD Input[] = { 0, 117, 118 };
        SECURITY_STATUS Status;

        Size = PlainSize = 0;
        Status = NCryptEncrypt(Key, Data, Input[i], NULL, Output, sizeof(Output), &Size, NCRYPT_PAD_PKCS1_FLAG);
        Add("encrypt %lu: %lx %lu", Input[i], Status, Size);
        if (!Status)
        {
            Status = NCryptDecrypt(Key, Output, Size, NULL, Plain, sizeof(Plain), &PlainSize, NCRYPT_PAD_PKCS1_FLAG);
            Add(" %lx %lu", Status, PlainSize);
        }
        Check();
    }
    Size = 0;
    Add("no output: %lx", NCryptEncrypt(Key, Data, 3, NULL, NULL, 0, &Size, NCRYPT_PAD_PKCS1_FLAG));
    Add(" %lu", Size);
    Add(" | short output: %lx", NCryptEncrypt(Key, Data, 3, NULL, Output, 100, &Size, NCRYPT_PAD_PKCS1_FLAG));
    Add(" %lu", Size);
    Add(" | rubbish: %lx", NCryptDecrypt(Key, Data, 128, NULL, Plain, sizeof(Plain), &Size, NCRYPT_PAD_PKCS1_FLAG));
    Add(" | short input: %lx", NCryptDecrypt(Key, Data, 100, NULL, Plain, sizeof(Plain), &Size, NCRYPT_PAD_PKCS1_FLAG));
    Check();
    NCryptFreeObject(Key);
}

static
VOID
TestLengths(VOID)
{
    static const struct { PCWSTR Algorithm; DWORD Length; } Tests[] =
    {
        { BCRYPT_RSA_ALGORITHM, 511 }, { BCRYPT_RSA_ALGORITHM, 520 }, { BCRYPT_RSA_ALGORITHM, 384 }, { BCRYPT_RSA_ALGORITHM, 16392 },
        { BCRYPT_ECDSA_P256_ALGORITHM, 256 }, { BCRYPT_ECDSA_P256_ALGORITHM, 384 }, { BCRYPT_ECDSA_ALGORITHM, 256 }, { BCRYPT_ECDSA_ALGORITHM, 0 },
        { BCRYPT_ECDH_ALGORITHM, 0 }, { BCRYPT_DSA_ALGORITHM, 500 }, { BCRYPT_DSA_ALGORITHM, 576 }, { L"ECDSA_P224", 0 }, { L"", 0 },
    };
    NCRYPT_KEY_HANDLE Key;
    ULONG i;

    for (i = 0; i < _countof(Tests); i++)
    {
        Key = Create(Tests[i].Algorithm, NULL, Tests[i].Length);
        Check();
        if (Key)
            NCryptFreeObject(Key);
    }
    Create(BCRYPT_ECDSA_ALGORITHM, L"nosuchcurve", 0);
    Check();
    Create(BCRYPT_ECDSA_P256_ALGORITHM, BCRYPT_ECC_CURVE_NISTP256, 0);
    Check();
    Create(BCRYPT_RSA_ALGORITHM, BCRYPT_ECC_CURVE_NISTP256, 0);
    Check();
}

static
VOID
TestImport(VOID)
{
    static const PCWSTR Curves[] = { NULL, BCRYPT_ECC_CURVE_NISTP256, BCRYPT_ECC_CURVE_BRAINPOOLP384R1, L"nosuchcurve", BCRYPT_ECC_CURVE_BRAINPOOLP256R1 };
    BYTE *Blobs[] = { BrainpoolKey, EccKey };
    ULONG i, j;

    for (j = 0; j < _countof(Blobs); j++)
    {
        for (i = 0; i < _countof(Curves); i++)
        {
            NCryptBuffer Buffer = { Curves[i] ? (lstrlenW(Curves[i]) + 1) * sizeof(WCHAR) : 0, NCRYPTBUFFER_ECC_CURVE_NAME, (PVOID)Curves[i] };
            NCryptBufferDesc Parameters = { NCRYPTBUFFER_VERSION, 1, &Buffer };
            NCRYPT_KEY_HANDLE Key = 0;
            SECURITY_STATUS Status;

            Status = NCryptImportKey(Provider, 0, BCRYPT_ECCPRIVATE_BLOB, Curves[i] ? &Parameters : NULL, &Key, Blobs[j], 104, 0);
            Add("import %lu %ls: %lx", j, Curves[i] ? Curves[i] : L"-", Status);
            if (!Status)
            {
                AddProperties(Key);
                NCryptFreeObject(Key);
            }
            Check();
        }
    }
    for (i = 0; i < 4; i++)
    {
        static const DWORD Sizes[] = { 103, 8, 4, 0 };
        NCRYPT_KEY_HANDLE Key = 0;

        Add("import size %lu: %lx", Sizes[i], NCryptImportKey(Provider, 0, BCRYPT_ECCPRIVATE_BLOB, NULL, &Key, EccKey, Sizes[i], 0));
        Add(" %lx", NCryptImportKey(Provider, 0, BCRYPT_ECCPUBLIC_BLOB, NULL, &Key, EccKey, Sizes[i], 0));
        Add(" %lx", NCryptImportKey(Provider, 0, NCRYPT_PKCS8_PRIVATE_KEY_BLOB, NULL, &Key, EccKey, Sizes[i], 0));
        Check();
    }
}

static
VOID
TestStored(VOID)
{
    static const struct { PCWSTR Algorithm; PCWSTR Curve; DWORD Length; PCWSTR Type; } Tests[] =
    {
        { BCRYPT_ECDSA_P384_ALGORITHM, NULL, 0, BCRYPT_ECCPUBLIC_BLOB }, { BCRYPT_ECDSA_ALGORITHM, BCRYPT_ECC_CURVE_BRAINPOOLP256R1, 0, BCRYPT_ECCPUBLIC_BLOB },
        { BCRYPT_ECDH_P521_ALGORITHM, NULL, 0, BCRYPT_ECCPUBLIC_BLOB }, { BCRYPT_ECDSA_ALGORITHM, BCRYPT_ECC_CURVE_NISTP256, 0, BCRYPT_ECCPUBLIC_BLOB },
        { BCRYPT_DSA_ALGORITHM, NULL, 1024, BCRYPT_DSA_PUBLIC_BLOB }, { BCRYPT_RSA_ALGORITHM, NULL, 1536, BCRYPT_RSAPUBLIC_BLOB },
    };
    static const WCHAR Name[] = L"LiberNT key algorithms";
    BYTE Before[1024], After[1024];
    ULONG i;

    for (i = 0; i < _countof(Tests); i++)
    {
        NCRYPT_KEY_HANDLE Key = 0;
        DWORD Size = 0, Again = 0;
        SECURITY_STATUS Status;

        Status = NCryptCreatePersistedKey(Provider, &Key, Tests[i].Algorithm, Name, 0, NCRYPT_OVERWRITE_KEY_FLAG);
        Add("stored %lu: %lx", i, Status);
        if (!Status)
        {
            if (Tests[i].Curve)
                Add(" %lx", NCryptSetProperty(Key, NCRYPT_ECC_CURVE_NAME_PROPERTY, (PBYTE)Tests[i].Curve, (lstrlenW(Tests[i].Curve) + 1) * sizeof(WCHAR), 0));
            if (Tests[i].Length)
                Add(" %lx", SetDword(Key, NCRYPT_LENGTH_PROPERTY, Tests[i].Length));
            Add(" %lx", NCryptFinalizeKey(Key, 0));
            Add(" %lx", NCryptExportKey(Key, 0, Tests[i].Type, NULL, Before, sizeof(Before), &Size, 0));
            NCryptFreeObject(Key);
            Key = 0;
            Status = NCryptOpenKey(Provider, &Key, Name, 0, 0);
            Add(" open %lx", Status);
            if (!Status)
            {
                Add(" %lx", NCryptExportKey(Key, 0, Tests[i].Type, NULL, After, sizeof(After), &Again, 0));
                Add(" %d", Size == Again && !memcmp(Before, After, Size));
                AddProperties(Key);
                TestSignature(Key, Tests[i].Curve, Tests[i].Type);
                Add(" | delete %lx", NCryptDeleteKey(Key, 0));
            }
        }
        Check();
    }
}

START_TEST(KeyAlgorithms)
{
    static const struct { PCWSTR Algorithm; PCWSTR Curve; DWORD Length; } Tests[] =
    {
        { BCRYPT_ECDSA_P256_ALGORITHM }, { BCRYPT_ECDSA_P384_ALGORITHM }, { BCRYPT_ECDSA_P521_ALGORITHM },
        { BCRYPT_ECDSA_ALGORITHM, BCRYPT_ECC_CURVE_NISTP256 }, { BCRYPT_ECDSA_ALGORITHM, BCRYPT_ECC_CURVE_NISTP384 },
        { BCRYPT_ECDSA_ALGORITHM, BCRYPT_ECC_CURVE_NISTP521 }, { BCRYPT_ECDSA_ALGORITHM, BCRYPT_ECC_CURVE_SECP256R1 },
        { BCRYPT_ECDSA_ALGORITHM, BCRYPT_ECC_CURVE_BRAINPOOLP256R1 }, { BCRYPT_ECDSA_ALGORITHM, BCRYPT_ECC_CURVE_BRAINPOOLP384R1 },
        { BCRYPT_ECDH_P256_ALGORITHM }, { BCRYPT_ECDH_P384_ALGORITHM }, { BCRYPT_ECDH_P521_ALGORITHM },
        { BCRYPT_ECDH_ALGORITHM, BCRYPT_ECC_CURVE_NISTP384 }, { BCRYPT_ECDH_ALGORITHM, BCRYPT_ECC_CURVE_BRAINPOOLP256R1 },
        { BCRYPT_RSA_ALGORITHM, NULL, 0 }, { BCRYPT_RSA_ALGORITHM, NULL, 512 }, { BCRYPT_RSA_ALGORITHM, NULL, 1024 }, { BCRYPT_RSA_ALGORITHM, NULL, 1536 },
        { BCRYPT_DSA_ALGORITHM, NULL, 0 }, { BCRYPT_DSA_ALGORITHM, NULL, 1024 }, { BCRYPT_DSA_ALGORITHM, NULL, 512 },
    };
    ULONG i;

    if (NCryptOpenStorageProvider(&Provider, MS_KEY_STORAGE_PROVIDER, 0))
    {
        skip("No key storage provider\n");
        return;
    }
    for (i = 0; i < _countof(Tests); i++)
        TestAlgorithm(Tests[i].Algorithm, Tests[i].Curve, Tests[i].Length);
    TestAgreement(BCRYPT_ECDH_P256_ALGORITHM, NULL);
    TestAgreement(BCRYPT_ECDH_P521_ALGORITHM, NULL);
    TestAgreement(BCRYPT_ECDH_ALGORITHM, BCRYPT_ECC_CURVE_NISTP256);
    TestAgreement(BCRYPT_ECDH_ALGORITHM, BCRYPT_ECC_CURVE_BRAINPOOLP256R1);
    TestKnownKeys();
    TestImport();
    TestStored();
    TestStates();
    TestList();
    TestRsaPadding();
    TestLengths();
    ok(Line == _countof(Expected), "%lu lines, %u expected\n", Line, (unsigned)_countof(Expected));
    NCryptFreeObject(Provider);
}
