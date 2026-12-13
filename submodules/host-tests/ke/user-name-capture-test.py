# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that a name at an unreadable user address fails the call and leaves nothing allocated
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path

from ke_residency_fixture import function, run


def object_by_name(read):
    return r'''
typedef struct { struct { int GenericMapping; } TypeInfo; } *POBJECT_TYPE;
typedef int ACCESS_STATE, *PACCESS_STATE, AUX_ACCESS_DATA, OBP_LOOKUP_CONTEXT;
#define MAXUSHORT 0xffff
#define RtlInitEmptyUnicodeString(s, b, n) ((s)->Length = 0, (s)->MaximumLength = (n), (s)->Buffer = (b))
#define SeDeleteAccessState(s) ((void)0)
#define ObpInitializeLookupContext(c) ((void)0)
#define ObpReleaseLookupContext(c) ((void)0)
static UNICODE_STRING ProbeForReadUnicodeString(PUNICODE_STRING String) { return *(volatile UNICODE_STRING *)String; }
static PWCHAR ObpAllocateObjectNameBuffer(ULONG Length, BOOLEAN Lookaside, PUNICODE_STRING Name)
{
    Name->Buffer = ExAllocatePoolWithTag(PagedPool, Length + sizeof(WCHAR), 1);
    Name->Length = Length;
    Name->MaximumLength = Length + sizeof(WCHAR);
    return Name->Buffer;
}
static void ObpFreeObjectNameBuffer(PUNICODE_STRING Name) { if (Name->Buffer) ExFreePoolWithTag(Name->Buffer, 1); }
static NTSTATUS SeCreateAccessState(PACCESS_STATE State, AUX_ACCESS_DATA *Aux, ACCESS_MASK Access, int *Mapping) { return STATUS_SUCCESS; }
static NTSTATUS ObpLookupObjectName(HANDLE Root, PUNICODE_STRING Name, ULONG Attributes, POBJECT_TYPE Type, KPROCESSOR_MODE Mode, PVOID Parse, PVOID Qos, PVOID Insert, PACCESS_STATE State, OBP_LOOKUP_CONTEXT *Context, PVOID *Found)
{
    assert(Name->Length == 4 && Name->Buffer[0] == '\\' && Name->Buffer[1] == 'P' && Name->Buffer[2] == 0);
    *Found = Name;
    return STATUS_SUCCESS;
}
''' + function(read('ntos/ob/oblifetime.c'), 'ObpCaptureObjectName') + \
        function(read('ntos/ob/obreference.c'), 'ObReferenceObjectByName') + r'''
static NTSTATUS Reference(PUNICODE_STRING Name)
{
    static int Type;
    PVOID Object;
    return ObReferenceObjectByName(Name, 0, NULL, 1, (POBJECT_TYPE)&Type, UserMode, NULL, &Object);
}
int main(void)
{
    UNICODE_STRING Name = {4, 6, L"\\P"}, Empty = {0}, Unreadable = {4, 6};

    Setup();
    Unreadable.Buffer = UserBase;
    assert(Reference(&Name) == STATUS_SUCCESS);
    assert(Reference(NULL) == STATUS_OBJECT_NAME_INVALID);
    assert(Reference(&Empty) == STATUS_OBJECT_NAME_INVALID);
    assert(Reference(&Unreadable) == STATUS_ACCESS_VIOLATION);
    assert(Reference(UserBase) == STATUS_ACCESS_VIOLATION);
    assert(!Outstanding);
    return 0;
}
'''


def paging_file_name(read):
    body = function(read('ntos/mm/nt/ntpagefile.c'), 'NtCreatePagingFile')
    body = body[:body.index('    if ((ULONG64)SafeMinimum.QuadPart < MI_MINIMUM_PAGEFILE_SIZE')]
    return r'''
typedef union { LONG64 QuadPart; } LARGE_INTEGER, *PLARGE_INTEGER;
typedef int MI_PAGEFILE_OPS, FILE_END_OF_FILE_INFORMATION, OBJECT_ATTRIBUTES, *PMI_NT_PAGEFILE, IO_STATUS_BLOCK;
enum { MiPageFileRead, MiPageFileWrite = 0, MiPageFileWriteFrames = 0, MiPageFileReadFrames = 0, SeCreatePagefilePrivilege = 0 };
#define MiPagingFileLockReady TRUE
#define ExGetPreviousMode() UserMode
#define SeSinglePrivilegeCheck(p, m) TRUE
''' + body.replace('MI_PAGEFILE_OPS Ops = { MiPageFileRead, MiPageFileWrite, MiPageFileWriteFrames, MiPageFileReadFrames };', '') + r'''
    assert(CapturedName.Buffer == Buffer && Buffer[CapturedName.Length / sizeof(WCHAR)] == UNICODE_NULL);
    ExFreePoolWithTag(Buffer, 'nPmM');
    return STATUS_SUCCESS;
}
int main(void)
{
    LARGE_INTEGER Size = {0x1000000};
    UNICODE_STRING Name = {4, 6, L"\\P"}, Torn = {64, 66};

    Setup();
    assert(!mprotect(UserBase, PageSize, PROT_READ | PROT_WRITE));
    Torn.Buffer = (PWSTR)((char *)UserBase + PageSize - 32);
    assert(NtCreatePagingFile(&Name, &Size, &Size, 0) == STATUS_SUCCESS && !Outstanding);
    assert(NtCreatePagingFile(&Torn, &Size, &Size, 0) == STATUS_ACCESS_VIOLATION);
    if (Outstanding)
    {
        fputs("FAIL the captured paging file name leaks when the copy faults\n", stderr);
        return 1;
    }
    return 0;
}
'''


CASES = {'object_by_name': object_by_name, 'paging_file_name': paging_file_name}

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
parser.add_argument('--case', choices=CASES, required=True)
args = parser.parse_args()
raise SystemExit(run(args.cc, CASES[args.case](lambda path: (args.root / path).read_text(encoding='utf-8', errors='replace'))))
