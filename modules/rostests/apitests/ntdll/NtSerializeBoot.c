/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NtSerializeBoot waits for the devices of the boot, for a caller that acts as part of the system
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

START_TEST(NtSerializeBoot)
{
    NTSTATUS (NTAPI *SerializeBoot)(VOID);
    BOOLEAN Previous, Unused;
    NTSTATUS Status, Privilege;

    SerializeBoot = (PVOID)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtSerializeBoot");
    ok(SerializeBoot != NULL, "NtSerializeBoot is not exported\n");
    if (!SerializeBoot)
        return;

    Privilege = RtlAdjustPrivilege(SE_TCB_PRIVILEGE, FALSE, FALSE, &Previous);
    Status = SerializeBoot();
    ok(Status == STATUS_PRIVILEGE_NOT_HELD, "without the privilege: 0x%08lx\n", Status);

    if (!NT_SUCCESS(Privilege) || Privilege == STATUS_NOT_ALL_ASSIGNED ||
        !NT_SUCCESS(RtlAdjustPrivilege(SE_TCB_PRIVILEGE, TRUE, FALSE, &Unused)))
    {
        skip("the caller cannot act as part of the operating system\n");
        return;
    }
    Status = SerializeBoot();
    ok(Status == STATUS_SUCCESS, "with the privilege: 0x%08lx\n", Status);
    RtlAdjustPrivilege(SE_TCB_PRIVILEGE, Previous, FALSE, &Unused);
}
