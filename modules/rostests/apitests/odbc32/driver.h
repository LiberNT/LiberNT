/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the ODBC test driver was last called with
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define DRIVER_TEXT L"Some wide text"
#define ANSI_DRIVER_TEXT "Some ansi text"
#define DRIVER_NUMBER 0x12345678
#define DRIVER_TEXT_ATTRIBUTE 0x4001

typedef struct _DRIVER_CALL
{
    char Function[32];
    void *Buffer;
    SQLINTEGER BufferLength;
    SQLUSMALLINT Field;
    SQLINTEGER TextLength[4];
    BOOL HasText[4];
    SQLWCHAR Text[4][64];
} DRIVER_CALL;

typedef DRIVER_CALL *(WINAPI *GET_DRIVER_CALL)(void);

DRIVER_CALL *RegisterDriver(void);
DRIVER_CALL *RegisterAnsiDriver(void);
void UnregisterDriver(void);
