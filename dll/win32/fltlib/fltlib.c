/*
* PROJECT:         Filesystem Filter Manager library
* LICENSE:         GPL - See COPYING in the top level directory
* FILE:            dll/win32/fltlib/fltlib.c
* PURPOSE:
* PROGRAMMERS:     Ged Murphy (ged.murphy@reactos.org)
*/

#include <stdarg.h>

#define WIN32_NO_STATUS

#include <windef.h>
#include <winbase.h>

#define NTOS_MODE_USER
#include <ndk/iofuncs.h>
#include <ndk/obfuncs.h>
#include <ndk/rtlfuncs.h>
#include <fltuser.h>
#include <fltmgr_shared.h>

/* DATA ****************************************************************************/

static
HRESULT
FilterCommand(_In_z_ LPCWSTR lpFilterName,
              _In_ DWORD Code,
              _Out_opt_ HFILTER *hFilter);

static
DWORD
SendIoctl(_In_ HANDLE Handle,
          _In_ ULONG IoControlCode,
          _In_reads_bytes_opt_(BufferSize) LPVOID lpInBuffer,
          _In_ DWORD BufferSize);


/* PUBLIC FUNCTIONS ****************************************************************/

_Must_inspect_result_
HRESULT
WINAPI
FilterLoad(_In_ LPCWSTR lpFilterName)
{
    return FilterCommand(lpFilterName, IOCTL_FILTER_LOAD, NULL);
}

_Must_inspect_result_
HRESULT
WINAPI
FilterUnload(_In_ LPCWSTR lpFilterName)
{
    return FilterCommand(lpFilterName, IOCTL_FILTER_UNLOAD, NULL);
}

HRESULT
WINAPI
FilterCreate(_In_ LPCWSTR lpFilterName,
             _Outptr_ HFILTER *hFilter)
{
    if (!hFilter)
        return E_INVALIDARG;
    *hFilter = INVALID_HANDLE_VALUE;
    return FilterCommand(lpFilterName, IOCTL_FILTER_CREATE, hFilter);
}

HRESULT
WINAPI
FilterClose(_In_ HFILTER hFilter)
{
    return CloseHandle(hFilter) ? S_OK : HRESULT_FROM_WIN32(GetLastError());
}

HRESULT
WINAPI
FilterGetInformation(_In_ HFILTER hFilter,
                     _In_ FILTER_INFORMATION_CLASS dwInformationClass,
                     _Out_writes_bytes_to_(dwBufferSize, *lpBytesReturned) LPVOID lpBuffer,
                     _In_ DWORD dwBufferSize,
                     _Out_ LPDWORD lpBytesReturned)
{
    DWORD Needed, Bytes;

    if (!lpBytesReturned)
        return E_INVALIDARG;
    *lpBytesReturned = 0;
    if (!DeviceIoControl(hFilter, IOCTL_FILTER_GET_INFO, &dwInformationClass, sizeof(dwInformationClass),
                         &Needed, sizeof(Needed), &Bytes, NULL))
        return HRESULT_FROM_WIN32(GetLastError());
    if (Bytes != sizeof(Needed) || Needed <= sizeof(Needed))
        return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    if (dwBufferSize < Needed)
    {
        *lpBytesReturned = Needed;
        return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    }
    if (!lpBuffer)
        return E_INVALIDARG;
    if (!DeviceIoControl(hFilter, IOCTL_FILTER_GET_INFO, &dwInformationClass, sizeof(dwInformationClass),
                         lpBuffer, Needed, lpBytesReturned, NULL))
        return HRESULT_FROM_WIN32(GetLastError());
    return S_OK;
}


/* PRIVATE FUNCTIONS ****************************************************************/

HRESULT
NtStatusToHResult(_In_ NTSTATUS Status)
{
    HRESULT hr;
    hr = RtlNtStatusToDosError(Status);
    if (hr != ERROR_SUCCESS)
    {
        hr = (ULONG)hr | 0x80070000;
    }
    return hr;
}

static
HRESULT
FilterCommand(_In_z_ LPCWSTR lpFilterName,
              _In_ DWORD Code,
              _Out_opt_ HFILTER *hFilter)
{
    PFILTER_NAME FilterName;
    HANDLE hFltMgr;
    SIZE_T StringLength;
    SIZE_T BufferLength;
    DWORD dwError;

    if (!lpFilterName)
        return E_INVALIDARG;
    StringLength = wcslen(lpFilterName);
    if (StringLength > MAXUSHORT / sizeof(WCHAR))
        return E_INVALIDARG;
    StringLength *= sizeof(WCHAR);

    /* Get a handle to the filter manager */
    hFltMgr = CreateFileW(L"\\\\.\\fltmgr",
                          hFilter ? GENERIC_READ : GENERIC_WRITE,
                          FILE_SHARE_READ | FILE_SHARE_WRITE,
                          NULL,
                          OPEN_EXISTING,
                          FILE_ATTRIBUTE_NORMAL,
                          NULL);
    if (hFltMgr == INVALID_HANDLE_VALUE)
    {
        dwError = GetLastError();
        return HRESULT_FROM_WIN32(dwError);
    }

    /* Calc and allocate a buffer to hold our filter name */
    BufferLength = FIELD_OFFSET(FILTER_NAME, FilterName) + StringLength;
    FilterName = RtlAllocateHeap(GetProcessHeap(),
                                 0,
                                 BufferLength);
    if (FilterName == NULL)
    {
        CloseHandle(hFltMgr);
        return HRESULT_FROM_WIN32(ERROR_OUTOFMEMORY);
    }

    /* Build up the filter name */
    FilterName->Length = (USHORT)StringLength;
    CopyMemory(FilterName->FilterName, lpFilterName, StringLength);

    dwError = SendIoctl(hFltMgr, Code, FilterName, (DWORD)BufferLength);
    RtlFreeHeap(GetProcessHeap(), 0, FilterName);
    if (dwError == ERROR_SUCCESS && hFilter)
        *hFilter = hFltMgr;
    else
        CloseHandle(hFltMgr);

    return HRESULT_FROM_WIN32(dwError);
}

static
DWORD
SendIoctl(_In_ HANDLE Handle,
          _In_ ULONG IoControlCode,
          _In_reads_bytes_opt_(BufferSize) LPVOID lpInBuffer,
          _In_ DWORD BufferSize)
{
    IO_STATUS_BLOCK IoStatusBlock;
    NTSTATUS Status;

    Status = NtDeviceIoControlFile(Handle,
                                   NULL,
                                   NULL,
                                   NULL,
                                   &IoStatusBlock,
                                   IoControlCode,
                                   lpInBuffer,
                                   BufferSize,
                                   NULL,
                                   0);
    if (Status == STATUS_PENDING)
    {
        Status = NtWaitForSingleObject(Handle, FALSE, NULL);
        if (NT_SUCCESS(Status))
        {
            Status = IoStatusBlock.Status;
        }
    }

    return RtlNtStatusToDosError(Status);
}

BOOL
WINAPI
DllMain(_In_ HINSTANCE hinstDLL,
        _In_ DWORD dwReason,
        _In_ LPVOID lpvReserved)
{
    switch (dwReason)
    {
    case DLL_PROCESS_ATTACH:
        DisableThreadLibraryCalls(hinstDLL);
        break;
    }

    return TRUE;
}
