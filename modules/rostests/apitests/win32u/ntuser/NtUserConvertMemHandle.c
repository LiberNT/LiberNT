/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for NtUserConvertMemHandle and NtUserCreateLocalMemHandle
 * COPYRIGHT:   Copyright 2025 Max Korostil (mrmks04@yandex.ru)
 *              Copyright 2026 LiberNT
 */

#include "../win32nt.h"

START_TEST(NtUserConvertMemHandle)
{
    static CHAR Text[] = "Test string";
    CHAR Buffer[64];
    HANDLE Handle, Second;
    NTSTATUS Status;
    ULONG Needed;

    Handle = NtUserConvertMemHandle(UlongToPtr(0xDEADBEEF), 0xFFFF);
    ok_hdl(Handle, NULL);

    Handle = NtUserConvertMemHandle(Text, sizeof(Text));
    ok(Handle != NULL, "NtUserConvertMemHandle failed with %lu\n", GetLastError());
    Second = NtUserConvertMemHandle(Text, sizeof(Text));
    ok(Second != NULL && Second != Handle, "the second handle is %p, the first %p\n", Second, Handle);

    /* The handle keeps a copy of the data */
    Text[0] = 'B';
    memset(Buffer, 0x55, sizeof(Buffer));
    Needed = 0xdeadbeef;
    Status = NtUserCreateLocalMemHandle(Handle, Buffer, sizeof(Buffer), &Needed);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok_long(Needed, sizeof(Text));
    ok(!memcmp(Buffer, "Test string", sizeof(Text)), "the data is %.11s\n", Buffer);
    ok(Buffer[sizeof(Text)] == 0x55, "the bytes after the data changed\n");

    memset(Buffer, 0x55, sizeof(Buffer));
    Needed = 0xdeadbeef;
    Status = NtUserCreateLocalMemHandle(Handle, Buffer, sizeof(Text) - 1, &Needed);
    ok_ntstatus(Status, STATUS_BUFFER_TOO_SMALL);
    ok_long(Needed, sizeof(Text));
    ok(Buffer[0] == 0x55, "a short buffer was written\n");

    Needed = 0xdeadbeef;
    Status = NtUserCreateLocalMemHandle(Handle, NULL, 0, &Needed);
    ok_ntstatus(Status, STATUS_BUFFER_TOO_SMALL);
    ok_long(Needed, sizeof(Text));

    Needed = 0xdeadbeef;
    Status = NtUserCreateLocalMemHandle(UlongToHandle(0xdead), Buffer, sizeof(Buffer), &Needed);
    ok_ntstatus(Status, STATUS_INVALID_HANDLE);
    ok_long(Needed, 0xdeadbeef);
}
