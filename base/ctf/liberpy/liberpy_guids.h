/*
 * PROJECT:     LiberNT Simplified Chinese Pinyin TIP
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Fixed CLSID, profile, display attribute, and preserved key GUIDs for LiberPy TIP
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <guiddef.h>

#define LIBERPY_LANGID        0x0804

#define LIBERPY_PROD_CLSID_STR   L"{5E025536-EF92-4A42-B02E-549617CD076D}"
#define LIBERPY_PROD_PROFILE_STR L"{279D4D2C-1BE1-4FB6-98BF-5220E80767B2}"

#ifdef LIBERPY_TEST_BUILD

#define LIBERPY_PROFILE_DESC  L"LiberNT Pinyin Test TIP"
#define LIBERPY_CLSID_DESC    L"LiberNT Simplified Chinese Pinyin TIP (Test)"

#define LIBERPY_CLSID_STR     L"{9B41E8A2-7D35-4C19-8F64-2A10E5D7C391}"
#define LIBERPY_PROFILE_STR   L"{4C82F3B1-6E90-4A57-B123-8D6E4F90A218}"

#define LIBERPY_CLSID_INIT \
    { 0x9b41e8a2, 0x7d35, 0x4c19, { 0x8f, 0x64, 0x2a, 0x10, 0xe5, 0xd7, 0xc3, 0x91 } }

#define LIBERPY_PROFILE_INIT \
    { 0x4c82f3b1, 0x6e90, 0x4a57, { 0xb1, 0x23, 0x8d, 0x6e, 0x4f, 0x90, 0xa2, 0x18 } }

#define LIBERPY_DISPLAYATTR_INPUT_INIT \
    { 0x3a71c5d8, 0x2b4e, 0x4906, { 0x9c, 0x18, 0x7e, 0x52, 0xa4, 0xb6, 0xd0, 0x39 } }

#define LIBERPY_TOGGLEMODE_KEY_INIT \
    { 0x8d29b6f4, 0x1c73, 0x4e85, { 0xa5, 0x40, 0x6f, 0x31, 0xc8, 0xd2, 0xe7, 0x14 } }

#else

#define LIBERPY_PROFILE_DESC  L"LiberNT 拼音输入法"
#define LIBERPY_CLSID_DESC    L"LiberNT Simplified Chinese Pinyin TIP"

#define LIBERPY_CLSID_STR     LIBERPY_PROD_CLSID_STR
#define LIBERPY_PROFILE_STR   LIBERPY_PROD_PROFILE_STR

#define LIBERPY_CLSID_INIT \
    { 0x5e025536, 0xef92, 0x4a42, { 0xb0, 0x2e, 0x54, 0x96, 0x17, 0xcd, 0x07, 0x6d } }

#define LIBERPY_PROFILE_INIT \
    { 0x279d4d2c, 0x1be1, 0x4fb6, { 0x98, 0xbf, 0x52, 0x20, 0xe8, 0x07, 0x67, 0xb2 } }

#define LIBERPY_DISPLAYATTR_INPUT_INIT \
    { 0x67aed2e5, 0x0624, 0x427f, { 0xa3, 0xea, 0x82, 0x82, 0xa8, 0x1d, 0x3e, 0x84 } }

#define LIBERPY_TOGGLEMODE_KEY_INIT \
    { 0xfdb0c87e, 0x404b, 0x46eb, { 0xa0, 0xb3, 0xba, 0xba, 0x96, 0x25, 0x13, 0xd7 } }

#endif

EXTERN_C const CLSID CLSID_LiberPyTextService;
EXTERN_C const GUID GUID_LiberPyProfile;
EXTERN_C const GUID GUID_LiberPyDisplayAttrInput;
EXTERN_C const GUID GUID_LiberPyToggleModeKey;
