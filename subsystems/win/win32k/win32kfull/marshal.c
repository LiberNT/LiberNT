/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The data of pointer messages sent to a window of another process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include <dbt.h>

#define W32K_MAX_MARSHAL_CHARS (MAXULONG / sizeof(WCHAR) - 1)

C_ASSERT(sizeof(CREATESTRUCTA) == sizeof(CREATESTRUCTW));
C_ASSERT(sizeof(MDICREATESTRUCTA) == sizeof(MDICREATESTRUCTW));

typedef struct _W32K_USER_STRING
{
    PVOID Raw;
    ULONG Length;
    BOOLEAN Ansi;
    SIZE_T WideBytes;
} W32K_USER_STRING, *PW32K_USER_STRING;

static
NTSTATUS
W32kAllocateCopy(
    _In_ SIZE_T Size,
    _Outptr_ PVOID *Copy)
{
    *Copy = ExAllocatePoolZero(PagedPool, max(Size, sizeof(ULONG_PTR)), W32K_TAG_MESSAGE);
    return (*Copy != NULL) ? STATUS_SUCCESS : STATUS_NO_MEMORY;
}

/* A new kernel buffer of Size bytes, of which the sender gives the first Read */
static
NTSTATUS
W32kCaptureStruct(
    _In_ LPARAM LParam,
    _In_ SIZE_T Read,
    _In_ SIZE_T Size,
    _Outptr_result_maybenull_ PVOID *Copy,
    _Out_ PSIZE_T CopySize)
{
    NTSTATUS Status;

    ASSERT(Read <= Size);
    ASSERT(Size != 0);

    Status = W32kAllocateCopy(Size, Copy);
    if (!NT_SUCCESS(Status))
    {
        *Copy = NULL;
        return Status;
    }
    _SEH2_TRY
    {
        ProbeForRead((PVOID)LParam, Read, 1);
        RtlCopyMemory(*Copy, (PVOID)LParam, Read);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(*Copy, W32K_TAG_MESSAGE);
        *Copy = NULL;
        return Status;
    }
    *CopySize = Size;
    return STATUS_SUCCESS;
}

static
VOID
W32kFreeUserString(
    _Inout_ PW32K_USER_STRING String)
{
    if (String->Raw != NULL)
        ExFreePoolWithTag(String->Raw, W32K_TAG_MESSAGE);
    String->Raw = NULL;
}

/* A string of the sender, kept as it was written until it is stored as the Unicode string the receiver gets */
static
NTSTATUS
W32kReadUserString(
    _In_opt_ const VOID *Source,
    _In_ BOOLEAN Ansi,
    _Out_ PW32K_USER_STRING String)
{
    SIZE_T Unit = Ansi ? sizeof(CHAR) : sizeof(WCHAR);
    ULONG_PTR Limit;
    ULONG WideBytes = 0;
    ULONG Length = 0;
    NTSTATUS Status = STATUS_SUCCESS;

    RtlZeroMemory(String, sizeof(*String));
    String->Ansi = Ansi;
    if (Source == NULL || IS_INTRESOURCE(Source))
        return STATUS_SUCCESS;

    _SEH2_TRY
    {
        ProbeForRead((PVOID)Source, Unit, 1);
        Limit = ((ULONG_PTR)MM_USER_PROBE_ADDRESS - (ULONG_PTR)Source) / Unit;
        ASSERT(Limit != 0);
        for (;;)
        {
            if (Length >= Limit)
                ExRaiseStatus(STATUS_ACCESS_VIOLATION);
            if (Ansi ? ((const volatile CHAR *)Source)[Length] == '\0' :
                       ((const volatile WCHAR *)Source)[Length] == UNICODE_NULL)
                break;
            if (Length == W32K_MAX_MARSHAL_CHARS)
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }
            Length++;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return Status;

    String->Raw = ExAllocatePoolWithTag(PagedPool, ((SIZE_T)Length + 1) * Unit, W32K_TAG_MESSAGE);
    if (String->Raw == NULL)
        return STATUS_NO_MEMORY;
    _SEH2_TRY
    {
        RtlCopyMemory(String->Raw, Source, (SIZE_T)Length * Unit);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kFreeUserString(String);
        return Status;
    }

    String->Length = Length;
    if (Ansi)
    {
        ((PCHAR)String->Raw)[Length] = '\0';
        Status = RtlMultiByteToUnicodeSize(&WideBytes, String->Raw, Length);
        if (!NT_SUCCESS(Status) || WideBytes > MAXULONG - sizeof(WCHAR))
        {
            W32kFreeUserString(String);
            return NT_SUCCESS(Status) ? STATUS_INVALID_PARAMETER : Status;
        }
        String->WideBytes = (SIZE_T)WideBytes + sizeof(WCHAR);
    }
    else
    {
        ((PWCHAR)String->Raw)[Length] = UNICODE_NULL;
        String->WideBytes = ((SIZE_T)Length + 1) * sizeof(WCHAR);
    }
    return STATUS_SUCCESS;
}

static
PUCHAR
W32kStoreUserString(
    _In_ const W32K_USER_STRING *String,
    _Out_writes_bytes_(String->WideBytes) PUCHAR Target)
{
    ULONG Written = 0;

    ASSERT(String->Raw != NULL);
    ASSERT(String->WideBytes >= sizeof(WCHAR));
    ASSERT(((ULONG_PTR)Target & (sizeof(WCHAR) - 1)) == 0);

    if (String->Ansi)
    {
        RtlMultiByteToUnicodeN((PWCH)Target, (ULONG)(String->WideBytes - sizeof(WCHAR)), &Written, String->Raw,
                               String->Length);
        ASSERT(Written <= String->WideBytes - sizeof(WCHAR));
    }
    else
    {
        Written = String->Length * sizeof(WCHAR);
        RtlCopyMemory(Target, String->Raw, Written);
    }
    *(PWCHAR)(Target + Written) = UNICODE_NULL;
    return Target + String->WideBytes;
}

static
NTSTATUS
W32kCaptureStringMessage(
    _In_ LPARAM LParam,
    _In_ BOOLEAN Ansi,
    _Outptr_result_maybenull_ PVOID *Copy,
    _Out_ PSIZE_T CopySize)
{
    W32K_USER_STRING String;
    NTSTATUS Status;

    Status = W32kReadUserString((const VOID *)LParam, Ansi, &String);
    if (!NT_SUCCESS(Status) || String.Raw == NULL)
        return Status;
    Status = W32kAllocateCopy(String.WideBytes, Copy);
    if (NT_SUCCESS(Status))
    {
        W32kStoreUserString(&String, *Copy);
        *CopySize = String.WideBytes;
    }
    else
    {
        *Copy = NULL;
    }
    W32kFreeUserString(&String);
    return Status;
}

/* A creation structure of the sender with the strings it names after it */
static
NTSTATUS
W32kCaptureNamedStruct(
    _In_ LPARAM LParam,
    _In_ SIZE_T StructSize,
    _In_ SIZE_T FirstOffset,
    _In_ SIZE_T SecondOffset,
    _In_ BOOLEAN Ansi,
    _Outptr_result_maybenull_ PVOID *Copy,
    _Out_ PSIZE_T CopySize)
{
    W32K_USER_STRING First;
    W32K_USER_STRING Second;
    PUCHAR Target;
    PUCHAR Strings;
    PVOID Struct;
    SIZE_T Size;
    NTSTATUS Status;

    ASSERT(FirstOffset + sizeof(PVOID) <= StructSize);
    ASSERT(SecondOffset + sizeof(PVOID) <= StructSize);
    ASSERT((StructSize & (sizeof(WCHAR) - 1)) == 0);

    Status = W32kCaptureStruct(LParam, StructSize, StructSize, &Struct, &Size);
    if (!NT_SUCCESS(Status))
    {
        *Copy = NULL;
        return Status;
    }
    Status = W32kReadUserString(*(const VOID **)((PUCHAR)Struct + FirstOffset), Ansi, &First);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Struct, W32K_TAG_MESSAGE);
        *Copy = NULL;
        return Status;
    }
    Status = W32kReadUserString(*(const VOID **)((PUCHAR)Struct + SecondOffset), Ansi, &Second);
    if (!NT_SUCCESS(Status))
    {
        W32kFreeUserString(&First);
        ExFreePoolWithTag(Struct, W32K_TAG_MESSAGE);
        *Copy = NULL;
        return Status;
    }

    Size = StructSize + (First.Raw != NULL ? First.WideBytes : 0) + (Second.Raw != NULL ? Second.WideBytes : 0);
    Status = W32kAllocateCopy(Size, Copy);
    if (NT_SUCCESS(Status))
    {
        Target = *Copy;
        RtlCopyMemory(Target, Struct, StructSize);
        Strings = Target + StructSize;
        if (First.Raw != NULL)
        {
            *(PVOID *)(Target + FirstOffset) = Strings;
            Strings = W32kStoreUserString(&First, Strings);
        }
        if (Second.Raw != NULL)
        {
            *(PVOID *)(Target + SecondOffset) = Strings;
            Strings = W32kStoreUserString(&Second, Strings);
        }
        ASSERT(Strings == Target + Size);
        *CopySize = Size;
    }
    else
    {
        *Copy = NULL;
    }
    W32kFreeUserString(&Second);
    W32kFreeUserString(&First);
    ExFreePoolWithTag(Struct, W32K_TAG_MESSAGE);
    return Status;
}

static
NTSTATUS
W32kCaptureCalcSize(
    _In_ LPARAM LParam,
    _Outptr_result_maybenull_ PVOID *Copy,
    _Out_ PSIZE_T CopySize)
{
    NCCALCSIZE_PARAMS *Target;
    NTSTATUS Status;

    Status = W32kCaptureStruct(LParam, sizeof(NCCALCSIZE_PARAMS), sizeof(NCCALCSIZE_PARAMS) + sizeof(WINDOWPOS),
                               Copy, CopySize);
    if (!NT_SUCCESS(Status))
        return Status;
    Target = *Copy;
    _SEH2_TRY
    {
        ProbeForRead(Target->lppos, sizeof(WINDOWPOS), 1);
        *(WINDOWPOS *)(Target + 1) = *Target->lppos;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(*Copy, W32K_TAG_MESSAGE);
        *Copy = NULL;
        *CopySize = 0;
        return Status;
    }
    Target->lppos = (WINDOWPOS *)(Target + 1);
    return STATUS_SUCCESS;
}

/* Raises when a byte of the range cannot be read */
static
VOID
W32kTouchUserData(
    _In_ LPARAM Address,
    _In_ SIZE_T Size)
{
    const volatile UCHAR *Bytes = (const volatile UCHAR *)Address;
    SIZE_T Offset;

    PAGED_CODE();
    ASSERT(Size != 0);

    ProbeForRead((PVOID)Address, Size, 1);
    (VOID)Bytes[0];
    for (Offset = PAGE_SIZE - BYTE_OFFSET(Address); Offset < Size; Offset += PAGE_SIZE)
        (VOID)Bytes[Offset];
}

static
NTSTATUS
W32kCaptureCopyData(
    _In_ LPARAM LParam,
    _Outptr_result_maybenull_ PVOID *Copy,
    _Out_ PSIZE_T CopySize)
{
    COPYDATASTRUCT Data;
    COPYDATASTRUCT *Target;
    DWORD GivenSize;
    NTSTATUS Status = STATUS_SUCCESS;

    *Copy = NULL;
    _SEH2_TRY
    {
        ProbeForRead((PVOID)LParam, sizeof(Data), 1);
        Data = *(const COPYDATASTRUCT *)LParam;
        /* A size that is not there fails before anything is allocated for it */
        if (Data.lpData != NULL && Data.cbData != 0)
            W32kTouchUserData((LPARAM)Data.lpData, Data.cbData);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return Status;
    /* The receiver hears of the size also when there is no data */
    GivenSize = Data.cbData;
    if (Data.lpData == NULL)
        Data.cbData = 0;
    if ((SIZE_T)Data.cbData > MAXSIZE_T - sizeof(Data))
        return STATUS_ACCESS_VIOLATION;

    Status = W32kAllocateCopy(sizeof(Data) + Data.cbData, Copy);
    if (!NT_SUCCESS(Status))
    {
        *Copy = NULL;
        return Status;
    }
    Target = *Copy;
    *Target = Data;
    Target->cbData = GivenSize;
    _SEH2_TRY
    {
        if (Data.cbData != 0)
        {
            ProbeForRead(Data.lpData, Data.cbData, 1);
            RtlCopyMemory(Target + 1, Data.lpData, Data.cbData);
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(*Copy, W32K_TAG_MESSAGE);
        *Copy = NULL;
        return Status;
    }
    if (Data.lpData != NULL)
        Target->lpData = Target + 1;
    *CopySize = sizeof(Data) + Data.cbData;
    return STATUS_SUCCESS;
}

static
NTSTATUS
W32kCaptureDeviceChange(
    _In_ LPARAM LParam,
    _Outptr_result_maybenull_ PVOID *Copy,
    _Out_ PSIZE_T CopySize)
{
    DWORD Size = 0;
    NTSTATUS Status = STATUS_SUCCESS;

    *Copy = NULL;
    _SEH2_TRY
    {
        ProbeForRead((PVOID)LParam, sizeof(DEV_BROADCAST_HDR), 1);
        Size = ((const volatile DEV_BROADCAST_HDR *)LParam)->dbch_size;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return Status;
    if (Size < sizeof(DEV_BROADCAST_HDR))
        return STATUS_INVALID_PARAMETER;
    Status = W32kCaptureStruct(LParam, Size, Size, Copy, CopySize);
    if (NT_SUCCESS(Status))
        ((PDEV_BROADCAST_HDR)*Copy)->dbch_size = Size;
    return Status;
}

static
NTSTATUS
W32kCapturePowerSetting(
    _In_ LPARAM LParam,
    _Outptr_result_maybenull_ PVOID *Copy,
    _Out_ PSIZE_T CopySize)
{
    DWORD Length = 0;
    NTSTATUS Status = STATUS_SUCCESS;
    SIZE_T Size;

    *Copy = NULL;
    _SEH2_TRY
    {
        ProbeForRead((PVOID)LParam, FIELD_OFFSET(POWERBROADCAST_SETTING, Data), 1);
        Length = ((const volatile POWERBROADCAST_SETTING *)LParam)->DataLength;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return Status;
    if (Length > MAXUSHORT)
        return STATUS_INVALID_PARAMETER;
    Size = FIELD_OFFSET(POWERBROADCAST_SETTING, Data) + Length;
    Status = W32kCaptureStruct(LParam, Size, Size, Copy, CopySize);
    if (NT_SUCCESS(Status))
        ((POWERBROADCAST_SETTING *)*Copy)->DataLength = Length;
    return Status;
}

static
BOOLEAN
W32kComboHasStrings(
    _In_ PW32K_WINDOW Window)
{
    return !(Window->Style & (CBS_OWNERDRAWFIXED | CBS_OWNERDRAWVARIABLE)) || (Window->Style & CBS_HASSTRINGS);
}

static
BOOLEAN
W32kListHasStrings(
    _In_ PW32K_WINDOW Window)
{
    return !(Window->Style & (LBS_OWNERDRAWFIXED | LBS_OWNERDRAWVARIABLE)) || (Window->Style & LBS_HASSTRINGS);
}

/* The receiver says how long the item is; without strings the item data comes back instead */
static
NTSTATUS
W32kCaptureListText(
    _In_ PW32K_WINDOW Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ ULONG Flags,
    _In_ ULONG Timeout,
    _Outptr_result_maybenull_ PVOID *Copy,
    _Out_ PSIZE_T CopySize)
{
    PW32K_MESSAGE_DATA Data;
    BOOLEAN Strings;
    BOOLEAN Answered;
    LRESULT Length;
    SIZE_T Size = sizeof(ULONG_PTR);
    NTSTATUS Status;

    ASSERT(Message == CB_GETLBTEXT || Message == LB_GETTEXT);

    *Copy = NULL;
    Strings = (Message == CB_GETLBTEXT) ? W32kComboHasStrings(Window) : W32kListHasStrings(Window);
    if (Strings)
    {
        Length = W32kSendMessageTimeout(W32kWindowHandle(Window),
                                        (Message == CB_GETLBTEXT) ? CB_GETLBTEXTLEN : LB_GETTEXTLEN, WParam, 0, Flags,
                                        Timeout, &Answered);
        if (!Answered)
            return STATUS_IO_TIMEOUT;
        if (Length < 0)
            Length = 0;
        if ((ULONG_PTR)Length > W32K_MAX_MARSHAL_CHARS)
            return STATUS_INVALID_PARAMETER;
        Size = ((SIZE_T)Length + 1) * sizeof(WCHAR);
    }
    Status = W32kAllocateCopy(FIELD_OFFSET(W32K_MESSAGE_DATA, Data) + Size, Copy);
    if (!NT_SUCCESS(Status))
    {
        *Copy = NULL;
        return Status;
    }
    Data = *Copy;
    Data->Size = Size;
    Data->Strings = Strings;
    *CopySize = FIELD_OFFSET(W32K_MESSAGE_DATA, Data) + Size;
    return STATUS_SUCCESS;
}

static
NTSTATUS
W32kCaptureLine(
    _In_ LPARAM LParam,
    _Outptr_result_maybenull_ PVOID *Copy,
    _Out_ PSIZE_T CopySize)
{
    WORD Count = 0;
    NTSTATUS Status = STATUS_SUCCESS;

    *Copy = NULL;
    _SEH2_TRY
    {
        ProbeForRead((PVOID)LParam, sizeof(WORD), 1);
        Count = *(const volatile WORD *)LParam;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return Status;
    Status = W32kCaptureStruct(LParam, 0, max((SIZE_T)Count * sizeof(WCHAR), sizeof(WORD)), Copy, CopySize);
    if (NT_SUCCESS(Status))
        *(PWORD)*Copy = Count;
    return Status;
}

static
SIZE_T
W32kFixedMessageSize(
    _In_ UINT Message)
{
    switch (Message)
    {
        case WM_GETMINMAXINFO:
            return sizeof(MINMAXINFO);
        case WM_MEASUREITEM:
            return sizeof(MEASUREITEMSTRUCT);
        case WM_DRAWITEM:
            return sizeof(DRAWITEMSTRUCT);
        case WM_DELETEITEM:
            return sizeof(DELETEITEMSTRUCT);
        case WM_COMPAREITEM:
            return sizeof(COMPAREITEMSTRUCT);
        case WM_HELP:
            return sizeof(HELPINFO);
        case WM_WINDOWPOSCHANGING:
        case WM_WINDOWPOSCHANGED:
            return sizeof(WINDOWPOS);
        case WM_STYLECHANGING:
        case WM_STYLECHANGED:
            return sizeof(STYLESTRUCT);
        case WM_NEXTMENU:
            return sizeof(MDINEXTMENU);
        case WM_SIZING:
        case WM_MOVING:
        case W32K_WM_KLUDGEMINRECT:
        case WM_DPICHANGED:
        case EM_SETRECT:
        case EM_SETRECTNP:
            return sizeof(RECT);
        case WM_GETDPISCALEDSIZE:
            return sizeof(SIZE);
        case WM_GETDLGCODE:
            return sizeof(MSG);
        case SBM_SETSCROLLINFO:
        case SBM_GETSCROLLINFO:
            return sizeof(SCROLLINFO);
        case SBM_GETSCROLLBARINFO:
            return sizeof(SCROLLBARINFO);
        case WM_GETTITLEBARINFOEX:
            return sizeof(TITLEBARINFOEX);
        case CB_GETCOMBOBOXINFO:
            return sizeof(COMBOBOXINFO);
        case W32K_WM_DROPOBJECT:
        case W32K_WM_QUERYDROPOBJECT:
        case W32K_WM_DRAGLOOP:
        case W32K_WM_DRAGSELECT:
        case W32K_WM_DRAGMOVE:
            return sizeof(DROPSTRUCT);
        default:
            return 0;
    }
}

/* Tells whether the data of a message can be read; a message whose data cannot be is not delivered to any window */
BOOLEAN
W32kIsMessageDataReadable(
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_ BOOLEAN Ansi)
{
    BOOLEAN Readable = TRUE;
    SIZE_T Size;

    PAGED_CODE();

    if (LParam == 0)
        return TRUE;
    switch (Message)
    {
        case WM_SETTEXT:
        case WM_WININICHANGE:
        case WM_DEVMODECHANGE:
        case EM_REPLACESEL:
        case CB_DIR:
        case LB_DIR:
        case LB_ADDFILE:
            Size = sizeof(UCHAR);
            break;
        case WM_GETTEXT:
        case WM_ASKCBFORMATNAME:
            Size = min((SIZE_T)WParam, MAXLONG) * (Ansi ? sizeof(CHAR) : sizeof(WCHAR));
            break;
        case EM_GETLINE:
            Size = sizeof(WORD);
            break;
        case LB_GETSELITEMS:
            Size = min((SIZE_T)WParam, MAXLONG / sizeof(UINT)) * sizeof(UINT);
            break;
        case WM_DEVICECHANGE:
            Size = sizeof(DEV_BROADCAST_HDR);
            break;
        case WM_MDICREATE:
            Size = sizeof(MDICREATESTRUCTW);
            break;
        case LB_GETITEMRECT:
            Size = sizeof(RECT);
            break;
        case WM_NCCALCSIZE:
            Size = WParam != 0 ? sizeof(NCCALCSIZE_PARAMS) : sizeof(RECT);
            break;
        case WM_NCCREATE:
        case WM_CREATE:
            Size = sizeof(CREATESTRUCTW);
            break;
        case WM_COPYDATA:
            Size = sizeof(COPYDATASTRUCT);
            break;
        default:
            Size = W32kFixedMessageSize(Message);
            break;
    }
    if (Size == 0)
        return TRUE;
    _SEH2_TRY
    {
        W32kTouchUserData(LParam, Size);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Readable = FALSE;
    }
    _SEH2_END;
    return Readable;
}

/* The numbers a window of the calling thread returned through a pointer that takes none are lost with an error */
VOID
W32kCheckReturnedNumber(
    _In_ UINT Message,
    _In_ LPARAM LParam)
{
    BOOLEAN Writable = TRUE;

    PAGED_CODE();

    if (LParam == 0 ||
        (Message != WM_MDIGETACTIVE && Message != EM_GETSEL && Message != SBM_GETRANGE && Message != CB_GETEDITSEL))
        return;
    _SEH2_TRY
    {
        W32kTouchUserData(LParam, sizeof(DWORD));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Writable = FALSE;
    }
    _SEH2_END;
    if (!Writable)
        W32kSetLastError(ERROR_NOACCESS);
}

/* The data that is read only once the window is called: a send to a window of its own thread succeeds without it */
BOOLEAN
W32kIsLateMessageDataReadable(
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    COPYDATASTRUCT Data;
    BOOLEAN Readable = TRUE;

    PAGED_CODE();

    if (LParam == 0 || (Message != WM_COPYDATA && Message != EM_SETTABSTOPS && Message != LB_SETTABSTOPS))
        return TRUE;
    _SEH2_TRY
    {
        if (Message != WM_COPYDATA)
        {
            if (WParam != 0)
                W32kTouchUserData(LParam, min((SIZE_T)WParam, MAXLONG / sizeof(UINT)) * sizeof(UINT));
            _SEH2_LEAVE;
        }
        ProbeForRead((PVOID)LParam, sizeof(Data), 1);
        Data = *(const COPYDATASTRUCT *)LParam;
        if (Data.lpData != NULL && Data.cbData != 0)
            W32kTouchUserData((LPARAM)Data.lpData, Data.cbData);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Readable = FALSE;
    }
    _SEH2_END;
    return Readable;
}

/*
 * The data a pointer message of the sender gives a window of another process, in the kernel form the receiver
 * packs for its window procedure. Strings become Unicode; NULL comes back when the message carries no pointer.
 */
NTSTATUS
W32kCaptureMessage(
    _In_ PW32K_WINDOW Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_ BOOLEAN Ansi,
    _In_ ULONG Flags,
    _In_ ULONG Timeout,
    _Outptr_result_maybenull_ PVOID *Copy,
    _Out_ PSIZE_T CopySize)
{
    SIZE_T Size;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    *Copy = NULL;
    *CopySize = 0;

    /* Only the thread of the window can send it a creation without data */
    if (LParam == 0 && Message == WM_CREATE)
        return STATUS_ACCESS_DENIED;
    if (LParam == 0 && Message != EM_GETSEL && Message != SBM_GETRANGE && Message != CB_GETEDITSEL)
        return STATUS_SUCCESS;

    switch (Message)
    {
        case WM_SETTEXT:
        case WM_WININICHANGE:
        case WM_DEVMODECHANGE:
        case EM_REPLACESEL:
        case CB_DIR:
        case LB_DIR:
        case LB_ADDFILE:
            return W32kCaptureStringMessage(LParam, Ansi, Copy, CopySize);
        case CB_ADDSTRING:
        case CB_INSERTSTRING:
        case CB_FINDSTRING:
        case CB_FINDSTRINGEXACT:
        case CB_SELECTSTRING:
            if (!W32kComboHasStrings(Window))
                return STATUS_SUCCESS;
            return W32kCaptureStringMessage(LParam, Ansi, Copy, CopySize);
        case LB_ADDSTRING:
        case LB_INSERTSTRING:
        case LB_FINDSTRING:
        case LB_FINDSTRINGEXACT:
        case LB_SELECTSTRING:
            if (!W32kListHasStrings(Window))
                return STATUS_SUCCESS;
            return W32kCaptureStringMessage(LParam, Ansi, Copy, CopySize);
        case WM_GETTEXT:
        case WM_ASKCBFORMATNAME:
            if (WParam > W32K_MAX_MARSHAL_CHARS)
                return STATUS_INVALID_PARAMETER;
            return W32kCaptureStruct(LParam, 0, max((SIZE_T)WParam, 1) * sizeof(WCHAR), Copy, CopySize);
        case CB_GETLBTEXT:
        case LB_GETTEXT:
            return W32kCaptureListText(Window, Message, WParam, Flags, Timeout, Copy, CopySize);
        case EM_GETLINE:
            return W32kCaptureLine(LParam, Copy, CopySize);
        case LB_GETSELITEMS:
            if (WParam > MAXULONG / sizeof(UINT))
                return STATUS_INVALID_PARAMETER;
            return W32kCaptureStruct(LParam, 0, max((SIZE_T)WParam, 1) * sizeof(UINT), Copy, CopySize);
        case EM_SETTABSTOPS:
        case LB_SETTABSTOPS:
            if (WParam == 0)
                return STATUS_SUCCESS;
            if (WParam > MAXULONG / sizeof(UINT))
                return STATUS_INVALID_PARAMETER;
            return W32kCaptureStruct(LParam, WParam * sizeof(UINT), WParam * sizeof(UINT), Copy, CopySize);
        case EM_GETSEL:
        case SBM_GETRANGE:
        case CB_GETEDITSEL:
            return W32kCaptureStruct(LParam, 0, 2 * sizeof(DWORD), Copy, CopySize);
        case LB_GETITEMRECT:
            return W32kCaptureStruct(LParam, sizeof(RECT), sizeof(RECT), Copy, CopySize);
        case EM_GETRECT:
        case CB_GETDROPPEDCONTROLRECT:
            return W32kCaptureStruct(LParam, 0, sizeof(RECT), Copy, CopySize);
        case WM_MDIGETACTIVE:
            return W32kCaptureStruct(LParam, 0, sizeof(BOOL), Copy, CopySize);
        case WM_NCCALCSIZE:
            if (!WParam)
                return W32kCaptureStruct(LParam, sizeof(RECT), sizeof(RECT), Copy, CopySize);
            return W32kCaptureCalcSize(LParam, Copy, CopySize);
        case WM_DEVICECHANGE:
            return W32kCaptureDeviceChange(LParam, Copy, CopySize);
        case WM_POWERBROADCAST:
            return W32kCapturePowerSetting(LParam, Copy, CopySize);
        case WM_COPYDATA:
            return W32kCaptureCopyData(LParam, Copy, CopySize);
        case WM_NCCREATE:
        case WM_CREATE:
            return W32kCaptureNamedStruct(LParam, sizeof(CREATESTRUCTW), FIELD_OFFSET(CREATESTRUCTW, lpszName),
                                          FIELD_OFFSET(CREATESTRUCTW, lpszClass), Ansi, Copy, CopySize);
        case WM_MDICREATE:
            return W32kCaptureNamedStruct(LParam, sizeof(MDICREATESTRUCTW), FIELD_OFFSET(MDICREATESTRUCTW, szClass),
                                          FIELD_OFFSET(MDICREATESTRUCTW, szTitle), Ansi, Copy, CopySize);
        default:
            Size = W32kFixedMessageSize(Message);
            if (Size == 0)
                return STATUS_NOT_SUPPORTED;
            return W32kCaptureStruct(LParam, Size, Size, Copy, CopySize);
    }
}

static
VOID
W32kWriteUser(
    _In_ ULONG_PTR Target,
    _In_reads_bytes_(Size) const VOID *Source,
    _In_ SIZE_T Size)
{
    ProbeForWrite((PVOID)Target, Size, 1);
    RtlCopyMemory((PVOID)Target, Source, Size);
}

static
SIZE_T
W32kTextChars(
    _In_reads_(Count) PCWCH Text,
    _In_ SIZE_T Count)
{
    SIZE_T Index;

    for (Index = 0; Index < Count; Index++)
    {
        if (Text[Index] == UNICODE_NULL)
            break;
    }
    return Index;
}

/* The characters of the receiver as the sender reads them: an ANSI sender gets bytes and their count */
static
LRESULT
W32kReturnText(
    _In_ ULONG_PTR Target,
    _In_ SIZE_T Capacity,
    _In_ BOOLEAN Ansi,
    _In_reads_(Count) PCWCH Text,
    _In_ SIZE_T Count,
    _In_ LRESULT Result)
{
    ULONG Written = 0;

    ASSERT(Capacity != 0);
    ASSERT(Capacity <= MAXULONG);

    if (Result <= 0)
        Count = 0;
    else
        Count = min(W32kTextChars(Text, Count), (SIZE_T)Result);
    if (!Ansi)
    {
        Count = min(Count, Capacity - 1);
        ProbeForWrite((PVOID)Target, (Count + 1) * sizeof(WCHAR), 1);
        RtlCopyMemory((PVOID)Target, Text, Count * sizeof(WCHAR));
        ((PWCHAR)Target)[Count] = UNICODE_NULL;
        return Result;
    }
    ProbeForWrite((PVOID)Target, Capacity, 1);
    RtlUnicodeToMultiByteN((PCHAR)Target, (ULONG)(Capacity - 1), &Written, Text, (ULONG)(Count * sizeof(WCHAR)));
    ((PCHAR)Target)[Written] = '\0';
    return Written;
}

static
LRESULT
W32kReturnListText(
    _In_ ULONG_PTR Target,
    _In_ BOOLEAN Ansi,
    _In_ BOOLEAN InCharacters,
    _In_ const W32K_MESSAGE_DATA *Data,
    _In_ LRESULT Result)
{
    UCHAR Value[sizeof(ULONG_PTR) + sizeof(WCHAR)] = { 0 };
    PCWCH Text = (PCWCH)Data->Data;
    SIZE_T Count;
    ULONG Bytes = 0;

    if (Result < 0 || Target == 0)
        return Result;
    if (!Data->Strings)
    {
        /* The value of an item goes to another thread as if it were text: up to its first null and with its own null */
        Count = PsGetCurrentProcessWow64Process() != NULL ? sizeof(ULONG) : sizeof(ULONG_PTR);
        RtlCopyMemory(Value, Data->Data, Count);
        if (Ansi)
            W32kWriteUser(Target, Value, strnlen((PCSTR)Value, Count) + sizeof(CHAR));
        else
            W32kWriteUser(Target, Value, (wcsnlen((PCWSTR)Value, Count / sizeof(WCHAR)) + 1) * sizeof(WCHAR));
        return InCharacters ? Result / (LRESULT)sizeof(WCHAR) : Result;
    }
    ASSERT(Data->Size >= sizeof(WCHAR));
    Count = min((SIZE_T)Result, W32kTextChars(Text, Data->Size / sizeof(WCHAR) - 1));
    if (!Ansi)
        return W32kReturnText(Target, Count + 1, FALSE, Text, Count, Result);
    RtlUnicodeToMultiByteSize(&Bytes, Text, (ULONG)(Count * sizeof(WCHAR)));
    return W32kReturnText(Target, (SIZE_T)Bytes + 1, TRUE, Text, Count, Result);
}

static
LRESULT
W32kReturnLine(
    _In_ ULONG_PTR Target,
    _In_ BOOLEAN Ansi,
    _In_reads_bytes_(CopySize) PCWCH Line,
    _In_ SIZE_T CopySize,
    _In_ LRESULT Result)
{
    WORD Capacity;
    SIZE_T Count;
    ULONG Written = 0;

    ProbeForRead((PVOID)Target, sizeof(WORD), 1);
    Capacity = *(const volatile WORD *)Target;
    Count = min((SIZE_T)Capacity, CopySize / sizeof(WCHAR));
    if (!Ansi)
    {
        W32kWriteUser(Target, Line, Count * sizeof(WCHAR));
        return Result;
    }
    if (Result <= 0)
        return Result;
    Count = min(Count, (SIZE_T)Result);
    ProbeForWrite((PVOID)Target, Capacity, 1);
    RtlUnicodeToMultiByteN((PCHAR)Target, Capacity, &Written, Line, (ULONG)(Count * sizeof(WCHAR)));
    if (Written < Capacity)
        ((PCHAR)Target)[Written] = '\0';
    return Written;
}

static
VOID
W32kReturnCalcSize(
    _In_ WPARAM WParam,
    _In_ ULONG_PTR Target,
    _In_ const VOID *Copy)
{
    const NCCALCSIZE_PARAMS *Source = Copy;
    NCCALCSIZE_PARAMS *Calc = (NCCALCSIZE_PARAMS *)Target;
    WINDOWPOS *Position;

    if (!WParam)
    {
        W32kWriteUser(Target, Copy, sizeof(RECT));
        return;
    }
    ProbeForWrite(Calc, sizeof(*Calc), 1);
    RtlCopyMemory(Calc->rgrc, Source->rgrc, sizeof(Source->rgrc));
    Position = Calc->lppos;
    W32kWriteUser((ULONG_PTR)Position, Source + 1, sizeof(WINDOWPOS));
}

static
VOID
W32kReturnCreate(
    _In_ ULONG_PTR Target,
    _In_ const VOID *Copy)
{
    const CREATESTRUCTW *Source = Copy;
    CREATESTRUCTW *Create = (CREATESTRUCTW *)Target;

    ProbeForWrite(Create, sizeof(*Create), 1);
    Create->lpCreateParams = Source->lpCreateParams;
    Create->hInstance = Source->hInstance;
    Create->hMenu = Source->hMenu;
    Create->hwndParent = Source->hwndParent;
    Create->cy = Source->cy;
    Create->cx = Source->cx;
    Create->y = Source->y;
    Create->x = Source->x;
    Create->style = Source->style;
    Create->dwExStyle = Source->dwExStyle;
}

/* What the receiver left in the kernel form goes back to the sender's buffers; the result an ANSI sender sees */
LRESULT
W32kReturnMessage(
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_ BOOLEAN Ansi,
    _In_ BOOLEAN InCharacters,
    _In_reads_bytes_(CopySize) PVOID Copy,
    _In_ SIZE_T CopySize,
    _In_ LRESULT Result)
{
    LRESULT Returned = Result;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();
    ASSERT(Copy != NULL);
    ASSERT(CopySize != 0);

    _SEH2_TRY
    {
        switch (Message)
        {
            case WM_GETTEXT:
            case WM_ASKCBFORMATNAME:
                if (LParam != 0 && WParam != 0)
                    Returned = W32kReturnText(LParam, WParam, Ansi, Copy, CopySize / sizeof(WCHAR), Result);
                break;
            case CB_GETLBTEXT:
            case LB_GETTEXT:
                Returned = W32kReturnListText(LParam, Ansi, InCharacters, Copy, Result);
                break;
            case EM_GETLINE:
                Returned = W32kReturnLine(LParam, Ansi, Copy, CopySize, Result);
                break;
            case LB_GETSELITEMS:
                if (Result > 0)
                    W32kWriteUser(LParam, Copy, min((SIZE_T)Result, (SIZE_T)WParam) * sizeof(UINT));
                break;
            case EM_GETSEL:
            case SBM_GETRANGE:
            case CB_GETEDITSEL:
                if (WParam != 0)
                    W32kWriteUser(WParam, Copy, sizeof(DWORD));
                if (LParam != 0)
                    W32kWriteUser(LParam, (const DWORD *)Copy + 1, sizeof(DWORD));
                break;
            case EM_GETRECT:
            case LB_GETITEMRECT:
            case CB_GETDROPPEDCONTROLRECT:
            case WM_SIZING:
            case WM_MOVING:
            case W32K_WM_KLUDGEMINRECT:
            case WM_DPICHANGED:
                W32kWriteUser(LParam, Copy, sizeof(RECT));
                break;
            case WM_MDIGETACTIVE:
                W32kWriteUser(LParam, Copy, sizeof(BOOL));
                break;
            case WM_GETMINMAXINFO:
            case WM_GETDPISCALEDSIZE:
            case WM_MEASUREITEM:
            case WM_WINDOWPOSCHANGING:
            case WM_STYLECHANGING:
            case WM_NEXTMENU:
            case SBM_GETSCROLLINFO:
            case SBM_GETSCROLLBARINFO:
            case WM_GETTITLEBARINFOEX:
            case CB_GETCOMBOBOXINFO:
            case W32K_WM_DROPOBJECT:
            case W32K_WM_QUERYDROPOBJECT:
            case W32K_WM_DRAGLOOP:
            case W32K_WM_DRAGSELECT:
            case W32K_WM_DRAGMOVE:
                ASSERT(CopySize >= W32kFixedMessageSize(Message));
                W32kWriteUser(LParam, Copy, W32kFixedMessageSize(Message));
                break;
            case WM_NCCALCSIZE:
                W32kReturnCalcSize(WParam, LParam, Copy);
                break;
            case WM_NCCREATE:
            case WM_CREATE:
                W32kReturnCreate(LParam, Copy);
                break;
            default:
                break;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status) && Message != EM_GETRECT && Message != CB_GETDROPPEDCONTROLRECT)
        W32kSetLastNtError(Status);
    return Returned;
}

/* A window of the calling thread gets a copy of this data, which the hooks do not share; plain strings stay where they are */
BOOLEAN
W32kIsCopiedForOwnWindow(
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    switch (Message)
    {
        case EM_GETSEL:
        case SBM_GETRANGE:
        case CB_GETEDITSEL:
            return WParam != 0 || LParam != 0;
        case EM_SETTABSTOPS:
        case LB_SETTABSTOPS:
            return WParam != 0 && LParam != 0;
        case WM_NCCREATE:
        case WM_CREATE:
        case WM_NCCALCSIZE:
        case WM_GETTEXT:
        case WM_ASKCBFORMATNAME:
        case WM_GETMINMAXINFO:
        case WM_DRAWITEM:
        case WM_MEASUREITEM:
        case WM_DELETEITEM:
        case WM_COMPAREITEM:
        case WM_WINDOWPOSCHANGING:
        case WM_WINDOWPOSCHANGED:
        case WM_COPYDATA:
        case WM_HELP:
        case WM_STYLECHANGING:
        case WM_STYLECHANGED:
        case WM_GETDLGCODE:
        case SBM_SETSCROLLINFO:
        case SBM_GETSCROLLINFO:
        case SBM_GETSCROLLBARINFO:
        case WM_SIZING:
        case WM_MOVING:
        case EM_GETRECT:
        case EM_SETRECT:
        case EM_SETRECTNP:
        case LB_GETITEMRECT:
        case CB_GETDROPPEDCONTROLRECT:
        case EM_GETLINE:
        case CB_GETLBTEXT:
        case LB_GETTEXT:
        case LB_GETSELITEMS:
        case WM_NEXTMENU:
        case WM_MDICREATE:
        case CB_GETCOMBOBOXINFO:
        case WM_MDIGETACTIVE:
            return LParam != 0;
        default:
            return FALSE;
    }
}

/* An item is not drawn on something that is no device context */
BOOLEAN
W32kIsDrawItemSendable(
    _In_ LPARAM LParam)
{
    HDC Dc;

    PAGED_CODE();

    _SEH2_TRY
    {
        ProbeForRead((PVOID)LParam, sizeof(DRAWITEMSTRUCT), 1);
        Dc = ((const DRAWITEMSTRUCT *)LParam)->hDC;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        /* The capture of the message fails for the same data and refuses it */
        _SEH2_YIELD(return TRUE);
    }
    _SEH2_END;
    return W32kIsDc(Dc);
}

/* What a window of the calling thread left in its copy: a Unicode text comes back whole, whatever length the window told */
LRESULT
W32kReturnOwnMessage(
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_ BOOLEAN Ansi,
    _In_reads_bytes_(CopySize) PVOID Copy,
    _In_ SIZE_T CopySize,
    _In_ LRESULT Result)
{
    const W32K_MESSAGE_DATA *Data = Copy;
    LRESULT Returned = Result;
    NTSTATUS Status = STATUS_SUCCESS;
    SIZE_T Capacity;
    SIZE_T Count;

    PAGED_CODE();
    ASSERT(Copy != NULL);
    ASSERT(CopySize != 0);
    ASSERT(W32kIsCopiedForOwnWindow(Message, WParam, LParam));

    _SEH2_TRY
    {
        switch (Message)
        {
            case WM_GETTEXT:
            case WM_ASKCBFORMATNAME:
                if (Ansi)
                {
                    Returned = W32kReturnMessage(Message, WParam, LParam, TRUE, FALSE, Copy, CopySize, Result);
                    _SEH2_LEAVE;
                }
                if (WParam == 0)
                    _SEH2_LEAVE;
                Capacity = min(CopySize / sizeof(WCHAR), (SIZE_T)WParam);
                Count = W32kTextChars(Copy, Capacity);
                W32kWriteUser(LParam, Copy, min(Count + 1, Capacity) * sizeof(WCHAR));
                break;
            case EM_GETLINE:
                if (Ansi)
                {
                    Returned = W32kReturnMessage(Message, WParam, LParam, TRUE, FALSE, Copy, CopySize, Result);
                    _SEH2_LEAVE;
                }
                Capacity = CopySize / sizeof(WCHAR);
                Count = W32kTextChars(Copy, Capacity);
                W32kWriteUser(LParam, Copy, min(Count + 1, Capacity) * sizeof(WCHAR));
                break;
            case CB_GETLBTEXT:
            case LB_GETTEXT:
                if (Result < 0)
                    _SEH2_LEAVE;
                if (!Data->Strings)
                {
                    ASSERT(Data->Size >= sizeof(ULONG_PTR));
                    W32kWriteUser(LParam, Data->Data,
                                  PsGetCurrentProcessWow64Process() != NULL ? sizeof(ULONG) : sizeof(ULONG_PTR));
                    _SEH2_LEAVE;
                }
                if (Ansi)
                {
                    Returned = W32kReturnMessage(Message, WParam, LParam, TRUE, FALSE, Copy, CopySize, Result);
                    _SEH2_LEAVE;
                }
                Capacity = Data->Size / sizeof(WCHAR);
                Count = min(W32kTextChars((PCWCH)Data->Data, Capacity) + 1, Capacity);
                W32kWriteUser(LParam, Data->Data, Count * sizeof(WCHAR));
                Returned = min(Result, (LRESULT)Count);
                break;
            case EM_SETRECT:
            case EM_SETRECTNP:
                W32kWriteUser(LParam, Copy, sizeof(RECT));
                break;
            case SBM_SETSCROLLINFO:
                W32kWriteUser(LParam, Copy, sizeof(SCROLLINFO));
                break;
            default:
                Returned = W32kReturnMessage(Message, WParam, LParam, Ansi, FALSE, Copy, CopySize, Result);
                break;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        W32kSetLastNtError(Status);
    return Returned;
}

VOID
W32kFreeCapturedMessage(
    _In_opt_ PVOID Copy)
{
    if (Copy != NULL)
        ExFreePoolWithTag(Copy, W32K_TAG_MESSAGE);
}

static
VOID
W32kFreeUserData(
    _In_ PVOID Base)
{
    SIZE_T Size = 0;

    PAGED_CODE();
    ASSERT(Base != NULL);

    ZwFreeVirtualMemory(NtCurrentProcess(), &Base, &Size, MEM_RELEASE);
}

static
VOID
NTAPI
W32kReleasePlacedData(
    _In_ PVOID Object)
{
    W32kFreeUserData(Object);
}

/* WM_COPYDATA data above W32K_INLINE_COPYDATA bytes is placed in the receiving process for its window procedure */
NTSTATUS
W32kPlaceCopyData(
    _Inout_ COPYDATASTRUCT *Packed,
    _In_ const COPYDATASTRUCT *Data,
    _Outptr_result_maybenull_ PVOID *Placed,
    _Out_ PW32K_POOL_LOCK Lock)
{
    PVOID Base = NULL;
    SIZE_T Size = Data->cbData;
    NTSTATUS Status;

    PAGED_CODE();

    *Placed = NULL;
    if (Data->lpData == NULL || Data->cbData <= W32K_INLINE_COPYDATA)
        return STATUS_SUCCESS;
    Status = ZwAllocateVirtualMemory(NtCurrentProcess(), &Base, 0, &Size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!NT_SUCCESS(Status))
        return Status;
    _SEH2_TRY
    {
        RtlCopyMemory(Base, Data->lpData, Data->cbData);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kFreeUserData(Base);
        return Status;
    }
    Packed->lpData = Base;
    *Placed = Base;
    W32kPushReleaseLock(Base, W32kReleasePlacedData, Lock);
    return STATUS_SUCCESS;
}

VOID
W32kFreePlacedData(
    _In_opt_ PVOID Placed,
    _Inout_ PW32K_POOL_LOCK Lock)
{
    PAGED_CODE();

    if (Placed == NULL)
        return;
    ASSERT(Lock->Pool == Placed);
    ASSERT(Lock->Release == W32kReleasePlacedData);
    W32kPopAndFreePoolLock(Lock);
}
