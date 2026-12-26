/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Windows types the Remote Desktop client protocol sources need
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stddef.h>
#include <stdint.h>
#include <time.h>

typedef int BOOL, INT;
typedef unsigned char BYTE;
typedef unsigned short WCHAR, *LPWSTR;
typedef unsigned int DWORD, UINT;
typedef void VOID;
typedef void *HWND, *HICON, *HBITMAP, *HINSTANCE;
typedef const void *PCCERT_CONTEXT;
typedef struct { int bmWidth; } BITMAP;

#define FALSE 0
#define TRUE 1
#define MAX_PATH 260
#define ARRAYSIZE(array) (sizeof(array) / sizeof((array)[0]))

DWORD GetModuleFileNameA(HINSTANCE module, char *name, DWORD size);
