/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Windows Hypervisor Platform client entry points
 */

#include <windows.h>
#include <winioctl.h>
#include <libernt/whpdevice.h>

#define WHP_HYPERVISOR_PRESENT 0
#define WHP_MAX_EXIT_CONTEXT 4096

static HANDLE
WhpOpenDevice(VOID)
{
    return CreateFileW(LNT_WHP_DEVICE_NAME, GENERIC_READ | GENERIC_WRITE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
}

static HRESULT
WhpRequest(
    HANDLE Partition,
    DWORD Code,
    const VOID *Input,
    DWORD InputSize,
    VOID *Output,
    DWORD OutputSize,
    DWORD *Written)
{
    DWORD Bytes = 0, Error;
    BOOL Success;
    OVERLAPPED Request = {0};

    if (!Partition || Partition == INVALID_HANDLE_VALUE)
        return E_HANDLE;

    Request.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!Request.hEvent)
        return HRESULT_FROM_WIN32(GetLastError());

    Success = DeviceIoControl(Partition, Code, (PVOID)Input, InputSize,
                              Output, OutputSize, &Bytes, &Request);
    if (!Success && GetLastError() == ERROR_IO_PENDING)
        Success = GetOverlappedResult(Partition, &Request, &Bytes, TRUE);
    Error = Success ? ERROR_SUCCESS : GetLastError();
    CloseHandle(Request.hEvent);
    if (!Success)
        return HRESULT_FROM_WIN32(Error);

    if (Written)
        *Written = Bytes;
    return S_OK;
}

HRESULT WINAPI
WHvGetCapability(ULONG Code, VOID *Buffer, ULONG Size, ULONG *Written)
{
    HANDLE Device;
    HRESULT Result;

    if (Written)
        *Written = 0;
    if (!Buffer || !Size)
        return E_INVALIDARG;

    Device = WhpOpenDevice();
    if (Device == INVALID_HANDLE_VALUE)
    {
        DWORD Error = GetLastError();

        if (Code != WHP_HYPERVISOR_PRESENT ||
            (Error != ERROR_FILE_NOT_FOUND && Error != ERROR_PATH_NOT_FOUND))
            return HRESULT_FROM_WIN32(Error);
        if (Size < sizeof(BOOL))
            return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);

        *(BOOL *)Buffer = FALSE;
        if (Written)
            *Written = sizeof(BOOL);
        return S_OK;
    }

    Result = WhpRequest(Device, IOCTL_WHP_CAPABILITY, &Code, sizeof(Code),
                        Buffer, Size, Written);
    CloseHandle(Device);
    return Result;
}

HRESULT WINAPI
WHvCreatePartition(HANDLE *Partition)
{
    HANDLE Device;

    if (!Partition)
        return E_POINTER;
    *Partition = NULL;

    Device = WhpOpenDevice();
    if (Device == INVALID_HANDLE_VALUE)
        return HRESULT_FROM_WIN32(GetLastError());

    *Partition = Device;
    return S_OK;
}

HRESULT WINAPI
WHvSetupPartition(HANDLE Partition)
{
    return WhpRequest(Partition, IOCTL_WHP_SETUP, NULL, 0, NULL, 0, NULL);
}

HRESULT WINAPI
WHvGetPartitionProperty(HANDLE Partition, ULONG Code, VOID *Buffer, ULONG Size, ULONG *Written)
{
    if (Written)
        *Written = 0;
    if (!Buffer || !Size)
        return E_INVALIDARG;
    return WhpRequest(Partition, IOCTL_WHP_GET_PROPERTY, &Code, sizeof(Code), Buffer, Size, Written);
}

HRESULT WINAPI
WHvSetPartitionProperty(HANDLE Partition, ULONG Code, const VOID *Buffer, ULONG Size)
{
    HANDLE Heap = GetProcessHeap();
    ULONG Total = sizeof(LNT_WHP_PROPERTY) + Size;
    LNT_WHP_PROPERTY *Request;
    HRESULT Result;

    if (!Buffer || !Size || Size > LNT_WHP_MAX_PROPERTY)
        return E_INVALIDARG;

    Request = HeapAlloc(Heap, 0, Total);
    if (!Request)
        return E_OUTOFMEMORY;
    Request->Code = Code;
    Request->Size = Size;
    CopyMemory(Request + 1, Buffer, Size);
    Result = WhpRequest(Partition, IOCTL_WHP_PROPERTY, Request, Total, NULL, 0, NULL);
    HeapFree(Heap, 0, Request);
    return Result;
}

HRESULT WINAPI
WHvDeletePartition(HANDLE Partition)
{
    if (!Partition || Partition == INVALID_HANDLE_VALUE)
        return E_HANDLE;
    return CloseHandle(Partition) ? S_OK : HRESULT_FROM_WIN32(GetLastError());
}

HRESULT WINAPI
WHvMapGpaRange(HANDLE Partition, VOID *Source, ULONG64 GuestAddress, ULONG64 Size, ULONG Flags)
{
    LNT_WHP_MAP Request = { GuestAddress, Size, (ULONG_PTR)Source, Flags, 0 };

    if (!Source || !Size)
        return E_INVALIDARG;

    return WhpRequest(Partition, IOCTL_WHP_MAP, &Request, sizeof(Request), NULL, 0, NULL);
}

HRESULT WINAPI
WHvUnmapGpaRange(HANDLE Partition, ULONG64 GuestAddress, ULONG64 Size)
{
    LNT_WHP_MAP Request = { GuestAddress, Size, 0, 0, 0 };

    if (!Size)
        return E_INVALIDARG;

    return WhpRequest(Partition, IOCTL_WHP_UNMAP, &Request, sizeof(Request), NULL, 0, NULL);
}

HRESULT WINAPI
WHvCreateVirtualProcessor(HANDLE Partition, ULONG Index, ULONG Flags)
{
    LNT_WHP_VP Request = { Index, Flags };

    return WhpRequest(Partition, IOCTL_WHP_CREATE_VP, &Request, sizeof(Request), NULL, 0, NULL);
}

HRESULT WINAPI
WHvDeleteVirtualProcessor(HANDLE Partition, ULONG Index)
{
    LNT_WHP_VP Request = { Index, 0 };

    return WhpRequest(Partition, IOCTL_WHP_DELETE_VP, &Request, sizeof(Request), NULL, 0, NULL);
}

HRESULT WINAPI
WHvRunVirtualProcessor(HANDLE Partition, ULONG Index, VOID *Context, ULONG Size)
{
    if (!Context || !Size || Size > WHP_MAX_EXIT_CONTEXT)
        return E_INVALIDARG;

    return WhpRequest(Partition, IOCTL_WHP_RUN_VP, &Index, sizeof(Index), Context, Size, NULL);
}

static HRESULT
WhpRegisters(HANDLE Partition, ULONG Index, const ULONG *Names, ULONG Count,
             const VOID *Input, VOID *Output)
{
    HANDLE Heap = GetProcessHeap();
    LNT_WHP_REGISTERS *Request;
    ULONG NamesSize, ValuesSize, Size, Written;
    PUCHAR Payload;
    HRESULT Result;

    if (!Names || !Count || Count > LNT_WHP_MAX_REGISTERS || (!Input && !Output))
        return E_INVALIDARG;

    NamesSize = Count * sizeof(*Names);
    ValuesSize = Count * LNT_WHP_REGISTER_VALUE_SIZE;
    Size = sizeof(*Request) + NamesSize + (Input ? ValuesSize : 0);
    Request = HeapAlloc(Heap, 0, Size);
    if (!Request)
        return E_OUTOFMEMORY;

    Request->Index = Index;
    Request->Count = Count;
    Payload = (PUCHAR)(Request + 1);
    CopyMemory(Payload, Names, NamesSize);
    if (Input)
        CopyMemory(Payload + NamesSize, Input, ValuesSize);

    Result = WhpRequest(Partition, Input ? IOCTL_WHP_SET_REGS : IOCTL_WHP_GET_REGS,
                        Request, Size, Output, Input ? 0 : ValuesSize, &Written);
    if (SUCCEEDED(Result) && Output && Written != ValuesSize)
        Result = E_UNEXPECTED;
    HeapFree(Heap, 0, Request);
    return Result;
}

HRESULT WINAPI
WHvGetVirtualProcessorRegisters(HANDLE Partition, ULONG Index, const ULONG *Names, ULONG Count, VOID *Values)
{
    return WhpRegisters(Partition, Index, Names, Count, NULL, Values);
}

HRESULT WINAPI
WHvSetVirtualProcessorRegisters(HANDLE Partition, ULONG Index, const ULONG *Names, ULONG Count, const VOID *Values)
{
    return WhpRegisters(Partition, Index, Names, Count, Values, NULL);
}

HRESULT WINAPI
WHvRequestInterrupt(HANDLE Partition, const VOID *Control, ULONG Size)
{
    if (!Control || Size != sizeof(LNT_WHP_INTERRUPT))
        return E_INVALIDARG;

    return WhpRequest(Partition, IOCTL_WHP_INTERRUPT, Control, Size, NULL, 0, NULL);
}

HRESULT WINAPI
WHvTranslateGva(HANDLE Partition, ULONG Index, ULONG64 Address, ULONG Flags,
                VOID *Result, ULONG64 *Physical)
{
    LNT_WHP_TRANSLATE Request = {Address, Index, Flags};
    LNT_WHP_TRANSLATION Reply;
    HRESULT Status;

    if (!Result || !Physical)
        return E_POINTER;
    Status = WhpRequest(Partition, IOCTL_WHP_TRANSLATE, &Request, sizeof(Request),
                        &Reply, sizeof(Reply), NULL);
    if (SUCCEEDED(Status))
    {
        CopyMemory(Result, &Reply, FIELD_OFFSET(LNT_WHP_TRANSLATION, GuestPhysicalAddress));
        *Physical = Reply.GuestPhysicalAddress;
    }
    return Status;
}

HRESULT WINAPI
WHvCancelRunVirtualProcessor(HANDLE Partition, ULONG Index, ULONG Flags)
{
    LNT_WHP_VP Request = {Index, Flags};

    if (Flags)
        return E_INVALIDARG;
    return WhpRequest(Partition, IOCTL_WHP_CANCEL_VP, &Request, sizeof(Request), NULL, 0, NULL);
}
