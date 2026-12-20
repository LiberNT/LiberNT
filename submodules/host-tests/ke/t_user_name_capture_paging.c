/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A paging file name whose copy faults fails NtCreatePagingFile and leaves nothing allocated
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ntos/mm/nt/ntpagefile.c"
#include <hostrt.h>
#include <sys/mman.h>
#include <unistd.h>

const LUID SeCreatePagefilePrivilege = { SE_CREATE_PAGEFILE_PRIVILEGE, 0 };
static ULONG Creates;

KPROCESSOR_MODE NTAPI ExGetPreviousMode(VOID) { return UserMode; }

BOOLEAN NTAPI SeSinglePrivilegeCheck(LUID PrivilegeValue, KPROCESSOR_MODE PreviousMode)
{
    HOST_CHECK(PrivilegeValue.LowPart == SE_CREATE_PAGEFILE_PRIVILEGE && PrivilegeValue.HighPart == 0);
    HOST_CHECK(PreviousMode == UserMode);
    return TRUE;
}

/* The file system is where the captured copy goes: it must be whole and terminated */
NTSTATUS NTAPI IoCreateFile(PHANDLE FileHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                            PIO_STATUS_BLOCK IoStatusBlock, PLARGE_INTEGER AllocationSize, ULONG FileAttributes,
                            ULONG ShareAccess, ULONG Disposition, ULONG CreateOptions, PVOID EaBuffer, ULONG EaLength,
                            CREATE_FILE_TYPE CreateFileType, PVOID InternalParameters, ULONG Options)
{
    PUNICODE_STRING Name = ObjectAttributes->ObjectName;

    (void)FileHandle; (void)DesiredAccess; (void)IoStatusBlock; (void)AllocationSize; (void)FileAttributes;
    (void)ShareAccess; (void)Disposition; (void)CreateOptions; (void)EaBuffer; (void)EaLength; (void)CreateFileType;
    (void)InternalParameters; (void)Options;
    Creates++;
    HOST_CHECK(Name->Length == 4 && Name->MaximumLength == 6);
    HOST_CHECK(Name->Buffer[0] == L'\\' && Name->Buffer[1] == L'P' && Name->Buffer[2] == UNICODE_NULL);
    return STATUS_ACCESS_DENIED;
}

static LONG Outstanding(VOID)
{
    return (LONG)(HostPoolAllocations - HostPoolFrees);
}

int main(void)
{
    LARGE_INTEGER Size;
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\P"), Torn = { 64, 66, NULL };
    SIZE_T PageSize = (SIZE_T)sysconf(_SC_PAGESIZE);
    PUCHAR UserBase;
    NTSTATUS Status;

    MiPageFileCreationInitialize();
    Size.QuadPart = 0x1000000;
    UserBase = mmap(NULL, 2 * PageSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    HOST_CHECK(UserBase != MAP_FAILED);
    HOST_CHECK(mprotect(UserBase + PageSize, PageSize, PROT_NONE) == 0);
    Torn.Buffer = (PWSTR)(UserBase + PageSize - 32);

    Status = NtCreatePagingFile(&Name, &Size, &Size, 0);
    HOST_CHECK_MSG(Status == STATUS_ACCESS_DENIED && Creates == 1, "status %#x, %u creates", (ULONG)Status, Creates);
    HOST_CHECK_MSG(Outstanding() == 0, "%d allocations left after a failed create", (int)Outstanding());

    Status = NtCreatePagingFile(&Torn, &Size, &Size, 0);
    HOST_CHECK_MSG(Status == STATUS_ACCESS_VIOLATION, "a torn name returned %#x", (ULONG)Status);
    HOST_CHECK(Creates == 1);
    HOST_CHECK_MSG(Outstanding() == 0, "the captured paging file name leaks when the copy faults");
    return HOST_CHECK_DONE();
}
