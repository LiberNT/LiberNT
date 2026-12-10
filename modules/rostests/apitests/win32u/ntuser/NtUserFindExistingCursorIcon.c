/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPL - See COPYING in the top level directory
 * PURPOSE:         Test for NtUserFindExistingCursorIcon
 * PROGRAMMERS:
 */

#include "../win32nt.h"

START_TEST(NtUserFindExistingCursorIcon)
{
    WCHAR szPath[MAX_PATH];
    UNICODE_STRING ustrModule, ustrRsrc;
    FINDEXISTINGCURICONPARAM param;
    HICON hIcon;

    ok(GetModuleFileNameW(NULL, szPath, RTL_NUMBER_OF(szPath)) != 0, "GetModuleFileNameW failed\n");
    RtlInitUnicodeString(&ustrModule, szPath);
    ustrRsrc.Buffer = (PWSTR)MAKEINTRESOURCEW(4242);
    ustrRsrc.Length = 0;
    ustrRsrc.MaximumLength = 0;
    ZeroMemory(&param, sizeof(param));
    param.bIcon = TRUE;
    param.cx = GetSystemMetrics(SM_CXICON);
    param.cy = GetSystemMetrics(SM_CYICON);

    SetLastError(0xdeadbeef);
    hIcon = NtUserFindExistingCursorIcon(&ustrModule, &ustrRsrc, &param);
    ok(hIcon == NULL, "got %p for a resource never loaded\n", hIcon);
    ok_err(ERROR_INVALID_CURSOR_HANDLE);

    RtlInitUnicodeString(&ustrModule, L"C:\\nonexistent\\module.dll");
    SetLastError(0xdeadbeef);
    hIcon = NtUserFindExistingCursorIcon(&ustrModule, &ustrRsrc, &param);
    ok(hIcon == NULL, "got %p for an unknown module\n", hIcon);
    ok_err(ERROR_INVALID_CURSOR_HANDLE);
}
