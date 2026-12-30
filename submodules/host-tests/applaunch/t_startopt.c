/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Boot option and drive type checks of the application disk launcher
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stdio.h>

typedef unsigned short WCHAR;
typedef const WCHAR *PCWSTR;
typedef int BOOL;
typedef unsigned int UINT;
#define FALSE 0
#define TRUE 1
#define UNICODE_NULL ((WCHAR)0)
#define DRIVE_UNKNOWN 0
#define DRIVE_NO_ROOT_DIR 1
#define DRIVE_REMOVABLE 2
#define DRIVE_FIXED 3
#define DRIVE_REMOTE 4
#define DRIVE_CDROM 5
#define DRIVE_RAMDISK 6

static int Failures;
static int Checks;
#define CHECK(c) do { Checks++; if (!(c)) { Failures++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

#include "applaunch_startopt_code.h"

static PCWSTR W(const char *S)
{
    static WCHAR Buf[4][64];
    static int Next;
    WCHAR *B = Buf[Next++ & 3];
    int i;

    if (S == NULL)
        return NULL;
    for (i = 0; S[i] != 0; i++)
        B[i] = (WCHAR)(unsigned char)S[i];
    B[i] = 0;
    return B;
}

#define HAS(Options, Name) HasStartOption(W(Options), W(Name))

int main(void)
{
    CHECK(HAS(NULL, "APPLAUNCH") == FALSE);
    CHECK(HAS("", "APPLAUNCH") == FALSE);
    CHECK(HAS("   ", "APPLAUNCH") == FALSE);
    CHECK(HAS("APPLAUNCH", "APPLAUNCH") == TRUE);
    CHECK(HAS("applaunch", "APPLAUNCH") == TRUE);
    CHECK(HAS("DEBUG APPLAUNCH NOGUIBOOT", "APPLAUNCH") == TRUE);
    CHECK(HAS("DEBUG  APPLAUNCH", "APPLAUNCH") == TRUE);
    CHECK(HAS(" APPLAUNCH ", "APPLAUNCH") == TRUE);
    CHECK(HAS("DEBUG NOGUIBOOT APPLAUNCH", "APPLAUNCH") == TRUE);
    CHECK(HAS("APPLAUNCHX", "APPLAUNCH") == FALSE);
    CHECK(HAS("XAPPLAUNCH", "APPLAUNCH") == FALSE);
    CHECK(HAS("APPLAUNCH=1", "APPLAUNCH") == FALSE);
    CHECK(HAS("APPLAUN", "APPLAUNCH") == FALSE);
    CHECK(HAS("DEBUG NOGUIBOOT", "APPLAUNCH") == FALSE);
    CHECK(HAS("DEBUG", "") == FALSE);

    CHECK(IsAppDriveType(DRIVE_REMOVABLE, TRUE) == TRUE);
    CHECK(IsAppDriveType(DRIVE_FIXED, TRUE) == FALSE);
    CHECK(IsAppDriveType(DRIVE_REMOTE, TRUE) == FALSE);
    CHECK(IsAppDriveType(DRIVE_CDROM, TRUE) == FALSE);
    CHECK(IsAppDriveType(DRIVE_RAMDISK, TRUE) == FALSE);
    CHECK(IsAppDriveType(DRIVE_UNKNOWN, TRUE) == FALSE);
    CHECK(IsAppDriveType(DRIVE_NO_ROOT_DIR, TRUE) == FALSE);
    CHECK(IsAppDriveType(DRIVE_REMOVABLE, FALSE) == TRUE);
    CHECK(IsAppDriveType(DRIVE_FIXED, FALSE) == TRUE);
    CHECK(IsAppDriveType(DRIVE_CDROM, FALSE) == TRUE);

    printf("applaunch startopt: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
