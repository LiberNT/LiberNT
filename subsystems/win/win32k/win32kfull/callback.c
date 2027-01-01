/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Calls into user32: window procedures and the packed message parameters they need
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include <dbt.h>

#define W32K_INLINE_POINTER ((ULONG_PTR)0xFFFFFFFF)
#define W32K_MIN_STRING_BUFFER 2048

NTSTATUS
W32kCallClient(
    _In_ W32K_CALLBACK Callback,
    _In_reads_bytes_(Length) PVOID Arguments,
    _In_ ULONG Length,
    _Out_opt_ PVOID *Result,
    _Out_opt_ PULONG ResultLength)
{
    PVOID Output = NULL;
    ULONG OutputLength = 0;
    ULONG Depth;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Callback < W32kCallbackCount);

    if (Result != NULL)
        *Result = NULL;
    if (ResultLength != NULL)
        *ResultLength = 0;

    if (PsIsSystemThread(PsGetCurrentThread()) || PsGetCurrentProcess() == PsInitialSystemProcess)
        return STATUS_NOT_SUPPORTED;

    Depth = W32kLeaveUserForCallout();
    Status = KeUserModeCallback(Callback, Arguments, Length, &Output, &OutputLength);
    W32kEnterUserAfterCallout(Depth);

    if (Result != NULL)
        *Result = Output;
    if (ResultLength != NULL)
        *ResultLength = OutputLength;
    return Status;
}

/* A procedure called by its address gets the message as it is; only a window or a handle says which character set it wants */
VOID
W32kResolveProc(
    _In_ ULONG_PTR Func,
    _Out_ PULONG_PTR ProcA,
    _Out_ PULONG_PTR ProcW,
    _Inout_ PBOOLEAN Ansi)
{
    PW32K_PROCESS W32Process = W32kGetCurrentProcess();
    PW32K_FULL_PROCESS FullProcess = (W32Process != NULL) ? W32kFullProcess(W32Process) : NULL;
    const W32K_PROC_ENTRY *Entry;
    ULONG Index;

    *ProcA = Func;
    *ProcW = Func;
    if (FullProcess == NULL || !FullProcess->Pfns.Initialized)
        return;

    if ((Func >> 16) == W32K_WINPROC_HANDLE && (Func & 0xFFFF) < W32kProcCount)
    {
        Index = (ULONG)(Func & 0xFFFF);
        *ProcA = FullProcess->Pfns.ProcsA[Index];
        *ProcW = FullProcess->Pfns.ProcsW[Index];
        return;
    }

    Entry = W32kFindClientProc(FullProcess, Func);
    if (Entry != NULL)
    {
        *ProcA = Entry->Proc;
        *ProcW = Entry->Proc;
        *Ansi = Entry->Ansi;
    }
}

VOID
W32kInitWinProcParams(
    _Out_ PW32K_WIN_PROC_PARAMS Params,
    _In_ PW32K_WINDOW Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_ BOOLEAN Ansi,
    _In_ ULONG Mapping)
{
    BOOLEAN AnsiProc = !(Window->Flags & W32K_WINDOW_UNICODE);

    ASSERT(W32kIsUserLocked());

    RtlZeroMemory(Params, sizeof(*Params));
    Params->Func = (Window->ProcIndex != W32K_NO_CLIENT_PROC) ? W32K_BUILTIN_WINPROC(Window->ProcIndex) :
                                                                 Window->WindowProc;
    Params->Window = W32kWindowHandle(Window);
    Params->Message = Message;
    Params->WParam = WParam;
    Params->LParam = LParam;
    Params->Ansi = Ansi;
    Params->Mapping = Mapping;
    Params->DpiContext = W32kWindowDpiContext(Window);

    W32kResolveProc(Params->Func, &Params->ProcA, &Params->ProcW, &AnsiProc);
    Params->AnsiDst = AnsiProc;
}

static
SIZE_T
W32kStringBytes(
    _In_opt_ PCWSTR String)
{
    if (String == NULL || IS_INTRESOURCE(String))
        return 0;
    return (wcslen(String) + 1) * sizeof(WCHAR);
}

SIZE_T
W32kPackedSize(
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _Out_ PSIZE_T ReplySize)
{
    const CREATESTRUCTW *Create;
    const MDICREATESTRUCTW *MdiCreate;
    const COPYDATASTRUCT *CopyData;
    SIZE_T Size = 0;

    *ReplySize = 0;
    switch (Message)
    {
        case WM_NCCREATE:
        case WM_CREATE:
            Create = (const CREATESTRUCTW *)LParam;
            Size = sizeof(*Create) + W32kStringBytes(Create->lpszName) + W32kStringBytes(Create->lpszClass);
            break;
        case WM_MDICREATE:
            MdiCreate = (const MDICREATESTRUCTW *)LParam;
            Size = sizeof(*MdiCreate) + W32kStringBytes(MdiCreate->szClass) + W32kStringBytes(MdiCreate->szTitle);
            break;
        case WM_COPYDATA:
            CopyData = (const COPYDATASTRUCT *)LParam;
            Size = sizeof(*CopyData);
            if (CopyData->lpData != NULL && CopyData->cbData <= W32K_INLINE_COPYDATA)
                Size += CopyData->cbData;
            break;
        case WM_DEVICECHANGE:
            if (!(WParam & 0x8000))
                return 0;
            Size = ((const DEV_BROADCAST_HDR *)LParam)->dbch_size;
            break;
        case WM_POWERBROADCAST:
            if (WParam != PBT_POWERSETTINGCHANGE)
                return 0;
            Size = FIELD_OFFSET(POWERBROADCAST_SETTING, Data) + ((const POWERBROADCAST_SETTING *)LParam)->DataLength;
            break;
        case WM_DELETEITEM:
            Size = sizeof(DELETEITEMSTRUCT);
            break;
        case WM_COMPAREITEM:
            Size = sizeof(COMPAREITEMSTRUCT);
            break;
        case WM_GETDLGCODE:
            Size = sizeof(MSG);
            break;
        case WM_MDIGETACTIVE:
            Size = sizeof(BOOL);
            break;
        case EM_GETSEL:
        case SBM_GETRANGE:
        case CB_GETEDITSEL:
            Size = 2 * sizeof(DWORD);
            break;
        case EM_GETLINE:
            Size = max((SIZE_T)*(const WORD *)LParam * sizeof(WCHAR), sizeof(WORD));
            break;
        case EM_SETTABSTOPS:
        case LB_SETTABSTOPS:
            Size = WParam * sizeof(UINT);
            break;
        case LB_GETSELITEMS:
            Size = max((SIZE_T)WParam, 1) * sizeof(UINT);
            break;
        case CB_GETLBTEXT:
        case LB_GETTEXT:
            *ReplySize = ((const W32K_MESSAGE_DATA *)LParam)->Size;
            return max(*ReplySize, W32K_MIN_STRING_BUFFER);
        case WM_NCCALCSIZE:
            Size = WParam ? sizeof(NCCALCSIZE_PARAMS) + sizeof(WINDOWPOS) : sizeof(RECT);
            break;
        case WM_GETMINMAXINFO:
            Size = sizeof(MINMAXINFO);
            break;
        case WM_WINDOWPOSCHANGING:
        case WM_WINDOWPOSCHANGED:
            Size = sizeof(WINDOWPOS);
            break;
        case WM_STYLECHANGING:
        case WM_STYLECHANGED:
            Size = sizeof(STYLESTRUCT);
            break;
        case WM_GETDPISCALEDSIZE:
            Size = sizeof(SIZE);
            break;
        case WM_SIZING:
        case WM_MOVING:
        case W32K_WM_KLUDGEMINRECT:
        case WM_DPICHANGED:
        case EM_GETRECT:
        case EM_SETRECT:
        case EM_SETRECTNP:
        case LB_GETITEMRECT:
        case CB_GETDROPPEDCONTROLRECT:
            Size = sizeof(RECT);
            break;
        case WM_MEASUREITEM:
            Size = sizeof(MEASUREITEMSTRUCT);
            break;
        case WM_DRAWITEM:
            Size = sizeof(DRAWITEMSTRUCT);
            break;
        case WM_NEXTMENU:
            Size = sizeof(MDINEXTMENU);
            break;
        case WM_HELP:
            Size = sizeof(HELPINFO);
            break;
        case W32K_WM_DROPOBJECT:
        case W32K_WM_QUERYDROPOBJECT:
        case W32K_WM_DRAGLOOP:
        case W32K_WM_DRAGSELECT:
        case W32K_WM_DRAGMOVE:
            Size = sizeof(DROPSTRUCT);
            break;
        case SBM_SETSCROLLINFO:
        case SBM_GETSCROLLINFO:
            Size = sizeof(SCROLLINFO);
            break;
        case SBM_GETSCROLLBARINFO:
            Size = sizeof(SCROLLBARINFO);
            break;
        case WM_GETTITLEBARINFOEX:
            Size = sizeof(TITLEBARINFOEX);
            break;
        case CB_GETCOMBOBOXINFO:
            Size = sizeof(COMBOBOXINFO);
            break;
        case WM_GETTEXT:
        case WM_ASKCBFORMATNAME:
            *ReplySize = WParam * sizeof(WCHAR);
            return max(*ReplySize, W32K_MIN_STRING_BUFFER);
        case WM_SETTEXT:
        case WM_SETTINGCHANGE:
        case WM_DEVMODECHANGE:
        case EM_REPLACESEL:
        case CB_ADDSTRING:
        case CB_INSERTSTRING:
        case CB_FINDSTRING:
        case CB_FINDSTRINGEXACT:
        case CB_SELECTSTRING:
        case CB_DIR:
        case LB_ADDSTRING:
        case LB_INSERTSTRING:
        case LB_FINDSTRING:
        case LB_FINDSTRINGEXACT:
        case LB_SELECTSTRING:
        case LB_DIR:
        case LB_ADDFILE:
            Size = W32kStringBytes((PCWSTR)LParam);
            break;
        default:
            return 0;
    }

    *ReplySize = Size;
    return Size;
}

VOID
W32kPack(
    _Out_writes_bytes_(Size) PUCHAR Buffer,
    _In_ SIZE_T Size,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    CREATESTRUCTW *Create;
    MDICREATESTRUCTW *MdiCreate;
    COPYDATASTRUCT *CopyData;
    const NCCALCSIZE_PARAMS *Calc;
    PUCHAR Strings;
    SIZE_T Bytes;

    switch (Message)
    {
        case WM_MDICREATE:
            MdiCreate = (MDICREATESTRUCTW *)Buffer;
            *MdiCreate = *(const MDICREATESTRUCTW *)LParam;
            Strings = (PUCHAR)(MdiCreate + 1);
            Bytes = W32kStringBytes(MdiCreate->szClass);
            if (Bytes != 0)
            {
                RtlCopyMemory(Strings, MdiCreate->szClass, Bytes);
                Strings += Bytes;
                MdiCreate->szClass = (LPCWSTR)W32K_INLINE_POINTER;
            }
            Bytes = W32kStringBytes(MdiCreate->szTitle);
            if (Bytes != 0)
            {
                RtlCopyMemory(Strings, MdiCreate->szTitle, Bytes);
                MdiCreate->szTitle = (LPCWSTR)W32K_INLINE_POINTER;
            }
            return;
        case WM_COPYDATA:
            CopyData = (COPYDATASTRUCT *)Buffer;
            *CopyData = *(const COPYDATASTRUCT *)LParam;
            if (CopyData->lpData == NULL)
                return;
            if (CopyData->cbData <= W32K_INLINE_COPYDATA)
            {
                RtlCopyMemory(CopyData + 1, CopyData->lpData, CopyData->cbData);
                CopyData->lpData = (PVOID)W32K_INLINE_POINTER;
                return;
            }
            /* Data above W32K_INLINE_COPYDATA bytes is placed in the receiving process by the caller */
            CopyData->lpData = NULL;
            return;
        case CB_GETLBTEXT:
        case LB_GETTEXT:
            RtlCopyMemory(Buffer, ((const W32K_MESSAGE_DATA *)LParam)->Data, min(Size, ((const W32K_MESSAGE_DATA *)LParam)->Size));
            return;
        case WM_NCCREATE:
        case WM_CREATE:
            Create = (CREATESTRUCTW *)Buffer;
            *Create = *(const CREATESTRUCTW *)LParam;
            Strings = (PUCHAR)(Create + 1);
            Bytes = W32kStringBytes(Create->lpszName);
            if (Bytes != 0)
            {
                RtlCopyMemory(Strings, Create->lpszName, Bytes);
                Strings += Bytes;
                Create->lpszName = (LPCWSTR)W32K_INLINE_POINTER;
            }
            Bytes = W32kStringBytes(Create->lpszClass);
            if (Bytes != 0)
            {
                RtlCopyMemory(Strings, Create->lpszClass, Bytes);
                Create->lpszClass = (LPCWSTR)W32K_INLINE_POINTER;
            }
            return;
        case WM_NCCALCSIZE:
            if (WParam)
            {
                Calc = (const NCCALCSIZE_PARAMS *)LParam;
                RtlCopyMemory(Buffer, Calc, sizeof(*Calc));
                RtlCopyMemory(Buffer + sizeof(*Calc), Calc->lppos, sizeof(WINDOWPOS));
                return;
            }
            break;
        case WM_GETTEXT:
        case WM_ASKCBFORMATNAME:
            if (WParam != 0)
                *(PWCHAR)Buffer = UNICODE_NULL;
            return;
        default:
            break;
    }

    RtlCopyMemory(Buffer, (PVOID)LParam, Size);
}

static
VOID
W32kCopyPackedResult(
    _In_reads_bytes_(Size) const UCHAR *Buffer,
    _In_ SIZE_T Size,
    _In_ LRESULT Result,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    const CREATESTRUCTW *Source;
    CREATESTRUCTW *Target;
    const NCCALCSIZE_PARAMS *CalcSource;
    NCCALCSIZE_PARAMS *CalcTarget;
    PW32K_MESSAGE_DATA ListData;
    SIZE_T Copy = 0;
    SIZE_T Index;

    if (Size == 0)
        return;

    switch (Message)
    {
        case WM_NCCREATE:
        case WM_CREATE:
            if (Size >= sizeof(CREATESTRUCTW))
            {
                Source = (const CREATESTRUCTW *)Buffer;
                Target = (CREATESTRUCTW *)LParam;
                Target->lpCreateParams = Source->lpCreateParams;
                Target->hInstance = Source->hInstance;
                Target->hMenu = Source->hMenu;
                Target->hwndParent = Source->hwndParent;
                Target->cy = Source->cy;
                Target->cx = Source->cx;
                Target->y = Source->y;
                Target->x = Source->x;
                Target->style = Source->style;
                Target->dwExStyle = Source->dwExStyle;
            }
            return;
        case WM_NCCALCSIZE:
            if (WParam)
            {
                if (Size < sizeof(NCCALCSIZE_PARAMS) + sizeof(WINDOWPOS))
                    return;
                CalcSource = (const NCCALCSIZE_PARAMS *)Buffer;
                CalcTarget = (NCCALCSIZE_PARAMS *)LParam;
                CalcTarget->rgrc[0] = CalcSource->rgrc[0];
                CalcTarget->rgrc[1] = CalcSource->rgrc[1];
                CalcTarget->rgrc[2] = CalcSource->rgrc[2];
                *CalcTarget->lppos = *(const WINDOWPOS *)(CalcSource + 1);
                return;
            }
            Copy = sizeof(RECT);
            break;
        case WM_GETMINMAXINFO:
            Copy = sizeof(MINMAXINFO);
            break;
        case WM_WINDOWPOSCHANGING:
            Copy = sizeof(WINDOWPOS);
            break;
        case WM_STYLECHANGING:
            Copy = sizeof(STYLESTRUCT);
            break;
        case WM_GETDPISCALEDSIZE:
            Copy = sizeof(SIZE);
            break;
        case WM_SIZING:
        case WM_MOVING:
        case WM_DPICHANGED:
        case W32K_WM_KLUDGEMINRECT:
        case EM_GETRECT:
        case EM_SETRECT:
        case EM_SETRECTNP:
        case LB_GETITEMRECT:
        case CB_GETDROPPEDCONTROLRECT:
            Copy = sizeof(RECT);
            break;
        case WM_MDIGETACTIVE:
            Copy = sizeof(BOOL);
            break;
        case EM_GETSEL:
        case SBM_GETRANGE:
        case CB_GETEDITSEL:
            Copy = 2 * sizeof(DWORD);
            break;
        case EM_GETLINE:
            Copy = max((SIZE_T)*(const WORD *)LParam * sizeof(WCHAR), sizeof(WORD));
            break;
        case LB_GETSELITEMS:
            Copy = max((SIZE_T)WParam, 1) * sizeof(UINT);
            break;
        case CB_GETLBTEXT:
        case LB_GETTEXT:
            ListData = (PW32K_MESSAGE_DATA)LParam;
            RtlCopyMemory(ListData->Data, Buffer, min(Size, ListData->Size));
            return;
        case WM_MEASUREITEM:
            Copy = sizeof(MEASUREITEMSTRUCT);
            break;
        case WM_NEXTMENU:
            Copy = sizeof(MDINEXTMENU);
            break;
        case W32K_WM_DROPOBJECT:
        case W32K_WM_QUERYDROPOBJECT:
        case W32K_WM_DRAGLOOP:
        case W32K_WM_DRAGSELECT:
        case W32K_WM_DRAGMOVE:
            Copy = sizeof(DROPSTRUCT);
            break;
        case SBM_SETSCROLLINFO:
        case SBM_GETSCROLLINFO:
            Copy = sizeof(SCROLLINFO);
            break;
        case SBM_GETSCROLLBARINFO:
            Copy = sizeof(SCROLLBARINFO);
            break;
        case WM_GETTITLEBARINFOEX:
            Copy = sizeof(TITLEBARINFOEX);
            break;
        case CB_GETCOMBOBOXINFO:
            Copy = sizeof(COMBOBOXINFO);
            break;
        case WM_GETTEXT:
        case WM_ASKCBFORMATNAME:
            if (WParam == 0)
                return;
            for (Index = 0; Index + 1 < Size / sizeof(WCHAR) && Index + 1 < WParam; Index++)
            {
                if (((const WCHAR *)Buffer)[Index] == UNICODE_NULL)
                    break;
            }
            if (Result == 0 && Message == WM_GETTEXT)
                Index = 0;
            RtlCopyMemory((PVOID)LParam, Buffer, Index * sizeof(WCHAR));
            ((PWCHAR)LParam)[Index] = UNICODE_NULL;
            return;
        default:
            return;
    }

    if (Copy > Size)
        Copy = Size;
    RtlCopyMemory((PVOID)LParam, Buffer, Copy);
}

LRESULT
W32kCallWindowProc(
    _In_ PW32K_WINDOW Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_ BOOLEAN Ansi,
    _In_ BOOLEAN KernelLParam,
    _In_ ULONG Mapping)
{
    W32K_THREAD_LOCK WindowLock;
    W32K_POOL_LOCK BufferLock;
    PW32K_QUEUE Queue;
    PUCHAR Buffer;
    PUCHAR Reply;
    PVOID Output;
    PVOID Placed = NULL;
    W32K_POOL_LOCK PlacedLock;
    ULONG OutputLength;
    SIZE_T Offset = sizeof(W32K_WIN_PROC_PARAMS);
    SIZE_T Packed = 0;
    SIZE_T ReplySize = 0;
    LRESULT Result = 0;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Window->ServerProc != NULL)
        return Window->ServerProc(Window, Message, WParam, LParam, KernelLParam);

    if (Window->Thread == NULL || Window->Thread != W32kGetCurrentThread())
    {
        ASSERT(FALSE);
        return 0;
    }

    Queue = W32kThreadQueue(Window->Thread);
    if (Queue->RecursionCount > W32K_MAX_WINPROC_RECURSION)
        return 0;

    if (KernelLParam)
        Ansi = FALSE;
    if (KernelLParam && LParam != 0)
    {
        Packed = W32kPackedSize(Message, WParam, LParam, &ReplySize);
        if (Packed != 0)
            Offset = ALIGN_UP_BY(sizeof(W32K_WIN_PROC_PARAMS), 16);
    }
    if (Offset + Packed > MAXULONG)
        return 0;

    Buffer = ExAllocatePoolZero(PagedPool, Offset + Packed, W32K_TAG_CALLBACK);
    if (Buffer == NULL)
        return 0;

    /* The client finds packed data behind the block, and hears no kernel address */
    W32kInitWinProcParams((PW32K_WIN_PROC_PARAMS)Buffer, Window, Message, WParam, Packed != 0 ? 0 : LParam, Ansi, Mapping);
    if (Packed != 0)
        W32kPack(Buffer + Offset, Packed, Message, WParam, LParam);
    if (Packed != 0 && Message == WM_COPYDATA)
    {
        Status = W32kPlaceCopyData((COPYDATASTRUCT *)(Buffer + Offset), (const COPYDATASTRUCT *)LParam, &Placed, &PlacedLock);
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Buffer, W32K_TAG_CALLBACK);
            return 0;
        }
    }

    W32kPushPoolLock(Buffer, W32K_TAG_CALLBACK, &BufferLock);
    W32kThreadLock(Window, &WindowLock);
    Queue->RecursionCount++;
    Status = W32kCallClient(W32kCallbackWinProc, Buffer, (ULONG)(Offset + Packed), &Output, &OutputLength);
    Queue->RecursionCount--;

    if (NT_SUCCESS(Status) && Output != NULL && OutputLength >= sizeof(LRESULT))
    {
        _SEH2_TRY
        {
            ProbeForRead(Output, OutputLength, sizeof(UCHAR));
            Result = *(LRESULT *)Output;
            if (Packed != 0 && OutputLength > sizeof(LRESULT))
            {
                Reply = (PUCHAR)Output + sizeof(LRESULT);
                W32kCopyPackedResult(Reply, min((SIZE_T)(OutputLength - sizeof(LRESULT)), max(ReplySize, Packed)),
                                     Result, Message, WParam, LParam);
            }
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Result = 0;
        }
        _SEH2_END;
    }

    W32kThreadUnlock(&WindowLock);
    W32kPopAndFreePoolLock(&BufferLock);
    W32kFreePlacedData(Placed, &PlacedLock);
    return Result;
}

/* Calls a timer procedure of the client, with no message data to marshal; user32 ends one that raises an exception */
LRESULT
W32kCallTimerProc(
    _In_ ULONG_PTR Proc,
    _In_opt_ HWND Handle,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    W32K_WIN_PROC_PARAMS Params;
    PW32K_QUEUE Queue;
    PVOID Output;
    ULONG OutputLength;
    LRESULT Result = 0;
    BOOLEAN Ansi = FALSE;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Proc != 0);
    ASSERT(W32kGetCurrentThread() != NULL);

    Queue = W32kThreadQueue(W32kGetCurrentThread());
    ASSERT(Queue != NULL);
    if (Queue->RecursionCount > W32K_MAX_WINPROC_RECURSION)
        return 0;

    RtlZeroMemory(&Params, sizeof(Params));
    Params.Func = Proc;
    Params.Window = Handle;
    Params.Message = Message;
    Params.WParam = WParam;
    Params.LParam = LParam;
    Params.Mapping = W32K_WMCHAR_MAP_TIMERPROC;
    Params.DpiContext = W32kWindowDpiContext(Handle != NULL ? W32kValidateWindow(Handle) : NULL);
    W32kResolveProc(Params.Func, &Params.ProcA, &Params.ProcW, &Ansi);
    Params.AnsiDst = Ansi;

    Queue->RecursionCount++;
    Status = W32kCallClient(W32kCallbackWinProc, &Params, sizeof(Params), &Output, &OutputLength);
    Queue->RecursionCount--;
    if (NT_SUCCESS(Status) && Output != NULL && OutputLength >= sizeof(LRESULT))
    {
        _SEH2_TRY
        {
            ProbeForRead(Output, sizeof(LRESULT), sizeof(UCHAR));
            Result = *(LRESULT *)Output;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Result = 0;
        }
        _SEH2_END;
    }
    return Result;
}

SIZE_T
W32kKernelLParamSize(
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    switch (Message)
    {
        case WM_POWERBROADCAST:
            if (WParam != PBT_POWERSETTINGCHANGE)
                return 0;
            return FIELD_OFFSET(POWERBROADCAST_SETTING, Data) + ((const POWERBROADCAST_SETTING *)LParam)->DataLength;
        case WM_SETTINGCHANGE:
            return W32kStringBytes((PCWSTR)LParam);
        case WM_NCCALCSIZE:
            return WParam ? sizeof(NCCALCSIZE_PARAMS) + sizeof(WINDOWPOS) : sizeof(RECT);
        case WM_GETMINMAXINFO:
            return sizeof(MINMAXINFO);
        case WM_WINDOWPOSCHANGING:
        case WM_WINDOWPOSCHANGED:
            return sizeof(WINDOWPOS);
        case WM_STYLECHANGING:
        case WM_STYLECHANGED:
            return sizeof(STYLESTRUCT);
        case WM_SIZING:
        case WM_MOVING:
        case W32K_WM_KLUDGEMINRECT:
        case WM_DPICHANGED:
            return sizeof(RECT);
        case WM_GETDPISCALEDSIZE:
            return sizeof(SIZE);
        case WM_MEASUREITEM:
            return sizeof(MEASUREITEMSTRUCT);
        case WM_DRAWITEM:
            return sizeof(DRAWITEMSTRUCT);
        case WM_NEXTMENU:
            return sizeof(MDINEXTMENU);
        case WM_HELP:
            return sizeof(HELPINFO);
        case W32K_WM_DROPOBJECT:
        case W32K_WM_QUERYDROPOBJECT:
        case W32K_WM_DRAGLOOP:
        case W32K_WM_DRAGSELECT:
        case W32K_WM_DRAGMOVE:
            return sizeof(DROPSTRUCT);
        case SBM_SETSCROLLINFO:
        case SBM_GETSCROLLINFO:
            return sizeof(SCROLLINFO);
        case SBM_GETSCROLLBARINFO:
            return sizeof(SCROLLBARINFO);
        case WM_GETTITLEBARINFOEX:
            return sizeof(TITLEBARINFOEX);
        case CB_GETCOMBOBOXINFO:
            return sizeof(COMBOBOXINFO);
        default:
            return 0;
    }
}
