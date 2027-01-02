/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Font backend that forwards to the user-mode font driver host
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "fontp.h"
#include "glyphcache.h"

#define W32K_UMFD_TAG 'dfmU'
#define W32K_UMFD_GLYPH_ROOM 0xC000U

typedef struct _W32K_UMFD_PENDING
{
    LIST_ENTRY Entry;
    KEVENT Done;
    NTSTATUS Status;
    PW32K_UMFD_REQUEST Request;
    PW32K_UMFD_REPLY Reply;
    ULONG DataRoom;
} W32K_UMFD_PENDING, *PW32K_UMFD_PENDING;

typedef struct _W32K_UMFD_SESSION
{
    KGUARDED_MUTEX W32kUmfdLock;
    LIST_ENTRY W32kUmfdQueue;
    KEVENT W32kUmfdWork;
    PETHREAD W32kUmfdHostThread;
    PW32K_UMFD_PENDING W32kUmfdCurrent;
    ULONG W32kUmfdSequence;
    LONG W32kUmfdRegistered;
    LIST_ENTRY W32kMemoryFonts;
} W32K_UMFD_SESSION;

/* The process that added a memory font: the font is private to it and goes when it exits */
typedef struct _W32K_MEMORY_FONT
{
    LIST_ENTRY Link;
    ULONG Id;
    HANDLE ProcessId;
} W32K_MEMORY_FONT, *PW32K_MEMORY_FONT;

W32K_DEFINE_SESSION_PART(W32kUmfdSession, W32K_UMFD_SESSION, NULL);

#define W32kUmfdSessionOf() W32K_FULL_SESSION(W32kUmfdSession, W32K_UMFD_SESSION)
#define W32kUmfdLock (W32kUmfdSessionOf()->W32kUmfdLock)
#define W32kUmfdQueue (W32kUmfdSessionOf()->W32kUmfdQueue)
#define W32kUmfdWork (W32kUmfdSessionOf()->W32kUmfdWork)
#define W32kUmfdHostThread (W32kUmfdSessionOf()->W32kUmfdHostThread)
#define W32kUmfdCurrent (W32kUmfdSessionOf()->W32kUmfdCurrent)
#define W32kUmfdSequence (W32kUmfdSessionOf()->W32kUmfdSequence)
#define W32kUmfdRegistered (W32kUmfdSessionOf()->W32kUmfdRegistered)
#define W32kMemoryFonts (W32kUmfdSessionOf()->W32kMemoryFonts)

NTSTATUS
W32kUmfdInitialize(VOID)
{
    KeInitializeGuardedMutex(&W32kUmfdLock);
    InitializeListHead(&W32kUmfdQueue);
    InitializeListHead(&W32kMemoryFonts);
    KeInitializeEvent(&W32kUmfdWork, SynchronizationEvent, FALSE);
    return STATUS_SUCCESS;
}

BOOLEAN
W32kUmfdIsHostRegistered(VOID)
{
    return ReadAcquire(&W32kUmfdRegistered) != 0;
}

static
VOID
W32kUmfdComplete(
    _Inout_ PW32K_UMFD_PENDING Pending,
    _In_ NTSTATUS Status)
{
    Pending->Status = Status;
    KeSetEvent(&Pending->Done, IO_NO_INCREMENT, FALSE);
}

static
NTSTATUS
W32kUmfdCall(
    _Inout_ PW32K_UMFD_REQUEST Request,
    _Out_ PW32K_UMFD_REPLY *Reply,
    _In_ ULONG DataRoom)
{
    PW32K_UMFD_PENDING Pending;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Request->Code > W32kUmfdRegister && Request->Code < W32kUmfdCodeMax);
    ASSERT(DataRoom <= W32K_UMFD_MAX_DATA);
    ASSERT(Request->DataSize <= W32K_UMFD_MAX_DATA);
    *Reply = NULL;
    if (PsGetCurrentThread() == W32kUmfdHostThread)
    {
        ASSERT(FALSE);
        return STATUS_POSSIBLE_DEADLOCK;
    }
    Pending = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Pending), W32K_UMFD_TAG);
    if (Pending == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Pending->Reply = ExAllocatePoolUninitialized(PagedPool, sizeof(W32K_UMFD_REPLY) + DataRoom, W32K_UMFD_TAG);
    if (Pending->Reply == NULL)
    {
        ExFreePoolWithTag(Pending, W32K_UMFD_TAG);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlZeroMemory(Pending->Reply, sizeof(*Pending->Reply));
    KeInitializeEvent(&Pending->Done, NotificationEvent, FALSE);
    Pending->Request = Request;
    Pending->DataRoom = DataRoom;
    Request->Size = sizeof(*Request);

    KeAcquireGuardedMutex(&W32kUmfdLock);
    if (W32kUmfdRegistered == 0)
    {
        KeReleaseGuardedMutex(&W32kUmfdLock);
        ExFreePoolWithTag(Pending->Reply, W32K_UMFD_TAG);
        ExFreePoolWithTag(Pending, W32K_UMFD_TAG);
        return STATUS_DEVICE_NOT_READY;
    }
    Request->Sequence = ++W32kUmfdSequence;
    InsertTailList(&W32kUmfdQueue, &Pending->Entry);
    KeReleaseGuardedMutex(&W32kUmfdLock);
    KeSetEvent(&W32kUmfdWork, IO_NO_INCREMENT, FALSE);

    KeWaitForSingleObject(&Pending->Done, Executive, KernelMode, FALSE, NULL);
    Status = Pending->Status;
    if (NT_SUCCESS(Status))
    {
        ASSERT(Pending->Reply->Sequence == Request->Sequence);
        ASSERT(Pending->Reply->DataSize <= DataRoom);
        *Reply = Pending->Reply;
    }
    else
    {
        ExFreePoolWithTag(Pending->Reply, W32K_UMFD_TAG);
    }
    ExFreePoolWithTag(Pending, W32K_UMFD_TAG);
    return Status;
}

static
VOID
W32kUmfdFreeReply(
    _In_opt_ PW32K_UMFD_REPLY Reply)
{
    if (Reply != NULL)
        ExFreePoolWithTag(Reply, W32K_UMFD_TAG);
}

VOID
W32kUmfdThreadExit(
    _In_ PETHREAD Thread)
{
    PW32K_UMFD_PENDING Current;
    PW32K_UMFD_PENDING Pending;
    LIST_ENTRY Failed;

    if (Thread != ReadPointerNoFence((PVOID *)&W32kUmfdHostThread))
        return;
    ASSERT(Thread == PsGetCurrentThread());
    ERR("the font driver host exited\n");
    Current = W32kUmfdCurrent;
    W32kUmfdCurrent = NULL;
    InitializeListHead(&Failed);
    KeAcquireGuardedMutex(&W32kUmfdLock);
    ASSERT(W32kUmfdHostThread == Thread);
    InterlockedExchange(&W32kUmfdRegistered, 0);
    W32kUmfdHostThread = NULL;
    while (!IsListEmpty(&W32kUmfdQueue))
        InsertTailList(&Failed, RemoveHeadList(&W32kUmfdQueue));
    KeReleaseGuardedMutex(&W32kUmfdLock);
    while (!IsListEmpty(&Failed))
    {
        Pending = CONTAINING_RECORD(RemoveHeadList(&Failed), W32K_UMFD_PENDING, Entry);
        W32kUmfdComplete(Pending, STATUS_PROCESS_IS_TERMINATING);
    }
    if (Current != NULL)
        W32kUmfdComplete(Current, STATUS_PROCESS_IS_TERMINATING);
    ObDereferenceObject(Thread);
    /* FIXME: the fonts realized through this host stay referenced; a new host does not reload them */
}

static
INT
W32kUmfdRegisterHost(
    _In_ const W32K_UMFD_REPLY *Header)
{
    PETHREAD Thread = PsGetCurrentThread();

    if (Header->Arg[0] != W32K_UMFD_VERSION)
        return -1;
    /* FIXME: Windows runs the host as the UMFD virtual account and learns of it from winlogon */
    if (!SeSinglePrivilegeCheck(SeExports->SeTcbPrivilege, UserMode))
        return -1;
    KeAcquireGuardedMutex(&W32kUmfdLock);
    if (W32kUmfdHostThread != NULL)
    {
        KeReleaseGuardedMutex(&W32kUmfdLock);
        return -1;
    }
    ObReferenceObject(Thread);
    W32kUmfdHostThread = Thread;
    InterlockedExchange(&W32kUmfdRegistered, 1);
    KeReleaseGuardedMutex(&W32kUmfdLock);
    return 0;
}

static
INT
W32kUmfdTakeReply(
    _In_ INT InputSize,
    _In_reads_bytes_(InputSize) PCSTR Input,
    _In_ const W32K_UMFD_REPLY *Header)
{
    PW32K_UMFD_PENDING Current = W32kUmfdCurrent;
    NTSTATUS Status = STATUS_SUCCESS;

    if (Current == NULL || Header->Sequence != Current->Request->Sequence || Header->Code != Current->Request->Code ||
        Header->DataSize > Current->DataRoom || (ULONG)InputSize != sizeof(W32K_UMFD_REPLY) + Header->DataSize)
    {
        if (Current != NULL)
        {
            W32kUmfdCurrent = NULL;
            W32kUmfdComplete(Current, STATUS_INVALID_PARAMETER);
        }
        return -1;
    }
    _SEH2_TRY
    {
        RtlCopyMemory(Current->Reply, Input, InputSize);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    W32kUmfdCurrent = NULL;
    if (NT_SUCCESS(Status) && Current->Reply->DataSize != Header->DataSize)
        Status = STATUS_INVALID_PARAMETER;
    W32kUmfdComplete(Current, Status);
    return NT_SUCCESS(Status) ? 0 : -1;
}

INT
W32kUmfdEscape(
    _In_ INT InputSize,
    _In_reads_bytes_opt_(InputSize) PCSTR Input,
    _In_ INT OutputSize,
    _Out_writes_bytes_opt_(OutputSize) PSTR Output)
{
    W32K_UMFD_REPLY Header;
    PW32K_UMFD_PENDING Next;
    NTSTATUS Status;
    INT Result;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Input == NULL || Output == NULL || InputSize < (INT)sizeof(Header) ||
        InputSize > (INT)(sizeof(Header) + W32K_UMFD_MAX_DATA) || OutputSize < (INT)sizeof(W32K_UMFD_REQUEST))
        return -1;
    _SEH2_TRY
    {
        ProbeForRead(Input, InputSize, sizeof(ULONG));
        ProbeForWrite(Output, OutputSize, sizeof(ULONG));
        RtlCopyMemory(&Header, Input, sizeof(Header));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return -1);
    }
    _SEH2_END;

    if (Header.Code == W32kUmfdRegister)
        Result = W32kUmfdRegisterHost(&Header);
    else if (PsGetCurrentThread() != W32kUmfdHostThread)
        Result = -1;
    else if (Header.Code == W32kUmfdIdle)
        Result = W32kUmfdCurrent == NULL ? 0 : -1;
    else
        Result = W32kUmfdTakeReply(InputSize, Input, &Header);
    if (Result < 0)
        return Result;
    ASSERT(PsGetCurrentThread() == W32kUmfdHostThread);
    ASSERT(W32kUmfdCurrent == NULL);

    for (;;)
    {
        KeAcquireGuardedMutex(&W32kUmfdLock);
        Next = IsListEmpty(&W32kUmfdQueue) ? NULL :
               CONTAINING_RECORD(RemoveHeadList(&W32kUmfdQueue), W32K_UMFD_PENDING, Entry);
        KeReleaseGuardedMutex(&W32kUmfdLock);
        if (Next != NULL)
        {
            if (Next->Request->DataSize <= (ULONG)OutputSize - sizeof(W32K_UMFD_REQUEST))
                break;
            W32kUmfdComplete(Next, STATUS_BUFFER_TOO_SMALL);
            continue;
        }
        Status = KeWaitForSingleObject(&W32kUmfdWork, UserRequest, UserMode, TRUE, NULL);
        if (Status != STATUS_SUCCESS)
            return 0;
    }
    W32kUmfdCurrent = Next;
    _SEH2_TRY
    {
        RtlCopyMemory(Output, Next->Request, sizeof(W32K_UMFD_REQUEST) + Next->Request->DataSize);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kUmfdCurrent = NULL;
        W32kUmfdComplete(Next, _SEH2_GetExceptionCode());
        _SEH2_YIELD(return -1);
    }
    _SEH2_END;
    return (INT)(sizeof(W32K_UMFD_REQUEST) + Next->Request->DataSize);
}

static
VOID
W32kUmfdCopyName(
    _Out_writes_(W32K_UMFD_NAME_CHARS) WCHAR *Destination,
    _In_opt_ const char *Name)
{
    if (Name == NULL)
        Destination[0] = 0;
    else
        lstrcpynW(Destination, (const WCHAR *)Name, W32K_UMFD_NAME_CHARS);
}

static
VOID
W32kUmfdCaptureFont(
    _In_ const struct gdi_font *Font,
    _Out_ PW32K_UMFD_FONT_STATE State)
{
    RtlZeroMemory(State, sizeof(*State));
    State->Id = (ULONG)(ULONG_PTR)Font->private;
    State->MemoryId = Font->file[0] == 0 ? (ULONG)(ULONG_PTR)Font->data_ptr : 0;
    State->Charset = Font->charset;
    State->Codepage = Font->codepage;
    State->Fs = Font->fs;
    State->Lf = Font->lf;
    State->Matrix[0] = Font->matrix.eM11;
    State->Matrix[1] = Font->matrix.eM12;
    State->Matrix[2] = Font->matrix.eM21;
    State->Matrix[3] = Font->matrix.eM22;
    State->FaceIndex = Font->face_index;
    State->ScaleY = Font->scale_y;
    State->AveWidth = Font->aveWidth;
    State->Ppem = Font->ppem;
    State->YMax = Font->yMax;
    State->YMin = Font->yMin;
    State->NtmFlags = Font->ntmFlags;
    State->NtmAvgWidth = Font->ntmAvgWidth;
    State->AaFlags = Font->aa_flags;
    State->TtcItemOffset = Font->ttc_item_offset;
    State->Bits = (Font->can_use_bitmap ? W32K_UMFD_FONT_CAN_USE_BITMAP : 0) |
                  (Font->fake_italic ? W32K_UMFD_FONT_FAKE_ITALIC : 0) |
                  (Font->fake_bold ? W32K_UMFD_FONT_FAKE_BOLD : 0) |
                  (Font->scalable ? W32K_UMFD_FONT_SCALABLE : 0) |
                  (Font->use_logfont_name ? W32K_UMFD_FONT_USE_LOGFONT_NAME : 0);
    State->WriteTime = Font->writetime;
    State->Otm = Font->otm;
    State->Otm.otmpFamilyName = NULL;
    State->Otm.otmpStyleName = NULL;
    State->Otm.otmpFaceName = NULL;
    State->Otm.otmpFullName = NULL;
    W32kUmfdCopyName(State->FamilyName, Font->otm.otmpFamilyName);
    W32kUmfdCopyName(State->StyleName, Font->otm.otmpStyleName);
    W32kUmfdCopyName(State->FaceName, Font->otm.otmpFaceName);
    W32kUmfdCopyName(State->FullName, Font->otm.otmpFullName);
    lstrcpynW(State->File, Font->file, W32K_UMFD_PATH_CHARS);
}

static
VOID
W32kUmfdApplyName(
    _Inout_ char **Slot,
    _In_ const WCHAR *Value)
{
    WCHAR Current[W32K_UMFD_NAME_CHARS];

    W32kUmfdCopyName(Current, *Slot);
    if (wcscmp(Current, Value) == 0)
        return;
    W32kFontFree(*Slot);
    *Slot = Value[0] != 0 ? (char *)W32kFontWcsdup(Value) : NULL;
}

static
VOID
W32kUmfdApplyFont(
    _Inout_ struct gdi_font *Font,
    _In_ const W32K_UMFD_FONT_STATE *State)
{
    char *Family = Font->otm.otmpFamilyName;
    char *Style = Font->otm.otmpStyleName;
    char *Face = Font->otm.otmpFaceName;
    char *Full = Font->otm.otmpFullName;

    Font->charset = State->Charset;
    Font->codepage = State->Codepage;
    Font->fs = State->Fs;
    Font->lf = State->Lf;
    Font->matrix.eM11 = State->Matrix[0];
    Font->matrix.eM12 = State->Matrix[1];
    Font->matrix.eM21 = State->Matrix[2];
    Font->matrix.eM22 = State->Matrix[3];
    Font->face_index = State->FaceIndex;
    Font->scale_y = State->ScaleY;
    Font->aveWidth = State->AveWidth;
    Font->ppem = State->Ppem;
    Font->yMax = State->YMax;
    Font->yMin = State->YMin;
    Font->ntmFlags = State->NtmFlags;
    Font->ntmAvgWidth = State->NtmAvgWidth;
    Font->aa_flags = State->AaFlags;
    Font->ttc_item_offset = State->TtcItemOffset;
    Font->can_use_bitmap = !!(State->Bits & W32K_UMFD_FONT_CAN_USE_BITMAP);
    Font->fake_italic = !!(State->Bits & W32K_UMFD_FONT_FAKE_ITALIC);
    Font->fake_bold = !!(State->Bits & W32K_UMFD_FONT_FAKE_BOLD);
    Font->scalable = !!(State->Bits & W32K_UMFD_FONT_SCALABLE);
    Font->use_logfont_name = !!(State->Bits & W32K_UMFD_FONT_USE_LOGFONT_NAME);
    Font->otm = State->Otm;
    Font->otm.otmpFamilyName = Family;
    Font->otm.otmpStyleName = Style;
    Font->otm.otmpFaceName = Face;
    Font->otm.otmpFullName = Full;
    W32kUmfdApplyName(&Font->otm.otmpFamilyName, State->FamilyName);
    W32kUmfdApplyName(&Font->otm.otmpStyleName, State->StyleName);
    W32kUmfdApplyName(&Font->otm.otmpFaceName, State->FaceName);
    W32kUmfdApplyName(&Font->otm.otmpFullName, State->FullName);
}

static
PW32K_UMFD_REQUEST
W32kUmfdNewSizedRequest(
    _In_ W32K_UMFD_CODE Code,
    _In_opt_ struct gdi_font *Font,
    _In_ ULONG DataSize)
{
    PW32K_UMFD_REQUEST Request;

    ASSERT(DataSize <= W32K_UMFD_MAX_DATA);
    Request = ExAllocatePoolZero(PagedPool, sizeof(*Request) + DataSize, W32K_UMFD_TAG);
    if (Request == NULL)
        return NULL;
    Request->Code = Code;
    Request->DataSize = DataSize;
    if (Font != NULL)
    {
        Request->HasFont = TRUE;
        W32kUmfdCaptureFont(Font, &Request->Font);
        if (Font->base_font != NULL)
        {
            ASSERT(Font->base_font->private != NULL);
            Request->HasBase = TRUE;
            W32kUmfdCaptureFont(Font->base_font, &Request->Base);
        }
    }
    return Request;
}

static
PW32K_UMFD_REQUEST
W32kUmfdNewRequest(
    _In_ W32K_UMFD_CODE Code,
    _In_opt_ struct gdi_font *Font)
{
    return W32kUmfdNewSizedRequest(Code, Font, 0);
}

static
VOID
W32kUmfdFreeRequest(
    _In_opt_ PW32K_UMFD_REQUEST Request)
{
    if (Request != NULL)
        ExFreePoolWithTag(Request, W32K_UMFD_TAG);
}

static
PW32K_UMFD_REPLY
W32kUmfdFontCall(
    _In_ PW32K_UMFD_REQUEST Request,
    _Inout_opt_ struct gdi_font *Font,
    _In_ ULONG DataRoom,
    _In_ BOOLEAN UpdatesFont)
{
    PW32K_UMFD_REPLY Reply;
    NTSTATUS Status;

    Status = W32kUmfdCall(Request, &Reply, DataRoom);
    if (!NT_SUCCESS(Status))
        return NULL;
    if (Font != NULL && UpdatesFont)
    {
        if (Reply->HasFont && RtlCompareMemory(&Reply->Font, &Request->Font, sizeof(Reply->Font)) != sizeof(Reply->Font))
            W32kUmfdApplyFont(Font, &Reply->Font);
        if (Reply->HasBase && Font->base_font != NULL &&
            RtlCompareMemory(&Reply->Base, &Request->Base, sizeof(Reply->Base)) != sizeof(Reply->Base))
            W32kUmfdApplyFont(Font->base_font, &Reply->Base);
    }
    return Reply;
}

static void umfd_load_fonts(void)
{
}

static BOOL umfd_enum_family_fallbacks(UINT pitch_and_family, int index, WCHAR buffer[LF_FACESIZE])
{
    PW32K_UMFD_REQUEST Request = W32kUmfdNewRequest(W32kUmfdEnumFamilyFallbacks, NULL);
    PW32K_UMFD_REPLY Reply;
    BOOL Result = FALSE;

    if (Request == NULL)
        return FALSE;
    Request->Arg[0] = pitch_and_family;
    Request->Arg[1] = index;
    Reply = W32kUmfdFontCall(Request, NULL, 0, FALSE);
    if (Reply != NULL && Reply->Result)
    {
        lstrcpynW(buffer, Reply->Name, LF_FACESIZE);
        Result = TRUE;
    }
    W32kUmfdFreeReply(Reply);
    W32kUmfdFreeRequest(Request);
    return Result;
}

static INT umfd_add_font(const WCHAR *file, UINT flags)
{
    PW32K_UMFD_REQUEST Request = W32kUmfdNewRequest(W32kUmfdAddFont, NULL);
    PW32K_UMFD_REPLY Reply;
    PW32K_UMFD_FACE Face;
    ULONG Index;
    INT Added = 0;

    if (Request == NULL)
        return 0;
    if (wcslen(file) >= W32K_UMFD_PATH_CHARS)
    {
        ERR("font path too long: %s\n", debugstr_w(file));
        W32kUmfdFreeRequest(Request);
        return 0;
    }
    lstrcpynW(Request->File, file, W32K_UMFD_PATH_CHARS);
    Request->Arg[0] = flags;
    Reply = W32kUmfdFontCall(Request, NULL, W32K_UMFD_MAX_FACES * sizeof(W32K_UMFD_FACE), FALSE);
    if (Reply != NULL && Reply->FaceCount <= W32K_UMFD_MAX_FACES &&
        Reply->DataSize == Reply->FaceCount * sizeof(W32K_UMFD_FACE))
    {
        Face = (PW32K_UMFD_FACE)W32K_UMFD_REPLY_DATA(Reply);
        for (Index = 0; Index < Reply->FaceCount; Index++, Face++)
        {
            struct bitmap_font_size Size;

            Face->FamilyName[W32K_UMFD_NAME_CHARS - 1] = 0;
            Face->SecondName[W32K_UMFD_NAME_CHARS - 1] = 0;
            Face->StyleName[W32K_UMFD_NAME_CHARS - 1] = 0;
            Face->FullName[W32K_UMFD_NAME_CHARS - 1] = 0;
            if (Face->HasBitmapSize)
            {
                Size.width = Face->BitmapSize[0];
                Size.height = Face->BitmapSize[1];
                Size.size = Face->BitmapSize[2];
                Size.x_ppem = Face->BitmapSize[3];
                Size.y_ppem = Face->BitmapSize[4];
                Size.internal_leading = Face->BitmapSize[5];
            }
            Added += add_gdi_face(Face->FamilyName, Face->SecondName[0] ? Face->SecondName : NULL,
                                  Face->StyleName, Face->FullName, file, NULL, 0, Face->Index, Face->Fs,
                                  Face->NtmFlags, Face->Weight, Face->Version, Face->Flags,
                                  Face->HasBitmapSize ? &Size : NULL);
        }
    }
    W32kUmfdFreeReply(Reply);
    W32kUmfdFreeRequest(Request);
    return Added;
}

static
PW32K_MEMORY_FONT
W32kFindMemoryFont(
    _In_ ULONG MemoryId)
{
    PW32K_MEMORY_FONT Font;
    PLIST_ENTRY Entry;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&font_lock));

    for (Entry = W32kMemoryFonts.Flink; Entry != &W32kMemoryFonts; Entry = Entry->Flink)
    {
        Font = CONTAINING_RECORD(Entry, W32K_MEMORY_FONT, Link);
        if (Font->Id == MemoryId)
            return Font;
    }
    return NULL;
}

BOOLEAN
W32kMemoryFontOwned(
    _In_ ULONG MemoryId)
{
    PW32K_MEMORY_FONT Font;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&font_lock));

    Font = W32kFindMemoryFont(MemoryId);
    return Font != NULL && Font->ProcessId == PsGetCurrentProcessId();
}

ULONG
W32kProcessMemoryFont(
    _In_ HANDLE ProcessId)
{
    PW32K_MEMORY_FONT Font;
    PLIST_ENTRY Entry;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&font_lock));

    for (Entry = W32kMemoryFonts.Flink; Entry != &W32kMemoryFonts; Entry = Entry->Flink)
    {
        Font = CONTAINING_RECORD(Entry, W32K_MEMORY_FONT, Link);
        if (Font->ProcessId == ProcessId)
            return Font->Id;
    }
    return 0;
}

VOID
W32kUmfdRemoveMemoryFont(
    _In_ ULONG MemoryId)
{
    PW32K_UMFD_REQUEST Request;
    PW32K_UMFD_REPLY Reply;
    PW32K_MEMORY_FONT Font;

    ASSERT(MemoryId != 0);
    ASSERT(ExIsResourceAcquiredExclusiveLite(&font_lock));

    Font = W32kFindMemoryFont(MemoryId);
    if (Font != NULL)
    {
        RemoveEntryList(&Font->Link);
        ExFreePoolWithTag(Font, W32K_UMFD_TAG);
    }
    Request = W32kUmfdNewRequest(W32kUmfdRemoveMemFont, NULL);
    if (Request == NULL)
        return;
    Request->Arg[0] = MemoryId;
    Reply = W32kUmfdFontCall(Request, NULL, 0, FALSE);
    W32kUmfdFreeReply(Reply);
    W32kUmfdFreeRequest(Request);
}

INT
W32kUmfdAddMemoryFont(
    _In_reads_bytes_(Size) const VOID *Data,
    _In_ SIZE_T Size,
    _In_ UINT Flags,
    _Out_ PULONG MemoryId)
{
    PW32K_UMFD_REQUEST Request;
    PW32K_UMFD_REPLY Reply;
    PW32K_UMFD_FACE Face;
    PW32K_MEMORY_FONT Font;
    ULONG Index, Id = 0;
    INT Added = 0;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&font_lock));
    *MemoryId = 0;
    if (Size == 0 || Size > W32K_UMFD_MAX_DATA)
        return 0;
    Font = ExAllocatePoolZero(PagedPool, sizeof(*Font), W32K_UMFD_TAG);
    if (Font == NULL)
        return 0;
    Request = W32kUmfdNewSizedRequest(W32kUmfdAddMemFont, NULL, (ULONG)Size);
    if (Request == NULL)
    {
        ExFreePoolWithTag(Font, W32K_UMFD_TAG);
        return 0;
    }
    RtlCopyMemory(W32K_UMFD_REQUEST_DATA(Request), Data, Size);
    Request->Arg[0] = Flags;
    Reply = W32kUmfdFontCall(Request, NULL, W32K_UMFD_MAX_FACES * sizeof(W32K_UMFD_FACE), FALSE);
    if (Reply != NULL && Reply->Arg[0] != 0 && Reply->FaceCount <= W32K_UMFD_MAX_FACES &&
        Reply->DataSize == Reply->FaceCount * sizeof(W32K_UMFD_FACE))
    {
        Id = Reply->Arg[0];
        ASSERT(W32kFindMemoryFont(Id) == NULL);
        Font->Id = Id;
        Font->ProcessId = PsGetCurrentProcessId();
        InsertTailList(&W32kMemoryFonts, &Font->Link);
        Font = NULL;
        Face = (PW32K_UMFD_FACE)W32K_UMFD_REPLY_DATA(Reply);
        for (Index = 0; Index < Reply->FaceCount; Index++, Face++)
        {
            struct bitmap_font_size BitmapSize;

            Face->FamilyName[W32K_UMFD_NAME_CHARS - 1] = 0;
            Face->SecondName[W32K_UMFD_NAME_CHARS - 1] = 0;
            Face->StyleName[W32K_UMFD_NAME_CHARS - 1] = 0;
            Face->FullName[W32K_UMFD_NAME_CHARS - 1] = 0;
            if (Face->HasBitmapSize)
            {
                BitmapSize.width = Face->BitmapSize[0];
                BitmapSize.height = Face->BitmapSize[1];
                BitmapSize.size = Face->BitmapSize[2];
                BitmapSize.x_ppem = Face->BitmapSize[3];
                BitmapSize.y_ppem = Face->BitmapSize[4];
                BitmapSize.internal_leading = Face->BitmapSize[5];
            }
            Added += add_gdi_face(Face->FamilyName, Face->SecondName[0] ? Face->SecondName : NULL,
                                  Face->StyleName, Face->FullName, NULL, (void *)(ULONG_PTR)Id, Size, Face->Index,
                                  Face->Fs, Face->NtmFlags, Face->Weight, Face->Version, Face->Flags,
                                  Face->HasBitmapSize ? &BitmapSize : NULL);
        }
    }
    W32kUmfdFreeReply(Reply);
    W32kUmfdFreeRequest(Request);
    if (Font != NULL)
        ExFreePoolWithTag(Font, W32K_UMFD_TAG);
    if (Added == 0 && Id != 0)
        W32kUmfdRemoveMemoryFont(Id);
    else
        *MemoryId = Id;
    return Added;
}

static INT umfd_add_mem_font(void *ptr, SIZE_T size, UINT flags)
{
    ULONG MemoryId;

    return W32kUmfdAddMemoryFont(ptr, size, flags, &MemoryId);
}

static BOOL umfd_load_font(struct gdi_font *font)
{
    PW32K_UMFD_REQUEST Request = W32kUmfdNewRequest(W32kUmfdLoadFont, font);
    PW32K_UMFD_REPLY Reply;
    BOOL Result = FALSE;

    ASSERT(font->private == NULL);
    if (Request == NULL)
        return FALSE;
    Request->Font.Id = 0;
    Reply = W32kUmfdFontCall(Request, font, 0, TRUE);
    if (Reply != NULL && Reply->Result && Reply->HasFont && Reply->Font.Id != 0)
    {
        font->private = (void *)(ULONG_PTR)Reply->Font.Id;
        Result = TRUE;
    }
    W32kUmfdFreeReply(Reply);
    W32kUmfdFreeRequest(Request);
    return Result;
}

static UINT umfd_get_font_data(struct gdi_font *font, UINT table, UINT offset, void *buf, UINT count)
{
    PW32K_UMFD_REQUEST Request = W32kUmfdNewRequest(W32kUmfdGetFontData, font);
    PW32K_UMFD_REPLY Reply;
    UINT Room = buf != NULL ? min(count, W32K_UMFD_MAX_DATA) : 0;
    UINT Result = GDI_ERROR;

    if (Request == NULL)
        return GDI_ERROR;
    if (buf != NULL && count > W32K_UMFD_MAX_DATA)
        ERR("font data read of %u bytes cut to %u\n", count, W32K_UMFD_MAX_DATA);
    Request->Arg[0] = table;
    Request->Arg[1] = offset;
    Request->Arg[2] = Room;
    Request->Arg[3] = buf != NULL;
    Reply = W32kUmfdFontCall(Request, font, Room, FALSE);
    if (Reply != NULL)
    {
        Result = Reply->Result;
        if (buf != NULL && Reply->DataSize != 0)
            RtlCopyMemory(buf, W32K_UMFD_REPLY_DATA(Reply), Reply->DataSize);
    }
    W32kUmfdFreeReply(Reply);
    W32kUmfdFreeRequest(Request);
    return Result;
}

static UINT umfd_get_aa_flags(struct gdi_font *font, UINT aa_flags, BOOL antialias_fakes)
{
    PW32K_UMFD_REQUEST Request;
    PW32K_UMFD_REPLY Reply;
    UINT Result = aa_flags;

    if (W32kGlyphCacheFindSmoothing(font, aa_flags, antialias_fakes, &Result))
        return Result;
    Request = W32kUmfdNewRequest(W32kUmfdGetAaFlags, font);
    if (Request == NULL)
        return aa_flags;
    Request->Arg[0] = aa_flags;
    Request->Arg[1] = antialias_fakes;
    Reply = W32kUmfdFontCall(Request, font, 0, FALSE);
    if (Reply != NULL)
    {
        Result = Reply->Result;
        W32kGlyphCacheAddSmoothing(font, aa_flags, antialias_fakes, Result);
    }
    W32kUmfdFreeReply(Reply);
    W32kUmfdFreeRequest(Request);
    return Result;
}

/* Asks for the glyphs and the widths of several characters at once; those the host does not answer stay unanswered */
BOOLEAN
W32kUmfdGetCharMetricsOf(
    _Inout_ struct gdi_font *Font,
    _Inout_updates_(Count) PW32K_UMFD_CHAR Chars,
    _In_ ULONG Count)
{
    PW32K_UMFD_REQUEST Request;
    PW32K_UMFD_REPLY Reply;
    ULONG Size = Count * sizeof(*Chars);
    ULONG Index;
    BOOLEAN Answered;

    ASSERT(Count != 0);
    ASSERT(Count <= W32K_UMFD_MAX_CHARS);
    Request = W32kUmfdNewSizedRequest(W32kUmfdGetCharMetrics, Font, Size);
    if (Request == NULL)
        return FALSE;
    Request->Arg[0] = Count;
    RtlCopyMemory(W32K_UMFD_REQUEST_DATA(Request), Chars, Size);
    Reply = W32kUmfdFontCall(Request, Font, Size, TRUE);
    Answered = Reply != NULL && Reply->Result == Count && Reply->DataSize == Size;
    if (Answered)
    {
        for (Index = 0; Index < Count; Index++)
        {
            PW32K_UMFD_CHAR Char = &((PW32K_UMFD_CHAR)W32K_UMFD_REPLY_DATA(Reply))[Index];

            if (Char->Code != Chars[Index].Code)
            {
                Answered = FALSE;
                break;
            }
            W32kGlyphCacheAddIndex(Font, Char->Code, TRUE, Char->Found, Char->Glyph);
        }
    }
    if (Answered)
        RtlCopyMemory(Chars, W32K_UMFD_REPLY_DATA(Reply), Size);
    W32kUmfdFreeReply(Reply);
    W32kUmfdFreeRequest(Request);
    return Answered;
}

/* Asks for the glyphs of several characters at once; those the host does not answer stay unanswered */
BOOLEAN
W32kUmfdGetGlyphIndicesOf(
    _Inout_ struct gdi_font *Font,
    _Inout_updates_(Count) PW32K_UMFD_INDEX Chars,
    _In_ ULONG Count)
{
    PW32K_UMFD_REQUEST Request;
    PW32K_UMFD_REPLY Reply;
    PW32K_UMFD_INDEX Char;
    ULONG Size = Count * sizeof(*Chars);
    ULONG Index;
    BOOLEAN Answered;

    ASSERT(Count != 0);
    ASSERT(Count <= W32K_UMFD_MAX_INDICES);
    Request = W32kUmfdNewSizedRequest(W32kUmfdGetGlyphIndices, Font, Size);
    if (Request == NULL)
        return FALSE;
    Request->Arg[0] = Count;
    RtlCopyMemory(W32K_UMFD_REQUEST_DATA(Request), Chars, Size);
    Reply = W32kUmfdFontCall(Request, Font, Size, TRUE);
    Answered = Reply != NULL && Reply->Result == Count && Reply->DataSize == Size;
    for (Index = 0; Answered && Index < Count; Index++)
    {
        Char = &((PW32K_UMFD_INDEX)W32K_UMFD_REPLY_DATA(Reply))[Index];
        Answered = Char->Code == Chars[Index].Code;
        if (Answered)
            W32kGlyphCacheAddIndex(Font, Char->Code, TRUE, Char->Found, Char->Glyph);
    }
    if (Answered)
        RtlCopyMemory(Chars, W32K_UMFD_REPLY_DATA(Reply), Size);
    W32kUmfdFreeReply(Reply);
    W32kUmfdFreeRequest(Request);
    return Answered;
}

static BOOL umfd_get_glyph_index(struct gdi_font *font, UINT *glyph, BOOL use_encoding)
{
    PW32K_UMFD_REQUEST Request;
    PW32K_UMFD_REPLY Reply;
    UINT Code = *glyph;
    BOOL Result = FALSE;

    if (W32kGlyphCacheFindIndex(font, glyph, use_encoding, &Result))
        return Result;
    Request = W32kUmfdNewRequest(W32kUmfdGetGlyphIndex, font);
    if (Request == NULL)
        return FALSE;
    Request->Arg[0] = *glyph;
    Request->Arg[1] = use_encoding;
    Reply = W32kUmfdFontCall(Request, font, 0, FALSE);
    if (Reply != NULL)
    {
        Result = Reply->Result;
        *glyph = Reply->Arg[0];
        W32kGlyphCacheAddIndex(font, Code, use_encoding, Result, *glyph);
    }
    W32kUmfdFreeReply(Reply);
    W32kUmfdFreeRequest(Request);
    return Result;
}

static UINT umfd_get_default_glyph(struct gdi_font *font)
{
    PW32K_UMFD_REQUEST Request = W32kUmfdNewRequest(W32kUmfdGetDefaultGlyph, font);
    PW32K_UMFD_REPLY Reply;
    UINT Result = 0;

    if (Request == NULL)
        return 0;
    Reply = W32kUmfdFontCall(Request, font, 0, FALSE);
    if (Reply != NULL)
        Result = Reply->Result;
    W32kUmfdFreeReply(Reply);
    W32kUmfdFreeRequest(Request);
    return Result;
}

static UINT umfd_get_glyph_outline(struct gdi_font *font, UINT glyph, UINT format, GLYPHMETRICS *gm, ABC *abc,
                                   UINT buflen, void *buf, const MAT2 *mat, BOOL tategaki)
{
    const W32K_GLYPH_KEY Key = { glyph, format, tategaki != FALSE };
    BOOLEAN Cached = mat == NULL && W32kGlyphCacheTakesFormat(format);
    PW32K_UMFD_REQUEST Request;
    PW32K_UMFD_REPLY Reply;
    UINT Room = buf != NULL ? min(buflen, W32K_UMFD_MAX_DATA) : 0;
    UINT AskedRoom = Cached ? max(Room, W32K_UMFD_GLYPH_ROOM) : Room;
    UINT Result = GDI_ERROR;

    if (Cached && W32kGlyphCacheFind(font, &Key, gm, abc, Room, buf, &Result))
        return Result;
    Request = W32kUmfdNewRequest(W32kUmfdGetGlyphOutline, font);
    if (Request == NULL)
        return GDI_ERROR;
    Request->Arg[0] = glyph;
    Request->Arg[1] = format;
    Request->Arg[2] = AskedRoom;
    Request->Arg[3] = tategaki;
    Request->Arg[4] = AskedRoom != 0;
    if (mat != NULL)
    {
        Request->HasTransform = TRUE;
        Request->Transform = *mat;
    }
    Reply = W32kUmfdFontCall(Request, font, AskedRoom, TRUE);
    if (Reply != NULL && Reply->Result == GDI_ERROR && Cached)
    {
        /* An empty glyph and one that does not fit both fail; asked without a buffer the host tells its size */
        W32kUmfdFreeReply(Reply);
        Request->Arg[2] = 0;
        Request->Arg[4] = FALSE;
        Reply = W32kUmfdFontCall(Request, font, 0, TRUE);
    }
    if (Reply != NULL)
    {
        Result = Reply->Result;
        if (gm != NULL)
            *gm = Reply->GlyphMetrics;
        if (abc != NULL)
            *abc = Reply->Abc;
        if (Cached && Result != GDI_ERROR && Result == Reply->DataSize)
            W32kGlyphCacheAdd(font, &Key, &Reply->GlyphMetrics, &Reply->Abc, Result, W32K_UMFD_REPLY_DATA(Reply));
        if (Room != 0 && (Reply->DataSize > Room || (Cached && Reply->DataSize == 0)))
            Result = GDI_ERROR;
        else if (Room != 0 && Reply->DataSize != 0)
            RtlCopyMemory(buf, W32K_UMFD_REPLY_DATA(Reply), Reply->DataSize);
    }
    W32kUmfdFreeReply(Reply);
    W32kUmfdFreeRequest(Request);
    return Result;
}

static UINT umfd_get_unicode_ranges(struct gdi_font *font, GLYPHSET *gs)
{
    PW32K_UMFD_REQUEST Request = W32kUmfdNewRequest(W32kUmfdGetUnicodeRanges, font);
    PW32K_UMFD_REPLY Reply;
    UINT Result = 0;
    UINT Room;

    if (Request == NULL)
        return 0;
    Reply = W32kUmfdFontCall(Request, font, 0, FALSE);
    if (Reply != NULL)
        Result = Reply->Result;
    W32kUmfdFreeReply(Reply);
    if (gs != NULL && Result != 0)
    {
        Room = FIELD_OFFSET(GLYPHSET, ranges[Result]);
        Request->Arg[0] = TRUE;
        Reply = Room <= W32K_UMFD_MAX_DATA ? W32kUmfdFontCall(Request, font, Room, FALSE) : NULL;
        if (Reply != NULL && Reply->DataSize == Room && Reply->Result == Result)
            RtlCopyMemory(gs, W32K_UMFD_REPLY_DATA(Reply), Room);
        else
            Result = 0;
        W32kUmfdFreeReply(Reply);
    }
    W32kUmfdFreeRequest(Request);
    return Result;
}

static BOOL umfd_get_char_width_info(struct gdi_font *font, struct char_width_info *info)
{
    PW32K_UMFD_REQUEST Request = W32kUmfdNewRequest(W32kUmfdGetCharWidthInfo, font);
    PW32K_UMFD_REPLY Reply;
    BOOL Result = FALSE;

    if (Request == NULL)
        return FALSE;
    Reply = W32kUmfdFontCall(Request, font, 0, FALSE);
    if (Reply != NULL && Reply->Result)
    {
        info->lsb = Reply->CharWidthInfo[0];
        info->rsb = Reply->CharWidthInfo[1];
        info->unk = Reply->CharWidthInfo[2];
        Result = TRUE;
    }
    W32kUmfdFreeReply(Reply);
    W32kUmfdFreeRequest(Request);
    return Result;
}

static BOOL umfd_set_text_metrics(struct gdi_font *font, W32K_UMFD_CODE Code)
{
    PW32K_UMFD_REQUEST Request;
    PW32K_UMFD_REPLY Reply;
    BOOL Result = FALSE;

    if (font->otm.otmSize != 0)
        return TRUE;
    Request = W32kUmfdNewRequest(Code, font);
    if (Request == NULL)
        return FALSE;
    Reply = W32kUmfdFontCall(Request, font, 0, TRUE);
    if (Reply != NULL)
        Result = Reply->Result;
    W32kUmfdFreeReply(Reply);
    W32kUmfdFreeRequest(Request);
    return Result;
}

static BOOL umfd_set_outline_text_metrics(struct gdi_font *font)
{
    return umfd_set_text_metrics(font, W32kUmfdSetOutlineTextMetrics);
}

static BOOL umfd_set_bitmap_text_metrics(struct gdi_font *font)
{
    return umfd_set_text_metrics(font, W32kUmfdSetBitmapTextMetrics);
}

static UINT umfd_get_kerning_pairs(struct gdi_font *font, KERNINGPAIR **pairs)
{
    PW32K_UMFD_REQUEST Request = W32kUmfdNewRequest(W32kUmfdGetKerningPairs, font);
    PW32K_UMFD_REPLY Reply;
    UINT Count = 0;
    UINT Room;

    *pairs = NULL;
    if (Request == NULL)
        return 0;
    Reply = W32kUmfdFontCall(Request, font, 0, FALSE);
    if (Reply != NULL)
        Count = Reply->Result;
    W32kUmfdFreeReply(Reply);
    if (Count != 0)
    {
        Room = Count * sizeof(KERNINGPAIR);
        Request->Arg[0] = Count;
        Reply = Room <= W32K_UMFD_MAX_DATA ? W32kUmfdFontCall(Request, font, Room, FALSE) : NULL;
        if (Reply != NULL && Reply->Result == Count && Reply->DataSize == Room && (*pairs = W32kFontAlloc(Room, FALSE)) != NULL)
            RtlCopyMemory(*pairs, W32K_UMFD_REPLY_DATA(Reply), Room);
        else
            Count = 0;
        W32kUmfdFreeReply(Reply);
    }
    W32kUmfdFreeRequest(Request);
    return Count;
}

static void umfd_destroy_font(struct gdi_font *font)
{
    PW32K_UMFD_REQUEST Request = W32kUmfdNewRequest(W32kUmfdDestroyFont, NULL);
    PW32K_UMFD_REPLY Reply;

    ASSERT(font->private != NULL);
    W32kGlyphCacheFree(font);
    if (Request == NULL)
        return;
    Request->HasFont = FALSE;
    Request->Font.Id = (ULONG)(ULONG_PTR)font->private;
    Reply = W32kUmfdFontCall(Request, NULL, 0, FALSE);
    W32kUmfdFreeReply(Reply);
    W32kUmfdFreeRequest(Request);
    font->private = NULL;
}

const struct font_backend_funcs W32kUmfdBackend =
{
    umfd_load_fonts,
    umfd_enum_family_fallbacks,
    umfd_add_font,
    umfd_add_mem_font,
    umfd_load_font,
    umfd_get_font_data,
    umfd_get_aa_flags,
    umfd_get_glyph_index,
    umfd_get_default_glyph,
    umfd_get_glyph_outline,
    umfd_get_unicode_ranges,
    umfd_get_char_width_info,
    umfd_set_outline_text_metrics,
    umfd_set_bitmap_text_metrics,
    umfd_get_kerning_pairs,
    umfd_destroy_font,
};
