/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The 32-bit system DLLs export Wow64Transition, which the WoW64 layer points at its transition code
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static
VOID
CheckMappedFile(
    _In_ PVOID Address,
    _In_opt_ PCWSTR Expected)
{
    UCHAR Buffer[512];
    PMEMORY_SECTION_NAME Name = (PMEMORY_SECTION_NAME)Buffer;
    MEMORY_BASIC_INFORMATION Basic;
    PCWSTR FilePart;
    SIZE_T Length;
    NTSTATUS Status;

    Status = NtQueryVirtualMemory(NtCurrentProcess(), Address, MemoryBasicInformation, &Basic, sizeof(Basic), NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        ok(Basic.State == MEM_COMMIT, "the transition at %p is in memory of state %lx\n", Address, Basic.State);

    /* Outside of AMD64 the processor emulator may keep the transition in memory of its own */
    if (Expected == NULL)
        return;

    ok(Basic.Type == MEM_IMAGE, "the transition at %p is in memory of type %lx\n", Address, Basic.Type);

    Status = NtQueryVirtualMemory(NtCurrentProcess(), Address, MemorySectionName, Name, sizeof(Buffer), NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Length = Name->SectionFileName.Length / sizeof(WCHAR);
    FilePart = Name->SectionFileName.Buffer + Length;
    while (FilePart > Name->SectionFileName.Buffer && FilePart[-1] != L'\\')
        FilePart--;
    ok(_wcsnicmp(FilePart, Expected, wcslen(Expected)) == 0 &&
       (SIZE_T)(Name->SectionFileName.Buffer + Length - FilePart) == wcslen(Expected),
       "the transition is in %.*ls\n", (int)Length, Name->SectionFileName.Buffer);
}

START_TEST(Wow64Transition)
{
    static const PCWSTR Modules[] = { L"ntdll.dll", L"kernel32.dll", L"kernelbase.dll", L"user32.dll", L"win32u.dll" };
    USHORT ProcessMachine;
    USHORT NativeMachine;
    PVOID *Transition;
    HMODULE Module;
    ULONG Index;

    if (!IsWow64Process2(GetCurrentProcess(), &ProcessMachine, &NativeMachine) ||
        ProcessMachine != IMAGE_FILE_MACHINE_I386)
    {
        skip("Not a 32-bit x86 process under WoW64\n");
        return;
    }

    for (Index = 0; Index < _countof(Modules); Index++)
    {
        Module = LoadLibraryW(Modules[Index]);
        ok(Module != NULL, "%ls did not load: %lu\n", Modules[Index], GetLastError());
        if (Module == NULL)
            continue;
        Transition = (PVOID *)GetProcAddress(Module, "Wow64Transition");
        ok(Transition != NULL, "%ls does not export Wow64Transition\n", Modules[Index]);
    }

    Transition = (PVOID *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "Wow64Transition");
    if (Transition == NULL)
        return;
    ok(*Transition != NULL, "ntdll's Wow64Transition was not set\n");
    if (*Transition == NULL)
        return;
    CheckMappedFile(*Transition, NativeMachine == IMAGE_FILE_MACHINE_AMD64 ? L"wow64cpu.dll" : NULL);
}
