/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Keyboard layouts: layout files, and the character, scan code and key name translations of their tables
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "w32kbasep.h"
#include <ndk/kbd.h>
#include <ntddkbd.h>

#define W32K_TAG_KBD_FILE 'fK3W'
#define W32K_TAG_KBD_LAYOUT 'lK3W'

#define W32K_KBD_FILE_MAX (4 * 1024 * 1024)
#define W32K_KBD_WALK_MAX 4096
#define W32K_KBD_KEY_UP 0x8000
#define W32K_KBD_NO_STATE_CHANGE 0x0004
#define W32K_KBD_DONT_CARE 0x02000000
#define W32K_KBD_EXTENDED 0x01000000
#define W32K_KBD_NONE 0xff

typedef struct _W32K_KBD_LAYOUT
{
    LIST_ENTRY Link;
    LONG References;
    BOOLEAN Loaded;
    HKL Handle;
    WCHAR Name[KL_NAMELENGTH];
    PUCHAR Image;
    SIZE_T ImageSize;
    PKBDTABLES Tables;
    PKBDNLSTABLES NlsTables;
    ULONG NlsAlternate[256 / 32];
} W32K_KBD_LAYOUT;

typedef struct _W32K_LAYOUT_SESSION
{
    LIST_ENTRY W32kLayouts;
    PW32K_KBD_LAYOUT W32kDefaultLayout;
    HKL W32kForegroundLayout;
    HKL W32kNewThreadLayout;
    PW32K_THREAD W32kLayoutSyncThread;
} W32K_LAYOUT_SESSION;

static
VOID
NTAPI
W32kInitializeLayoutSession(
    _Inout_ PVOID Part)
{
    W32K_LAYOUT_SESSION *Session = Part;

    InitializeListHead(&Session->W32kLayouts);
}

W32K_DEFINE_SESSION_PART(W32kLayoutSession, W32K_LAYOUT_SESSION, W32kInitializeLayoutSession);

#define W32kLayoutSessionOf() W32K_BASE_SESSION(W32kLayoutSession, W32K_LAYOUT_SESSION)
#define W32kLayouts (W32kLayoutSessionOf()->W32kLayouts)
#define W32kDefaultLayout (W32kLayoutSessionOf()->W32kDefaultLayout)
#define W32kForegroundLayout (W32kLayoutSessionOf()->W32kForegroundLayout)
#define W32kNewThreadLayout (W32kLayoutSessionOf()->W32kNewThreadLayout)
#define W32kLayoutSyncThread (W32kLayoutSessionOf()->W32kLayoutSyncThread)

static
BOOLEAN
W32kKbdRange(
    _In_ PW32K_KBD_LAYOUT Layout,
    _In_opt_ const VOID *Pointer,
    _In_ SIZE_T Size)
{
    ULONG_PTR Offset;

    if (Pointer == NULL || (const UCHAR *)Pointer < Layout->Image)
        return FALSE;
    Offset = (ULONG_PTR)((const UCHAR *)Pointer - Layout->Image);
    return Size <= Layout->ImageSize && Offset <= Layout->ImageSize - Size;
}

static
BOOLEAN
W32kKbdString(
    _In_ PW32K_KBD_LAYOUT Layout,
    _In_opt_ const WCHAR *String)
{
    ULONG Index;

    for (Index = 0; Index < W32K_KBD_WALK_MAX; Index++)
    {
        if (!W32kKbdRange(Layout, &String[Index], sizeof(WCHAR)))
            return FALSE;
        if (String[Index] == UNICODE_NULL)
            return TRUE;
    }
    return FALSE;
}

static
BOOLEAN
W32kKbdNameTable(
    _In_ PW32K_KBD_LAYOUT Layout,
    _In_opt_ const VSC_LPWSTR *Names)
{
    ULONG Index;

    if (Names == NULL)
        return TRUE;
    for (Index = 0; Index < W32K_KBD_WALK_MAX; Index++)
    {
        if (!W32kKbdRange(Layout, &Names[Index], sizeof(Names[Index])))
            return FALSE;
        if (Names[Index].vsc == 0)
            return TRUE;
        if (Names[Index].pwsz != NULL && !W32kKbdString(Layout, Names[Index].pwsz))
            return FALSE;
    }
    return FALSE;
}

static
BOOLEAN
W32kKbdScanTable(
    _In_ PW32K_KBD_LAYOUT Layout,
    _In_opt_ const VSC_VK *Table)
{
    ULONG Index;

    if (Table == NULL)
        return TRUE;
    for (Index = 0; Index < W32K_KBD_WALK_MAX; Index++)
    {
        if (!W32kKbdRange(Layout, &Table[Index], sizeof(Table[Index])))
            return FALSE;
        if (Table[Index].Vsc == 0)
            return TRUE;
    }
    return FALSE;
}

static
BOOLEAN
W32kKbdValidateNls(
    _In_ PW32K_KBD_LAYOUT Layout)
{
    PKBDNLSTABLES Tables = Layout->NlsTables;

    if (!W32kKbdRange(Layout, Tables, sizeof(*Tables)))
        return FALSE;
    if (Tables->NumOfVkToF == 0)
        return TRUE;
    return Tables->NumOfVkToF <= 256 &&
           ((ULONG_PTR)Tables->pVkToF & (TYPE_ALIGNMENT(VK_F) - 1)) == 0 &&
           W32kKbdRange(Layout, Tables->pVkToF, Tables->NumOfVkToF * sizeof(VK_F));
}

static
BOOLEAN
W32kKbdValidate(
    _In_ PW32K_KBD_LAYOUT Layout)
{
    PKBDTABLES Tables = Layout->Tables;
    const VK_TO_WCHAR_TABLE *Table;
    const UCHAR *Row;
    ULONG Index;
    ULONG Rows;

    if (!W32kKbdRange(Layout, Tables, sizeof(*Tables)))
        return FALSE;

    if (!W32kKbdRange(Layout, Tables->pCharModifiers, FIELD_OFFSET(MODIFIERS, ModNumber)))
        return FALSE;
    if (!W32kKbdRange(Layout, Tables->pCharModifiers,
                      FIELD_OFFSET(MODIFIERS, ModNumber) + Tables->pCharModifiers->wMaxModBits + 1))
        return FALSE;
    for (Index = 0; ; Index++)
    {
        if (Index >= W32K_KBD_WALK_MAX ||
            !W32kKbdRange(Layout, &Tables->pCharModifiers->pVkToBit[Index], sizeof(VK_TO_BIT)))
            return FALSE;
        if (Tables->pCharModifiers->pVkToBit[Index].Vk == 0)
            break;
    }

    for (Table = Tables->pVkToWcharTable; ; Table++)
    {
        if (!W32kKbdRange(Layout, Table, sizeof(*Table)))
            return FALSE;
        if (Table->pVkToWchars == NULL)
            break;
        if (Table->nModifications == 0 ||
            Table->cbSize < FIELD_OFFSET(VK_TO_WCHARS1, wch) + Table->nModifications * sizeof(WCHAR))
            return FALSE;
        Row = (const UCHAR *)Table->pVkToWchars;
        for (Rows = 0; ; Rows++, Row += Table->cbSize)
        {
            if (Rows >= W32K_KBD_WALK_MAX || !W32kKbdRange(Layout, Row, Table->cbSize))
                return FALSE;
            if (((const VK_TO_WCHARS1 *)Row)->VirtualKey == 0)
                break;
        }
    }

    if (Tables->pDeadKey != NULL)
    {
        for (Index = 0; ; Index++)
        {
            if (Index >= W32K_KBD_WALK_MAX || !W32kKbdRange(Layout, &Tables->pDeadKey[Index], sizeof(DEADKEY)))
                return FALSE;
            if (Tables->pDeadKey[Index].dwBoth == 0)
                break;
        }
    }

    if (!W32kKbdNameTable(Layout, Tables->pKeyNames) || !W32kKbdNameTable(Layout, Tables->pKeyNamesExt))
        return FALSE;
    if (Tables->pKeyNamesDead != NULL)
    {
        for (Index = 0; ; Index++)
        {
            if (Index >= W32K_KBD_WALK_MAX || !W32kKbdRange(Layout, &Tables->pKeyNamesDead[Index], sizeof(PVOID)))
                return FALSE;
            if (Tables->pKeyNamesDead[Index] == NULL)
                break;
            if (!W32kKbdString(Layout, Tables->pKeyNamesDead[Index]))
                return FALSE;
        }
    }

    if (Tables->bMaxVSCtoVK != 0 &&
        !W32kKbdRange(Layout, Tables->pusVSCtoVK, Tables->bMaxVSCtoVK * sizeof(USHORT)))
        return FALSE;
    if (!W32kKbdScanTable(Layout, Tables->pVSCtoVK_E0) || !W32kKbdScanTable(Layout, Tables->pVSCtoVK_E1))
        return FALSE;

    if (Tables->pLigature != NULL)
    {
        if (Tables->nLgMax == 0 || Tables->cbLgEntry < FIELD_OFFSET(LIGATURE1, wch) + Tables->nLgMax * sizeof(WCHAR))
            return FALSE;
        Row = (const UCHAR *)Tables->pLigature;
        for (Rows = 0; ; Rows++, Row += Tables->cbLgEntry)
        {
            if (Rows >= W32K_KBD_WALK_MAX || !W32kKbdRange(Layout, Row, Tables->cbLgEntry))
                return FALSE;
            if (((const LIGATURE1 *)Row)->VirtualKey == 0)
                break;
        }
    }
    return TRUE;
}

static
NTSTATUS
W32kReadLayoutFile(
    _In_ HANDLE UserHandle,
    _Outptr_result_bytebuffer_(*Size) PUCHAR *Buffer,
    _Out_ PULONG Size)
{
    FILE_STANDARD_INFORMATION Standard;
    IO_STATUS_BLOCK Iosb;
    LARGE_INTEGER Offset;
    PFILE_OBJECT FileObject;
    HANDLE Handle;
    PUCHAR Data;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(!W32kIsUserLocked());

    *Buffer = NULL;
    *Size = 0;
    Status = ObReferenceObjectByHandle(UserHandle, FILE_READ_DATA, *IoFileObjectType, UserMode,
                                       (PVOID *)&FileObject, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = ObOpenObjectByPointer(FileObject, OBJ_KERNEL_HANDLE, NULL, FILE_READ_DATA | SYNCHRONIZE,
                                   *IoFileObjectType, KernelMode, &Handle);
    ObDereferenceObject(FileObject);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ZwQueryInformationFile(Handle, &Iosb, &Standard, sizeof(Standard), FileStandardInformation);
    if (NT_SUCCESS(Status) &&
        (Standard.EndOfFile.QuadPart <= 0 || Standard.EndOfFile.QuadPart > W32K_KBD_FILE_MAX))
        Status = STATUS_INVALID_IMAGE_FORMAT;
    if (!NT_SUCCESS(Status))
    {
        ZwClose(Handle);
        return Status;
    }

    Data = ExAllocatePoolZero(PagedPool, (SIZE_T)Standard.EndOfFile.QuadPart, W32K_TAG_KBD_FILE);
    if (Data == NULL)
    {
        ZwClose(Handle);
        return STATUS_NO_MEMORY;
    }
    Offset.QuadPart = 0;
    Status = ZwReadFile(Handle, NULL, NULL, NULL, &Iosb, Data, (ULONG)Standard.EndOfFile.QuadPart, &Offset, NULL);
    if (Status == STATUS_PENDING)
    {
        Status = ZwWaitForSingleObject(Handle, FALSE, NULL);
        if (NT_SUCCESS(Status))
            Status = Iosb.Status;
    }
    ZwClose(Handle);
    if (NT_SUCCESS(Status) && Iosb.Information != (ULONG_PTR)Standard.EndOfFile.QuadPart)
        Status = STATUS_INVALID_IMAGE_FORMAT;
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Data, W32K_TAG_KBD_FILE);
        return Status;
    }
    *Buffer = Data;
    *Size = (ULONG)Standard.EndOfFile.QuadPart;
    return STATUS_SUCCESS;
}

/* The 32-bit file of a layout, which a WoW64 process opens */
static
BOOLEAN
W32kIsCompatLayout(
    _In_ PIMAGE_NT_HEADERS Nt)
{
    return sizeof(PVOID) == 8 && Nt->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR32_MAGIC;
}

static
BOOLEAN
W32kRelocateLayout(
    _Inout_ PW32K_KBD_LAYOUT Layout,
    _In_ PIMAGE_NT_HEADERS Nt)
{
    const IMAGE_DATA_DIRECTORY *Directory;
    const IMAGE_BASE_RELOCATION *Block;
    ULONG_PTR Delta = (ULONG_PTR)Layout->Image - (ULONG_PTR)Nt->OptionalHeader.ImageBase;
    ULONG_PTR Value;
    ULONG Offset;
    ULONG Count;
    ULONG Index;
    ULONG Pair[2];
    USHORT Type = sizeof(PVOID) == 8 ? IMAGE_REL_BASED_DIR64 : IMAGE_REL_BASED_HIGHLOW;
    USHORT Entry;
    ULONG Rva;

    if (W32kIsCompatLayout(Nt))
    {
        Type = IMAGE_REL_BASED_HIGHLOW;
        if (((PIMAGE_NT_HEADERS32)Nt)->OptionalHeader.NumberOfRvaAndSizes <= IMAGE_DIRECTORY_ENTRY_BASERELOC)
            return TRUE;
        Directory = &((PIMAGE_NT_HEADERS32)Nt)->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC];
        Delta = (ULONG_PTR)Layout->Image - ((PIMAGE_NT_HEADERS32)Nt)->OptionalHeader.ImageBase;
    }
    else if (Nt->OptionalHeader.NumberOfRvaAndSizes <= IMAGE_DIRECTORY_ENTRY_BASERELOC)
        return TRUE;
    else
        Directory = &Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC];
    if (Directory->Size == 0)
        return TRUE;
    if (Directory->VirtualAddress > Layout->ImageSize ||
        !W32kKbdRange(Layout, Layout->Image + Directory->VirtualAddress, Directory->Size))
        return FALSE;

    for (Offset = 0; Offset + sizeof(IMAGE_BASE_RELOCATION) <= Directory->Size; Offset += Block->SizeOfBlock)
    {
        Block = (const IMAGE_BASE_RELOCATION *)(Layout->Image + Directory->VirtualAddress + Offset);
        if (Block->SizeOfBlock < sizeof(IMAGE_BASE_RELOCATION) || Block->SizeOfBlock > Directory->Size - Offset)
            return FALSE;
        Count = (Block->SizeOfBlock - sizeof(IMAGE_BASE_RELOCATION)) / sizeof(USHORT);
        for (Index = 0; Index < Count; Index++)
        {
            Entry = ((const USHORT *)(Block + 1))[Index];
            if ((Entry >> 12) == IMAGE_REL_BASED_ABSOLUTE)
                continue;
            if ((Entry >> 12) != Type)
                return FALSE;
            Rva = Block->VirtualAddress + (Entry & 0xfff);
            if (Rva < Block->VirtualAddress || Rva > Layout->ImageSize ||
                !W32kKbdRange(Layout, Layout->Image + Rva, sizeof(ULONG_PTR)))
                return FALSE;
            if (W32kIsCompatLayout(Nt))
            {
                /* The pointers of the tables have 64 bits; the other references are in code that never runs here */
                RtlCopyMemory(Pair, Layout->Image + Rva, sizeof(Pair));
                if ((Rva & (sizeof(Pair) - 1)) != 0 || Pair[1] != 0)
                    continue;
            }
            RtlCopyMemory(&Value, Layout->Image + Rva, sizeof(Value));
            Value += Delta;
            RtlCopyMemory(Layout->Image + Rva, &Value, sizeof(Value));
        }
    }
    return TRUE;
}

static
NTSTATUS
W32kMapLayoutImage(
    _Inout_ PW32K_KBD_LAYOUT Layout,
    _In_reads_bytes_(FileSize) PUCHAR File,
    _In_ ULONG FileSize,
    _In_ ULONG TableOffset,
    _In_ ULONG NlsTableOffset)
{
    PIMAGE_SECTION_HEADER Section;
    PIMAGE_NT_HEADERS Nt;
    ULONG HeaderSize;
    ULONG Length;
    ULONG Index;
    NTSTATUS Status;

    Status = RtlImageNtHeaderEx(0, File, FileSize, &Nt);
    if (!NT_SUCCESS(Status))
        return Status;
    if ((ULONG_PTR)((PUCHAR)Nt - File) > FileSize - sizeof(IMAGE_NT_HEADERS))
        return STATUS_INVALID_IMAGE_FORMAT;
    if ((Nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR_MAGIC && !W32kIsCompatLayout(Nt)) ||
        Nt->OptionalHeader.SizeOfImage == 0 || Nt->OptionalHeader.SizeOfImage > W32K_KBD_FILE_MAX ||
        Nt->OptionalHeader.SizeOfHeaders > FileSize || Nt->OptionalHeader.SizeOfHeaders > Nt->OptionalHeader.SizeOfImage)
        return STATUS_INVALID_IMAGE_FORMAT;
    HeaderSize = (ULONG)((PUCHAR)(IMAGE_FIRST_SECTION(Nt) + Nt->FileHeader.NumberOfSections) - File);
    if (HeaderSize > Nt->OptionalHeader.SizeOfHeaders)
        return STATUS_INVALID_IMAGE_FORMAT;

    Layout->ImageSize = Nt->OptionalHeader.SizeOfImage;
    Layout->Image = ExAllocatePoolZero(PagedPool, Layout->ImageSize, W32K_TAG_KBD_FILE);
    if (Layout->Image == NULL)
        return STATUS_NO_MEMORY;
    RtlCopyMemory(Layout->Image, File, Nt->OptionalHeader.SizeOfHeaders);

    Section = IMAGE_FIRST_SECTION(Nt);
    for (Index = 0; Index < Nt->FileHeader.NumberOfSections; Index++, Section++)
    {
        Length = Section->SizeOfRawData;
        if (Section->Misc.VirtualSize != 0 && Section->Misc.VirtualSize < Length)
            Length = Section->Misc.VirtualSize;
        if (Length == 0)
            continue;
        if (Section->PointerToRawData > FileSize || Length > FileSize - Section->PointerToRawData ||
            Section->VirtualAddress > Layout->ImageSize || Length > Layout->ImageSize - Section->VirtualAddress)
            return STATUS_INVALID_IMAGE_FORMAT;
        RtlCopyMemory(Layout->Image + Section->VirtualAddress, File + Section->PointerToRawData, Length);
    }

    if (!W32kRelocateLayout(Layout, Nt))
        return STATUS_INVALID_IMAGE_FORMAT;
    if ((TableOffset & (sizeof(PVOID) - 1)) != 0 || TableOffset > Layout->ImageSize ||
        sizeof(KBDTABLES) > Layout->ImageSize - TableOffset)
        return STATUS_INVALID_IMAGE_FORMAT;
    Layout->Tables = (PKBDTABLES)(Layout->Image + TableOffset);
    if (!W32kKbdValidate(Layout))
        return STATUS_INVALID_IMAGE_FORMAT;
    if (NlsTableOffset != 0)
    {
        if ((NlsTableOffset & (sizeof(PVOID) - 1)) != 0 || NlsTableOffset > Layout->ImageSize ||
            sizeof(KBDNLSTABLES) > Layout->ImageSize - NlsTableOffset)
            return STATUS_INVALID_IMAGE_FORMAT;
        Layout->NlsTables = (PKBDNLSTABLES)(Layout->Image + NlsTableOffset);
        if (!W32kKbdValidateNls(Layout))
            return STATUS_INVALID_IMAGE_FORMAT;
    }
    return STATUS_SUCCESS;
}

static
VOID
W32kReferenceLayout(
    _Inout_ PW32K_KBD_LAYOUT Layout)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Layout->References > 0);

    Layout->References++;
}

static
VOID
W32kDereferenceLayout(
    _Inout_ PW32K_KBD_LAYOUT Layout)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Layout->References > 0);

    Layout->References--;
    if (Layout->References != 0)
        return;
    ASSERT(!Layout->Loaded);
    ASSERT(W32kDefaultLayout != Layout);
    if (Layout->Image != NULL)
        ExFreePoolWithTag(Layout->Image, W32K_TAG_KBD_FILE);
    ExFreePoolWithTag(Layout, W32K_TAG_KBD_LAYOUT);
}

static
PW32K_KBD_LAYOUT
W32kFindLayout(
    _In_opt_ HKL Handle)
{
    PW32K_KBD_LAYOUT Layout;
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLocked());

    for (Entry = W32kLayouts.Flink; Entry != &W32kLayouts; Entry = Entry->Flink)
    {
        Layout = CONTAINING_RECORD(Entry, W32K_KBD_LAYOUT, Link);
        ASSERT(Layout->Loaded);
        if (Layout->Handle == Handle)
            return Layout;
    }
    return NULL;
}

static
PW32K_KBD_LAYOUT
W32kThreadLayout(
    _In_opt_ PW32K_THREAD W32Thread)
{
    ASSERT(W32kIsUserLocked());

    if (W32Thread != NULL && W32Thread->KeyboardLayout != NULL && W32Thread->KeyboardLayout->Loaded)
        return W32Thread->KeyboardLayout;
    return W32kDefaultLayout;
}

HKL
NTAPI
W32kThreadLayoutHandle(
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_KBD_LAYOUT Layout = W32kThreadLayout(W32Thread);

    return Layout != NULL ? Layout->Handle : NULL;
}

/* The layout a thread gets before it selects one: the system default input language */
HKL
W32kDefaultLayoutHandleLocked(VOID)
{
    ASSERT(W32kIsUserLocked());

    if (W32kDefaultLayout == NULL || !W32kDefaultLayout->Loaded)
        return NULL;
    return W32kDefaultLayout->Handle;
}

static
PW32K_KBD_LAYOUT
W32kResolveLayout(
    _In_opt_ HKL Handle)
{
    if (Handle == NULL)
        return W32kThreadLayout(W32kGetCurrentThread());
    return W32kFindLayout(Handle);
}

static
VOID
W32kNotifyLayoutChanged(
    _In_ PW32K_THREAD W32Thread,
    _In_ HKL Layout,
    _In_ BOOLEAN Activated,
    _In_ BOOLEAN TellShell)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Activated || TellShell);

    if (W32kFullCallbacks.KeyboardLayoutChanged != NULL)
        W32kFullCallbacks.KeyboardLayoutChanged(W32Thread, Layout, Activated, TellShell);
}

/* imm32 hears of the layout the thread leaves before the switch; the callback can leave the user lock */
static
VOID
W32kNotifyLayoutLeaving(
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_KBD_LAYOUT Current;

    ASSERT(W32kIsUserLockedExclusive());

    Current = W32kThreadLayout(W32Thread);
    if (W32kFullCallbacks.KeyboardLayoutLeaving != NULL)
        W32kFullCallbacks.KeyboardLayoutLeaving(W32Thread, (Current != NULL) ? Current->Handle : NULL);
}

static
VOID
W32kSetThreadLayout(
    _Inout_ PW32K_THREAD W32Thread,
    _In_opt_ PW32K_KBD_LAYOUT Layout)
{
    PW32K_KBD_LAYOUT Previous = W32Thread->KeyboardLayout;

    ASSERT(W32kIsUserLockedExclusive());

    if (Layout != NULL)
        W32kReferenceLayout(Layout);
    W32Thread->KeyboardLayout = Layout;
    W32Thread->DeadChar = 0;
    if (Previous != NULL)
        W32kDereferenceLayout(Previous);
}

/* KLF_SETFORPROCESS: the other threads of the process take the layout too, without WM_INPUTLANGCHANGE */
static
VOID
W32kSetProcessLayout(
    _In_ PW32K_THREAD W32Thread,
    _In_ PW32K_KBD_LAYOUT Layout)
{
    PW32K_THREAD Other;
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Layout->Loaded);

    /* FIXME: a thread the process starts later takes the default layout, not the process's */
    for (Entry = W32Thread->Process->Threads.Flink; Entry != &W32Thread->Process->Threads; Entry = Entry->Flink)
    {
        Other = CONTAINING_RECORD(Entry, W32K_THREAD, ProcessLink);
        ASSERT(Other->Process == W32Thread->Process);
        if (Other != W32Thread)
            W32kSetThreadLayout(Other, Layout);
    }
}

/* KLF_REORDER moves the layout to the head of the list; without it the circular list only rotates */
static
VOID
W32kMoveLayoutToHead(
    _Inout_ PW32K_KBD_LAYOUT Layout)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Layout->Loaded);

    RemoveEntryList(&Layout->Link);
    InsertHeadList(&W32kLayouts, &Layout->Link);
}

VOID
W32kReleaseThreadLayout(
    _Inout_ PW32K_THREAD W32Thread)
{
    ASSERT(W32kIsUserLockedExclusive());

    W32kSetThreadLayout(W32Thread, NULL);
    if (W32kLayoutSyncThread == W32Thread)
        W32kLayoutSyncThread = NULL;
}

/* The thread that owns the keyboard input selected this layout: the input language follows the user to other threads */
VOID
NTAPI
W32kSetForegroundLayout(
    _In_ HKL Layout)
{
    ASSERT(W32kIsUserLockedExclusive());

    W32kForegroundLayout = Layout;
}

/* A thread of the program in the foreground selected this layout, with the keyboard input or without it */
VOID
NTAPI
W32kSetNewThreadLayout(
    _In_ HKL Layout)
{
    ASSERT(W32kIsUserLockedExclusive());

    W32kNewThreadLayout = Layout;
}

/* A new thread starts with the input language the program in the foreground selected last */
VOID
W32kStartThreadLayout(
    _Inout_ PW32K_THREAD W32Thread)
{
    PW32K_KBD_LAYOUT Layout;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32Thread->KeyboardLayout == NULL);

    Layout = W32kNewThreadLayout != NULL ? W32kFindLayout(W32kNewThreadLayout) : NULL;
    if (Layout == NULL && W32kForegroundLayout != NULL)
        Layout = W32kFindLayout(W32kForegroundLayout);
    if (Layout != NULL)
        W32kSetThreadLayout(W32Thread, Layout);
}

static
WORD
W32kModifierBits(
    _In_ PKBDTABLES Tables,
    _In_reads_(256) const UCHAR *State)
{
    const VK_TO_BIT *Bit;
    WORD Bits = 0;

    for (Bit = Tables->pCharModifiers->pVkToBit; Bit->Vk != 0; Bit++)
    {
        if (State[Bit->Vk] & W32K_KEY_DOWN)
            Bits |= Bit->ModBits;
    }
    return Bits;
}

static
UINT
W32kModification(
    _In_ PKBDTABLES Tables,
    _In_ WORD Bits)
{
    if (Bits > Tables->pCharModifiers->wMaxModBits)
        return SHFT_INVALID;
    return Tables->pCharModifiers->ModNumber[Bits];
}

static
const VK_TO_WCHARS1 *
W32kFindVkRow(
    _In_ PKBDTABLES Tables,
    _In_ UCHAR Vk,
    _Outptr_result_maybenull_ const VK_TO_WCHAR_TABLE **Found)
{
    const VK_TO_WCHAR_TABLE *Table;
    const UCHAR *Row;

    *Found = NULL;
    if (Vk == 0 || Vk == W32K_KBD_NONE)
        return NULL;
    for (Table = Tables->pVkToWcharTable; Table->pVkToWchars != NULL; Table++)
    {
        for (Row = (const UCHAR *)Table->pVkToWchars; ((const VK_TO_WCHARS1 *)Row)->VirtualKey != 0; Row += Table->cbSize)
        {
            if (((const VK_TO_WCHARS1 *)Row)->VirtualKey == Vk)
            {
                *Found = Table;
                return (const VK_TO_WCHARS1 *)Row;
            }
        }
    }
    return NULL;
}

static
const VK_TO_WCHARS1 *
W32kNextRow(
    _In_ const VK_TO_WCHAR_TABLE *Table,
    _In_ const VK_TO_WCHARS1 *Row)
{
    return (const VK_TO_WCHARS1 *)((const UCHAR *)Row + Table->cbSize);
}

static
BOOLEAN
W32kComposeDead(
    _In_ PKBDTABLES Tables,
    _In_ WCHAR Dead,
    _In_ WCHAR Char,
    _Out_ PWCHAR Composed,
    _Out_ PBOOLEAN StillDead)
{
    const DEADKEY *Entry;

    *Composed = 0;
    *StillDead = FALSE;
    if (Tables->pDeadKey == NULL)
        return FALSE;
    for (Entry = Tables->pDeadKey; Entry->dwBoth != 0; Entry++)
    {
        if (Entry->dwBoth == (DWORD)MAKELONG(Char, Dead))
        {
            *Composed = Entry->wchComposed;
            *StillDead = (Entry->uFlags & DKF_DEAD) != 0;
            return TRUE;
        }
    }
    return FALSE;
}

static
INT
W32kTranslateKey(
    _In_ PW32K_KBD_LAYOUT Layout,
    _Inout_ PWCHAR DeadChar,
    _In_ UINT VirtualKey,
    _In_ UINT Scan,
    _In_reads_(256) const UCHAR *State,
    _Out_writes_(8) PWCHAR Out,
    _In_ UINT Flags)
{
    PKBDTABLES Tables = Layout->Tables;
    const VK_TO_WCHAR_TABLE *Table;
    const VK_TO_WCHARS1 *Row;
    const UCHAR *Ligature;
    BOOLEAN Keep = (Flags & W32K_KBD_NO_STATE_CHANGE) == 0;
    BOOLEAN StillDead;
    UCHAR Vk = (UCHAR)VirtualKey;
    WCHAR Composed;
    WCHAR Char;
    WORD Bits;
    UINT Modification;
    INT Count;

    if (Scan & W32K_KBD_KEY_UP)
        return 0;
    Bits = W32kModifierBits(Tables, State);
    if ((Bits & (KBDALT | KBDCTRL)) == KBDALT)
        Bits &= ~KBDALT;
    Row = W32kFindVkRow(Tables, Vk, &Table);
    if (Row == NULL)
        return 0;

    if (State[VK_CAPITAL] & W32K_KEY_TOGGLED)
    {
        if ((Row->Attributes & SGCAPS) && (Bits & (KBDCTRL | KBDALT)) == 0)
            Row = W32kNextRow(Table, Row);
        else if ((Row->Attributes & CAPLOK) && (Bits & ~KBDSHIFT) == 0)
            Bits ^= KBDSHIFT;
        else if ((Row->Attributes & CAPLOKALTGR) && (Bits & ~KBDSHIFT) == (KBDCTRL | KBDALT))
            Bits ^= KBDSHIFT;
    }

    Modification = W32kModification(Tables, Bits);
    if (Modification == SHFT_INVALID || Modification >= Table->nModifications)
    {
        if ((Bits & ~KBDSHIFT) == KBDCTRL && Vk >= 'A' && Vk <= 'Z')
        {
            Char = (WCHAR)(Vk - 'A' + 1);
        }
        else
        {
            return 0;
        }
    }
    else
    {
        Char = Row->wch[Modification];
    }

    if (Char == WCH_NONE)
        return 0;
    if (Char == WCH_DEAD)
    {
        Char = W32kNextRow(Table, Row)->wch[Modification];
        if (*DeadChar != 0)
        {
            if (W32kComposeDead(Tables, *DeadChar, Char, &Composed, &StillDead))
            {
                Out[0] = Composed;
                if (Keep)
                    *DeadChar = 0;
                return 1;
            }
            Out[0] = *DeadChar;
            Out[1] = Char;
            if (Keep)
                *DeadChar = 0;
            return 2;
        }
        Out[0] = Char;
        if (Keep)
            *DeadChar = Char;
        return -1;
    }
    if (Char == WCH_LGTR)
    {
        if (Keep)
            *DeadChar = 0;
        if (Tables->pLigature == NULL)
            return 0;
        for (Ligature = (const UCHAR *)Tables->pLigature; ((const LIGATURE1 *)Ligature)->VirtualKey != 0;
             Ligature += Tables->cbLgEntry)
        {
            if (((const LIGATURE1 *)Ligature)->VirtualKey != Vk ||
                ((const LIGATURE1 *)Ligature)->ModificationNumber != Modification)
                continue;
            for (Count = 0; Count < Tables->nLgMax && Count < 8; Count++)
            {
                Char = ((const LIGATURE1 *)Ligature)->wch[Count];
                if (Char == WCH_NONE)
                    break;
                Out[Count] = Char;
            }
            return Count;
        }
        return 0;
    }

    if (*DeadChar != 0)
    {
        if (W32kComposeDead(Tables, *DeadChar, Char, &Composed, &StillDead))
        {
            Out[0] = Composed;
            if (Keep)
                *DeadChar = StillDead ? Composed : 0;
            return StillDead ? -1 : 1;
        }
        Out[0] = *DeadChar;
        Out[1] = Char;
        if (Keep)
            *DeadChar = 0;
        return 2;
    }
    Out[0] = Char;
    return 1;
}

INT
NTAPI
W32kToUnicode(
    _In_ PW32K_THREAD W32Thread,
    _In_ UINT VirtualKey,
    _In_ UINT Scan,
    _In_reads_(256) const UCHAR *State,
    _Out_writes_(8) PWCHAR Buffer,
    _In_ UINT Flags)
{
    PW32K_KBD_LAYOUT Layout;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32Thread != NULL);

    Layout = W32kThreadLayout(W32Thread);
    if (Layout == NULL)
        return 0;
    return W32kTranslateKey(Layout, &W32Thread->DeadChar, VirtualKey, Scan, State, Buffer, Flags);
}

/* The layout's entry for a scan code: the virtual key with its KBDEXT, KBDNUMPAD and other attribute bits */
static
USHORT
W32kScanToFlaggedVk(
    _In_ PKBDTABLES Tables,
    _In_ UINT Scan)
{
    const VSC_VK *Table = NULL;
    UCHAR Code = (UCHAR)Scan;

    if ((Scan & 0xff00) == 0xe000)
        Table = Tables->pVSCtoVK_E0;
    else if ((Scan & 0xff00) == 0xe100)
        Table = Tables->pVSCtoVK_E1;
    else if (Code != 0 && Code < Tables->bMaxVSCtoVK)
        return ((UCHAR)Tables->pusVSCtoVK[Code] == W32K_KBD_NONE) ? 0 : Tables->pusVSCtoVK[Code];
    else
        return 0;

    if (Table == NULL)
        return 0;
    for (; Table->Vsc != 0; Table++)
    {
        if (Table->Vsc == Code)
            return Table->Vk;
    }
    return 0;
}

static
UCHAR
W32kScanToVk(
    _In_ PKBDTABLES Tables,
    _In_ UINT Scan)
{
    return (UCHAR)W32kScanToFlaggedVk(Tables, Scan);
}

/* The digit a KBDNUMPAD key gives with Num Lock on, as the layout tables pair them */
static
UCHAR
W32kNumPadVk(
    _In_ UCHAR Vk)
{
    switch (Vk)
    {
        case VK_INSERT:
            return VK_NUMPAD0;
        case VK_END:
            return VK_NUMPAD1;
        case VK_DOWN:
            return VK_NUMPAD2;
        case VK_NEXT:
            return VK_NUMPAD3;
        case VK_LEFT:
            return VK_NUMPAD4;
        case VK_CLEAR:
            return VK_NUMPAD5;
        case VK_RIGHT:
            return VK_NUMPAD6;
        case VK_HOME:
            return VK_NUMPAD7;
        case VK_UP:
            return VK_NUMPAD8;
        case VK_PRIOR:
            return VK_NUMPAD9;
        case VK_DELETE:
            return VK_DECIMAL;
        default:
            return Vk;
    }
}

UCHAR
NTAPI
W32kVkFromScan(
    _In_opt_ PW32K_THREAD W32Thread,
    _In_ USHORT Scan,
    _In_ BOOLEAN Extended)
{
    PW32K_KBD_LAYOUT Layout;
    USHORT Flagged;

    ASSERT(W32kIsUserLocked());

    Layout = W32kThreadLayout(W32Thread);
    if (Layout == NULL)
        return 0;
    Flagged = W32kScanToFlaggedVk(Layout->Tables, Extended ? (0xe000 | (Scan & 0xff)) : (Scan & 0xff));
    /* With Num Lock on and no Shift held the number pad keys give their digits */
    /* FIXME: Shift with Num Lock on gives the navigation key without the Shift release and press Windows sends around it */
    if ((Flagged & KBDNUMPAD) && (W32kGetKeyboardIndicators() & KEYBOARD_NUM_LOCK_ON) && !W32kIsAsyncKeyDown(VK_SHIFT))
        return W32kNumPadVk((UCHAR)Flagged);
    return (UCHAR)Flagged;
}

/* What the layout makes of a key with the modifiers held; a key that switched to its other column keeps it until it is released */
UCHAR
NTAPI
W32kNlsKeyFunction(
    _In_opt_ PW32K_THREAD W32Thread,
    _In_ UCHAR Vk,
    _In_ BOOLEAN Down,
    _Out_ PUCHAR Param)
{
    PW32K_KBD_LAYOUT Layout;
    const VK_FPARAM *Function;
    const VK_F *Entry = NULL;
    ULONG Modifiers = 0;
    ULONG Mask = 1UL << (Vk % 32);
    PULONG Alternate;
    ULONG Index;

    ASSERT(W32kIsUserLockedExclusive());

    *Param = 0;
    Layout = W32kThreadLayout(W32Thread);
    if (Layout == NULL || Layout->NlsTables == NULL)
        return KBDNLS_SEND_BASE_VK;
    for (Index = 0; Index < Layout->NlsTables->NumOfVkToF; Index++)
    {
        if (Layout->NlsTables->pVkToF[Index].Vk == Vk)
        {
            Entry = &Layout->NlsTables->pVkToF[Index];
            break;
        }
    }
    if (Entry == NULL)
        return KBDNLS_SEND_BASE_VK;

    if (W32kIsAsyncKeyDown(VK_SHIFT))
        Modifiers |= KBDSHIFT;
    if (W32kIsAsyncKeyDown(VK_CONTROL))
        Modifiers |= KBDCTRL;
    if (W32kIsAsyncKeyDown(VK_MENU))
        Modifiers |= KBDALT;
    C_ASSERT((KBDSHIFT | KBDCTRL | KBDALT) < RTL_NUMBER_OF(Entry->NLSFEProc));

    Alternate = &Layout->NlsAlternate[Vk / 32];
    if (Down && Entry->NLSFEProcType == KBDNLS_TYPE_TOGGLE && (Entry->NLSFEProcSwitch & (1 << Modifiers)))
        *Alternate |= Mask;
    Function = (*Alternate & Mask) ? &Entry->NLSFEProcAlt[Modifiers] : &Entry->NLSFEProc[Modifiers];
    if (!Down)
        *Alternate &= ~Mask;
    *Param = (UCHAR)Function->NLSFEProcParam;
    return Function->NLSFEProcIndex;
}

static
UCHAR
W32kGenericVk(
    _In_ UCHAR Vk)
{
    switch (Vk)
    {
        case VK_LSHIFT:
        case VK_RSHIFT:
            return VK_SHIFT;
        case VK_LCONTROL:
        case VK_RCONTROL:
            return VK_CONTROL;
        case VK_LMENU:
        case VK_RMENU:
            return VK_MENU;
        default:
            return Vk;
    }
}

static
UINT
W32kVkToScan(
    _In_ PKBDTABLES Tables,
    _In_ UCHAR Vk,
    _In_ BOOLEAN Prefix)
{
    /* The number pad codes stand for the navigation keys they share a key with */
    static const UCHAR NumPadKeys[] =
    {
        VK_INSERT, VK_END, VK_DOWN, VK_NEXT, VK_LEFT, VK_CLEAR, VK_RIGHT, VK_HOME, VK_UP, VK_PRIOR
    };
    const VSC_VK *Table;
    UINT Code;

    if (Vk >= VK_NUMPAD0 && Vk <= VK_NUMPAD9)
        Vk = NumPadKeys[Vk - VK_NUMPAD0];
    else if (Vk == VK_DECIMAL)
        Vk = VK_DELETE;
    switch (Vk)
    {
        case VK_SHIFT:
            Vk = VK_LSHIFT;
            break;
        case VK_CONTROL:
            Vk = VK_LCONTROL;
            break;
        case VK_MENU:
            Vk = VK_LMENU;
            break;
        default:
            break;
    }
    if (Vk == 0 || Vk == W32K_KBD_NONE)
        return 0;
    for (Code = 1; Code < Tables->bMaxVSCtoVK; Code++)
    {
        if ((UCHAR)Tables->pusVSCtoVK[Code] == Vk)
            return Code;
    }
    for (Table = Tables->pVSCtoVK_E0; Table != NULL && Table->Vsc != 0; Table++)
    {
        if ((UCHAR)Table->Vk == Vk)
            return Prefix ? (0xe000 | Table->Vsc) : Table->Vsc;
    }
    for (Table = Tables->pVSCtoVK_E1; Table != NULL && Table->Vsc != 0; Table++)
    {
        if ((UCHAR)Table->Vk == Vk)
            return Prefix ? (0xe100 | Table->Vsc) : Table->Vsc;
    }
    return 0;
}

static
UINT
W32kVkToChar(
    _In_ PKBDTABLES Tables,
    _In_ UCHAR Vk)
{
    const VK_TO_WCHAR_TABLE *Table;
    const VK_TO_WCHARS1 *Row = W32kFindVkRow(Tables, Vk, &Table);
    UINT Modification = W32kModification(Tables, 0);
    WCHAR Char;

    if (Row == NULL || Modification == SHFT_INVALID || Modification >= Table->nModifications)
        return 0;
    Char = Row->wch[Modification];
    if (Char == WCH_NONE || Char == WCH_LGTR)
        return 0;
    if (Char == WCH_DEAD)
        return 0x80000000 | W32kNextRow(Table, Row)->wch[Modification];
    return RtlUpcaseUnicodeChar(Char);
}

static
SHORT
W32kCharToVk(
    _In_ PKBDTABLES Tables,
    _In_ WCHAR Char)
{
    const VK_TO_WCHAR_TABLE *Table;
    const UCHAR *Row;
    const VK_TO_WCHARS1 *Entry;
    UINT Column;
    WORD Bits;

    if (Char == WCH_NONE || Char == WCH_DEAD || Char == WCH_LGTR)
        return -1;
    for (Table = Tables->pVkToWcharTable; Table->pVkToWchars != NULL; Table++)
    {
        for (Row = (const UCHAR *)Table->pVkToWchars; ((const VK_TO_WCHARS1 *)Row)->VirtualKey != 0; Row += Table->cbSize)
        {
            Entry = (const VK_TO_WCHARS1 *)Row;
            if (Entry->VirtualKey == W32K_KBD_NONE)
                continue;
            for (Column = 0; Column < Table->nModifications; Column++)
            {
                if (Entry->wch[Column] != Char)
                    continue;
                for (Bits = 0; Bits <= Tables->pCharModifiers->wMaxModBits; Bits++)
                {
                    if (Tables->pCharModifiers->ModNumber[Bits] == Column)
                        return (SHORT)MAKEWORD(Entry->VirtualKey, Bits);
                }
            }
        }
    }
    if (Char >= 0x01 && Char <= 0x1a)
        return (SHORT)MAKEWORD('A' + Char - 1, KBDCTRL);
    return -1;
}

static
const WCHAR *
W32kKeyName(
    _In_ PKBDTABLES Tables,
    _In_ LONG LParam,
    _Out_writes_(2) PWCHAR Single)
{
    const VSC_LPWSTR *Names;
    LPWSTR *DeadNames;
    BOOLEAN Extended = (LParam & W32K_KBD_EXTENDED) != 0;
    UCHAR Code = (UCHAR)(LParam >> 16);
    UINT Char;
    UCHAR Vk;

    if (LParam & W32K_KBD_DONT_CARE)
    {
        if (Code == SCANCODE_RSHIFT && !Extended)
            Code = SCANCODE_LSHIFT;
        if (Code == SCANCODE_CTRL || Code == SCANCODE_ALT)
            Extended = FALSE;
    }
    Names = Extended ? Tables->pKeyNamesExt : Tables->pKeyNames;
    for (; Names != NULL && Names->vsc != 0; Names++)
    {
        if (Names->vsc == Code)
            return Names->pwsz;
    }
    Vk = W32kScanToVk(Tables, Extended ? (0xe000 | Code) : Code);
    Char = (Vk != 0) ? W32kVkToChar(Tables, Vk) : 0;
    if (Char == 0)
        return NULL;
    /* Each dead key name starts with the dead character it names */
    if (Char & 0x80000000)
    {
        for (DeadNames = Tables->pKeyNamesDead; DeadNames != NULL && *DeadNames != NULL; DeadNames++)
        {
            if ((*DeadNames)[0] == (WCHAR)Char && (*DeadNames)[1] != UNICODE_NULL)
                return *DeadNames + 1;
        }
    }
    Single[0] = (WCHAR)Char;
    Single[1] = UNICODE_NULL;
    return Single;
}

static
NTSTATUS
W32kCaptureKeyState(
    _In_reads_(256) const BYTE *UserState,
    _Out_writes_(256) PUCHAR State)
{
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        ProbeForRead(UserState, 256, 1);
        RtlCopyMemory(State, UserState, 256);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

static
BOOLEAN
W32kEnterCurrentThread(
    _Out_ PW32K_THREAD *W32Thread)
{
    *W32Thread = W32kGetCurrentThread();
    if (*W32Thread == NULL)
        return FALSE;
    W32kEnterUserExclusive();
    return TRUE;
}

INT
APIENTRY
NtUserToUnicodeEx(
    _In_ UINT VirtualKey,
    _In_ UINT Scan,
    _In_reads_(256) const BYTE *KeyState,
    _Out_writes_(Count) LPWSTR Buffer,
    _In_ INT Count,
    _In_ UINT Flags,
    _In_opt_ HKL Handle)
{
    UCHAR State[256];
    WCHAR Out[8] = { 0 };
    PW32K_KBD_LAYOUT Layout;
    PW32K_THREAD W32Thread;
    NTSTATUS Status;
    INT Result = 0;
    INT Copy;

    PAGED_CODE();

    if (Count < 0)
        return 0;
    Status = W32kCaptureKeyState(KeyState, State);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastError(ERROR_NOACCESS);
        return 0;
    }
    if (!W32kEnterCurrentThread(&W32Thread))
        return 0;
    Layout = W32kResolveLayout(Handle);
    if (Layout != NULL)
        Result = W32kTranslateKey(Layout, &W32Thread->DeadChar, VirtualKey, Scan, State, Out, Flags);
    W32kLeaveUser();

    Copy = (Result < 0) ? 1 : Result;
    if (Copy > Count)
        Copy = Count;
    if (Count == 0)
        return 0;
    _SEH2_TRY
    {
        ProbeForWrite(Buffer, min(Copy + 1, Count) * sizeof(WCHAR), sizeof(WCHAR));
        RtlCopyMemory(Buffer, Out, Copy * sizeof(WCHAR));
        if (Copy < Count)
            Buffer[Copy] = UNICODE_NULL;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastError(ERROR_NOACCESS);
        return 0;
    }
    return (Result < 0) ? Result : Copy;
}

UINT
APIENTRY
NtUserMapVirtualKeyEx(
    _In_ UINT Code,
    _In_ UINT Type,
    _In_opt_ HKL Handle,
    _In_ ULONG_PTR Argument4)
{
    PW32K_KBD_LAYOUT Layout;
    UINT Result = 0;

    PAGED_CODE();
    /* FIXME: the fourth argument is not measured and is ignored */
    UNREFERENCED_PARAMETER(Argument4);

    W32kEnterUserShared();
    Layout = W32kResolveLayout(Handle);
    if (Layout != NULL)
    {
        switch (Type)
        {
            case MAPVK_VK_TO_VSC:
                Result = W32kVkToScan(Layout->Tables, (UCHAR)Code, FALSE);
                break;
            case MAPVK_VSC_TO_VK:
                Result = W32kGenericVk(W32kScanToVk(Layout->Tables, Code));
                break;
            case MAPVK_VK_TO_CHAR:
                Result = W32kVkToChar(Layout->Tables, (UCHAR)Code);
                break;
            case MAPVK_VSC_TO_VK_EX:
                Result = W32kScanToVk(Layout->Tables, Code);
                break;
            case MAPVK_VK_TO_VSC_EX:
                Result = W32kVkToScan(Layout->Tables, (UCHAR)Code, TRUE);
                break;
            default:
                break;
        }
    }
    W32kLeaveUser();
    return Result;
}

SHORT
APIENTRY
NtUserVkKeyScanEx(
    _In_ WCHAR Char,
    _In_opt_ HKL Handle,
    _In_ ULONG_PTR Argument3)
{
    PW32K_KBD_LAYOUT Layout;
    SHORT Result = -1;

    PAGED_CODE();
    /* FIXME: the third argument is not measured and is ignored */
    UNREFERENCED_PARAMETER(Argument3);

    W32kEnterUserShared();
    Layout = W32kResolveLayout(Handle);
    if (Layout != NULL)
        Result = W32kCharToVk(Layout->Tables, Char);
    W32kLeaveUser();
    return Result;
}

INT
APIENTRY
NtUserGetKeyNameText(
    _In_ LONG LParam,
    _Out_writes_(Size) LPWSTR Buffer,
    _In_ INT Size)
{
    WCHAR Name[64];
    WCHAR Single[2];
    const WCHAR *Found;
    PW32K_KBD_LAYOUT Layout;
    NTSTATUS Status = STATUS_SUCCESS;
    SIZE_T Length = 0;

    PAGED_CODE();

    if (Size <= 0)
        return 0;
    W32kEnterUserShared();
    Layout = W32kThreadLayout(W32kGetCurrentThread());
    Found = (Layout != NULL) ? W32kKeyName(Layout->Tables, LParam, Single) : NULL;
    if (Found != NULL)
    {
        Length = wcslen(Found);
        if (Length >= RTL_NUMBER_OF(Name))
            Length = RTL_NUMBER_OF(Name) - 1;
        RtlCopyMemory(Name, Found, Length * sizeof(WCHAR));
    }
    W32kLeaveUser();

    if (Length >= (SIZE_T)Size)
        Length = Size - 1;
    _SEH2_TRY
    {
        ProbeForWrite(Buffer, (Length + 1) * sizeof(WCHAR), sizeof(WCHAR));
        RtlCopyMemory(Buffer, Name, Length * sizeof(WCHAR));
        Buffer[Length] = UNICODE_NULL;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastError(ERROR_NOACCESS);
        return 0;
    }
    return (INT)Length;
}

/* The system default moves to the layout that takes the place of this one, or to the first that is left */
static
VOID
W32kUnloadLayout(
    _Inout_ PW32K_KBD_LAYOUT Layout,
    _Inout_opt_ PW32K_KBD_LAYOUT Successor)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Layout->Loaded);
    ASSERT(Successor != Layout);

    /* TODO: threads using an unloaded layout move to another loaded layout */
    RemoveEntryList(&Layout->Link);
    Layout->Loaded = FALSE;
    if (W32kForegroundLayout == Layout->Handle)
        W32kForegroundLayout = NULL;
    if (W32kDefaultLayout == Layout)
    {
        if (Successor == NULL && !IsListEmpty(&W32kLayouts))
            Successor = CONTAINING_RECORD(W32kLayouts.Flink, W32K_KBD_LAYOUT, Link);
        W32kDefaultLayout = Successor;
        if (Successor != NULL)
            W32kReferenceLayout(Successor);
        W32kDereferenceLayout(Layout);
    }
    W32kDereferenceLayout(Layout);
}

HKL
APIENTRY
NtUserLoadKeyboardLayoutEx(
    _In_ HANDLE File,
    _In_ DWORD TableOffset,
    _In_ DWORD NlsTableOffset,
    _In_opt_ PVOID TableMulti,
    _In_opt_ HKL Unload,
    _In_ PUNICODE_STRING Klid,
    _In_ DWORD Handle,
    _In_ UINT Flags)
{
    UNICODE_STRING Captured;
    WCHAR Name[KL_NAMELENGTH] = { 0 };
    PW32K_KBD_LAYOUT Layout;
    PW32K_KBD_LAYOUT Existing;
    PW32K_KBD_LAYOUT Replaced;
    PW32K_THREAD W32Thread;
    PUCHAR Data = NULL;
    ULONG Size = 0;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Loaded = FALSE;
    BOOLEAN Activated = FALSE;
    HKL Result;
    ULONG i;

    PAGED_CODE();
    /* FIXME: the position of the second table offset among the arguments is not measured */
    UNREFERENCED_PARAMETER(TableMulti);
    /* TODO: KLF_REPLACELANG */

    _SEH2_TRY
    {
        ProbeForRead(Klid, sizeof(*Klid), sizeof(ULONG_PTR));
        Captured = *Klid;
        if (Captured.Length != (KL_NAMELENGTH - 1) * sizeof(WCHAR))
            Status = STATUS_INVALID_PARAMETER;
        else
        {
            ProbeForRead(Captured.Buffer, Captured.Length, sizeof(WCHAR));
            for (i = 0; i < KL_NAMELENGTH - 1; i++)
                Name[i] = RtlUpcaseUnicodeChar(Captured.Buffer[i]);
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status) || Handle == 0)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    W32Thread = W32kGetCurrentThread();
    if (W32Thread == NULL)
        return NULL;

    W32kEnterUserShared();
    Existing = W32kFindLayout(LongToHandle((LONG)Handle));
    W32kLeaveUser();
    if (Existing == NULL)
    {
        Status = W32kReadLayoutFile(File, &Data, &Size);
        if (!NT_SUCCESS(Status))
        {
            W32kSetLastError(RtlNtStatusToDosError(Status));
            return NULL;
        }
    }

    Layout = NULL;
    if (Data != NULL)
    {
        Layout = ExAllocatePoolZero(PagedPool, sizeof(*Layout), W32K_TAG_KBD_LAYOUT);
        if (Layout == NULL)
            Status = STATUS_NO_MEMORY;
        else
            Status = W32kMapLayoutImage(Layout, Data, Size, TableOffset, NlsTableOffset);
        ExFreePoolWithTag(Data, W32K_TAG_KBD_FILE);
        if (!NT_SUCCESS(Status))
        {
            if (Layout != NULL)
            {
                if (Layout->Image != NULL)
                    ExFreePoolWithTag(Layout->Image, W32K_TAG_KBD_FILE);
                ExFreePoolWithTag(Layout, W32K_TAG_KBD_LAYOUT);
            }
            W32kSetLastError(RtlNtStatusToDosError(Status));
            return NULL;
        }
        Layout->References = 1;
        Layout->Handle = LongToHandle((LONG)Handle);
        RtlCopyMemory(Layout->Name, Name, sizeof(Name));
    }

    W32kEnterUserExclusive();
    Existing = W32kFindLayout(LongToHandle((LONG)Handle));
    if (Existing == NULL && Layout != NULL)
    {
        Layout->Loaded = TRUE;
        InsertTailList(&W32kLayouts, &Layout->Link);
        Existing = Layout;
        Layout = NULL;
        Loaded = TRUE;
    }
    if (Existing != NULL)
    {
        W32kReferenceLayout(Existing);
        Replaced = (Unload != NULL) ? W32kFindLayout(Unload) : NULL;
        if (Replaced != NULL && Replaced != Existing)
        {
            RemoveEntryList(&Existing->Link);
            InsertTailList(&Replaced->Link, &Existing->Link);
            W32kUnloadLayout(Replaced, Existing);
        }
        if (W32kDefaultLayout == NULL)
        {
            W32kReferenceLayout(Existing);
            W32kDefaultLayout = Existing;
        }
        if (Flags & KLF_REORDER)
            W32kMoveLayoutToHead(Existing);
        if ((Flags & (KLF_ACTIVATE | KLF_REORDER)) && W32kThreadLayout(W32Thread) != Existing)
        {
            W32kNotifyLayoutLeaving(W32Thread);
            if (Existing->Loaded && W32kThreadLayout(W32Thread) != Existing)
            {
                W32kSetThreadLayout(W32Thread, Existing);
                Activated = TRUE;
            }
        }
        if (Existing->Loaded && (Flags & KLF_SETFORPROCESS) && (Flags & (KLF_ACTIVATE | KLF_REORDER)))
            W32kSetProcessLayout(W32Thread, Existing);
        Result = Existing->Handle;
        W32kDereferenceLayout(Existing);
    }
    else
    {
        W32kSetLastError(ERROR_FILE_NOT_FOUND);
        Result = NULL;
    }
    if (Layout != NULL)
    {
        Layout->Loaded = FALSE;
        W32kDereferenceLayout(Layout);
    }
    if (Activated || (Loaded && !(Flags & KLF_NOTELLSHELL)))
        W32kNotifyLayoutChanged(W32Thread, Result, Activated, (Loaded || Activated) && !(Flags & KLF_NOTELLSHELL));
    W32kLeaveUser();
    return Result;
}

HKL
NTAPI
W32kActivateKeyboardLayoutLocked(
    _In_ PW32K_THREAD W32Thread,
    _In_ HKL Handle,
    _In_ UINT Flags)
{
    PW32K_KBD_LAYOUT Current;
    PW32K_KBD_LAYOUT Layout;
    PLIST_ENTRY Entry;
    HKL Previous = NULL;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32Thread != NULL);

    Current = W32kThreadLayout(W32Thread);
    if (Handle == (HKL)HKL_NEXT || Handle == (HKL)HKL_PREV)
    {
        Layout = NULL;
        if (Current != NULL && !IsListEmpty(&W32kLayouts))
        {
            Entry = (Handle == (HKL)HKL_NEXT) ? Current->Link.Flink : Current->Link.Blink;
            if (Entry == &W32kLayouts)
                Entry = (Handle == (HKL)HKL_NEXT) ? W32kLayouts.Flink : W32kLayouts.Blink;
            Layout = CONTAINING_RECORD(Entry, W32K_KBD_LAYOUT, Link);
        }
    }
    else
    {
        Layout = W32kFindLayout(Handle);
    }
    if (Layout == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    Previous = (Current != NULL) ? Current->Handle : NULL;
    if (Flags & KLF_REORDER)
        W32kMoveLayoutToHead(Layout);
    W32kReferenceLayout(Layout);
    if (Layout != Current)
        W32kNotifyLayoutLeaving(W32Thread);
    if (!Layout->Loaded)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        Previous = NULL;
    }
    else
    {
        Current = W32kThreadLayout(W32Thread);
        if (Flags & KLF_SETFORPROCESS)
            W32kSetProcessLayout(W32Thread, Layout);
        W32kSetThreadLayout(W32Thread, Layout);
        if (Layout != Current)
            W32kNotifyLayoutChanged(W32Thread, Layout->Handle, TRUE, TRUE);
    }
    W32kDereferenceLayout(Layout);
    return Previous;
}

HKL
APIENTRY
NtUserActivateKeyboardLayout(
    _In_ HKL Handle,
    _In_ UINT Flags)
{
    PW32K_THREAD W32Thread;
    HKL Previous;

    PAGED_CODE();

    if (!W32kEnterCurrentThread(&W32Thread))
        return NULL;
    Previous = W32kActivateKeyboardLayoutLocked(W32Thread, Handle, Flags);
    W32kLeaveUser();
    return Previous;
}

/* The layout after or before the thread's one in the list the user selected, NULL when no other one matches */
HKL
NTAPI
W32kNextLayoutLocked(
    _In_ PW32K_THREAD W32Thread,
    _In_ BOOLEAN Forward,
    _In_ W32K_LAYOUT_FILTER Filter)
{
    PW32K_KBD_LAYOUT Current = W32kThreadLayout(W32Thread);
    PW32K_KBD_LAYOUT Layout;
    PLIST_ENTRY Entry;

    PAGED_CODE();
    ASSERT(W32kIsUserLocked());

    if (Current == NULL)
        return NULL;
    ASSERT(Current->Loaded);
    for (Entry = Forward ? Current->Link.Flink : Current->Link.Blink; Entry != &Current->Link;
         Entry = Forward ? Entry->Flink : Entry->Blink)
    {
        if (Entry == &W32kLayouts)
            continue;
        Layout = CONTAINING_RECORD(Entry, W32K_KBD_LAYOUT, Link);
        ASSERT(Layout->Loaded);
        if (Filter == W32kLayoutAny ||
            (Filter == W32kLayoutSameLanguage) == (LOWORD(Layout->Handle) == LOWORD(Current->Handle)))
        {
            return Layout->Handle;
        }
    }
    return NULL;
}

/* The caller owns the keyboard input. The activation sends messages and can leave the user lock */
VOID
NTAPI
W32kSyncForegroundLayout(
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_THREAD Previous;
    PW32K_KBD_LAYOUT Current;
    PW32K_KBD_LAYOUT Layout;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32Thread == W32kGetCurrentThread());

    if (W32kForegroundLayout == NULL || W32kLayoutSyncThread == W32Thread)
        return;
    Current = W32kThreadLayout(W32Thread);
    if (Current != NULL && Current->Handle == W32kForegroundLayout)
        return;
    Layout = W32kFindLayout(W32kForegroundLayout);
    if (Layout == NULL)
        return;
    Previous = W32kLayoutSyncThread;
    W32kLayoutSyncThread = W32Thread;
    W32kActivateKeyboardLayoutLocked(W32Thread, Layout->Handle, 0);
    if (W32kLayoutSyncThread == W32Thread)
        W32kLayoutSyncThread = Previous;
}

BOOL
APIENTRY
NtUserUnloadKeyboardLayout(
    _In_ HKL Handle)
{
    PW32K_KBD_LAYOUT Layout;
    PW32K_THREAD W32Thread;

    PAGED_CODE();

    if (!W32kEnterCurrentThread(&W32Thread))
        return FALSE;
    Layout = W32kFindLayout(Handle);
    if (Layout == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    W32kUnloadLayout(Layout, NULL);
    W32kLeaveUser();
    return TRUE;
}

INT
APIENTRY
NtUserGetKeyboardType(
    _In_ INT TypeFlag)
{
    /* The number of function keys of each original keyboard type */
    static const UCHAR FunctionKeys[] = { 0, 10, 12, 10, 12, 10, 24 };
    PW32K_KBD_LAYOUT Layout;
    DWORD Type = 0, SubType = 0;

    PAGED_CODE();

    W32kEnterUserShared();
    Layout = W32kThreadLayout(W32kGetCurrentThread());
    if (Layout != NULL)
    {
        Type = Layout->Tables->dwType;
        SubType = Layout->Tables->dwSubType;
    }
    W32kLeaveUser();

    /* FIXME: a layout without a type takes the enhanced 101/102-key keyboard, not the type of the hardware keyboard */
    if (Type == 0)
        Type = 4;
    switch (TypeFlag)
    {
        case 0:
            return (INT)Type;
        case 1:
            return (INT)SubType;
        case 2:
            return Type < RTL_NUMBER_OF(FunctionKeys) ? FunctionKeys[Type] : 12;
        default:
            return 0;
    }
}

HKL
APIENTRY
NtUserGetKeyboardLayout(
    _In_ DWORD ThreadId)
{
    PW32K_KBD_LAYOUT Layout;
    PW32K_THREAD W32Thread;
    PETHREAD Thread = NULL;
    HKL Result;

    PAGED_CODE();

    if (ThreadId != 0 && !NT_SUCCESS(W32kLookupSessionThread(ThreadId, &Thread)))
        return NULL;
    W32kEnterUserShared();
    if (Thread != NULL)
        W32Thread = PsIsThreadTerminating(Thread) ? NULL : PsGetThreadWin32Thread(Thread);
    else
        W32Thread = W32kGetCurrentThread();
    Layout = W32kThreadLayout(W32Thread);
    Result = (Layout != NULL) ? Layout->Handle : NULL;
    W32kLeaveUser();
    if (Thread != NULL)
        ObDereferenceObject(Thread);
    return Result;
}

UINT
APIENTRY
NtUserGetKeyboardLayoutList(
    _In_ INT Count,
    _Out_writes_to_opt_(Count, return) HKL *Buffer)
{
    HKL Handles[64];
    PW32K_KBD_LAYOUT Layout;
    PLIST_ENTRY Entry;
    NTSTATUS Status = STATUS_SUCCESS;
    UINT Total = 0;
    UINT Copy;

    PAGED_CODE();

    W32kEnterUserShared();
    for (Entry = W32kLayouts.Flink; Entry != &W32kLayouts; Entry = Entry->Flink)
    {
        Layout = CONTAINING_RECORD(Entry, W32K_KBD_LAYOUT, Link);
        if (Total < RTL_NUMBER_OF(Handles))
            Handles[Total] = Layout->Handle;
        Total++;
    }
    W32kLeaveUser();
    if (Total > RTL_NUMBER_OF(Handles))
        Total = RTL_NUMBER_OF(Handles);
    if (Count <= 0)
        return Total;

    Copy = min(Total, (UINT)Count);
    _SEH2_TRY
    {
        ProbeForWrite(Buffer, Copy * sizeof(HKL), sizeof(HKL));
        RtlCopyMemory(Buffer, Handles, Copy * sizeof(HKL));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastError(ERROR_NOACCESS);
        return 0;
    }
    return Copy;
}

BOOLEAN
NTAPI
W32kGetThreadLayoutName(
    _In_ PW32K_THREAD W32Thread,
    _Out_writes_(KL_NAMELENGTH) PWCHAR Name)
{
    PW32K_KBD_LAYOUT Layout;

    ASSERT(W32kIsUserLocked());

    Layout = W32kThreadLayout(W32Thread);
    if (Layout == NULL)
        return FALSE;
    RtlCopyMemory(Name, Layout->Name, KL_NAMELENGTH * sizeof(WCHAR));
    ASSERT(Name[KL_NAMELENGTH - 1] == UNICODE_NULL);
    return TRUE;
}
