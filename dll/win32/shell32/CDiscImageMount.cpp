/*
 * PROJECT:     LiberNT shell32
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The mount verb of disc image files
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include "precomp.h"
#include <winioctl.h>
#include <ntddstor.h>
#include <virtdisk.h>

WINE_DEFAULT_DEBUG_CHANNEL(shell);

#define DISCIMAGE_LETTER_WAIT_MS 15000
#define DISCIMAGE_LETTER_POLL_MS 100

typedef struct _DISCIMAGE_MOUNT_JOB
{
    HWND hwnd;
    int nShow;
    BOOL fNoShowUI;
    PWSTR Paths;
} DISCIMAGE_MOUNT_JOB, *PDISCIMAGE_MOUNT_JOB;

static BOOL
DiscImageGetDeviceNumber(_In_z_ PCWSTR Path, _Out_ PSTORAGE_DEVICE_NUMBER Number)
{
    HANDLE Device;
    DWORD Returned;
    BOOL Result;

    Device = CreateFileW(Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (Device == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = DeviceIoControl(Device, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, Number, sizeof(*Number), &Returned, NULL);
    CloseHandle(Device);
    return Result;
}

static WCHAR
DiscImageFindLetter(_In_ const STORAGE_DEVICE_NUMBER *Disk)
{
    STORAGE_DEVICE_NUMBER Number;
    WCHAR Root[] = L"A:\\";
    WCHAR Device[] = L"\\\\.\\A:";
    WCHAR Letter;

    for (Letter = L'A'; Letter <= L'Z'; Letter++)
    {
        Root[0] = Letter;
        Device[4] = Letter;
        if (GetDriveTypeW(Root) != DRIVE_CDROM)
            continue;
        if (!DiscImageGetDeviceNumber(Device, &Number))
            continue;
        if (Number.DeviceType == Disk->DeviceType && Number.DeviceNumber == Disk->DeviceNumber)
            return Letter;
    }
    return 0;
}

static DWORD
DiscImageMount(_In_z_ PCWSTR Path, _Out_ PWCHAR Letter)
{
    VIRTUAL_STORAGE_TYPE StorageType;
    STORAGE_DEVICE_NUMBER Disk;
    WCHAR Physical[MAX_PATH];
    ULONG Size;
    HANDLE Handle = NULL;
    DWORD Error;
    DWORD Waited;

    *Letter = 0;
    StorageType.DeviceId = VIRTUAL_STORAGE_TYPE_DEVICE_ISO;
    StorageType.VendorId = VIRTUAL_STORAGE_TYPE_VENDOR_MICROSOFT;
    Error = OpenVirtualDisk(&StorageType, Path, VIRTUAL_DISK_ACCESS_READ, OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, &Handle);
    if (Error != ERROR_SUCCESS)
        return Error;

    /* An image that is already mounted is opened where it is instead of being mounted again */
    Size = sizeof(Physical);
    Error = GetVirtualDiskPhysicalPath(Handle, &Size, Physical);
    if (Error != ERROR_SUCCESS)
    {
        Error = AttachVirtualDisk(Handle, NULL,
                                  ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY | ATTACH_VIRTUAL_DISK_FLAG_PERMANENT_LIFETIME,
                                  0, NULL, NULL);
        if (Error == ERROR_SUCCESS)
        {
            Size = sizeof(Physical);
            Error = GetVirtualDiskPhysicalPath(Handle, &Size, Physical);
        }
    }
    CloseHandle(Handle);
    if (Error != ERROR_SUCCESS)
        return Error;

    if (!DiscImageGetDeviceNumber(Physical, &Disk))
        return GetLastError();

    for (Waited = 0; Waited < DISCIMAGE_LETTER_WAIT_MS; Waited += DISCIMAGE_LETTER_POLL_MS)
    {
        *Letter = DiscImageFindLetter(&Disk);
        if (*Letter)
            return ERROR_SUCCESS;
        Sleep(DISCIMAGE_LETTER_POLL_MS);
    }

    /* FIXME: an image whose drive gets no letter stays mounted and is reported as not ready */
    return ERROR_NOT_READY;
}

static DWORD CALLBACK
DiscImageMountThreadProc(LPVOID pParam)
{
    PDISCIMAGE_MOUNT_JOB Job = (PDISCIMAGE_MOUNT_JOB)pParam;
    WCHAR Root[] = L"A:\\";
    PCWSTR Path;
    DWORD Error;
    WCHAR Letter;

    for (Path = Job->Paths; *Path; Path += wcslen(Path) + 1)
    {
        Error = DiscImageMount(Path, &Letter);
        if (Error == ERROR_SUCCESS)
        {
            Root[0] = Letter;
            ShellExecuteW(Job->hwnd, NULL, Root, NULL, NULL, Job->nShow);
        }
        else
        {
            ERR("Mounting %S gave %lu\n", Path, Error);
            if (!Job->fNoShowUI)
                SHELL_ErrorBox(Job->hwnd, Error);
        }
    }

    LocalFree(Job->Paths);
    LocalFree(Job);
    return 0;
}

CDiscImageMountCommand::CDiscImageMountCommand() :
    m_nShow(SW_SHOWNORMAL),
    m_fNoShowUI(FALSE)
{
}

HRESULT WINAPI CDiscImageMountCommand::SetKeyState(DWORD grfKeyState)
{
    return S_OK;
}

HRESULT WINAPI CDiscImageMountCommand::SetParameters(LPCWSTR pszParameters)
{
    return S_OK;
}

HRESULT WINAPI CDiscImageMountCommand::SetPosition(POINT pt)
{
    return S_OK;
}

HRESULT WINAPI CDiscImageMountCommand::SetShowWindow(int nShow)
{
    m_nShow = nShow;
    return S_OK;
}

HRESULT WINAPI CDiscImageMountCommand::SetNoShowUI(BOOL fNoShowUI)
{
    m_fNoShowUI = fNoShowUI;
    return S_OK;
}

HRESULT WINAPI CDiscImageMountCommand::SetDirectory(LPCWSTR pszDirectory)
{
    return S_OK;
}

HRESULT WINAPI CDiscImageMountCommand::Execute()
{
    PDISCIMAGE_MOUNT_JOB Job;
    CComPtr<IShellItem> pItem;
    CComHeapPtr<WCHAR> pszPath;
    SIZE_T Length = 1, Used = 0, Count;
    DWORD Items = 0, Index;
    PWSTR Paths, Grown;
    HRESULT hr;

    if (!m_pSelection)
        return E_UNEXPECTED;
    hr = m_pSelection->GetCount(&Items);
    if (FAILED_UNEXPECTEDLY(hr))
        return hr;

    Paths = (PWSTR)LocalAlloc(LPTR, sizeof(WCHAR));
    if (!Paths)
        return E_OUTOFMEMORY;

    for (Index = 0; Index < Items; Index++)
    {
        pItem.Release();
        pszPath.Free();
        hr = m_pSelection->GetItemAt(Index, &pItem);
        if (SUCCEEDED(hr))
            hr = pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszPath);
        if (FAILED_UNEXPECTEDLY(hr))
        {
            LocalFree(Paths);
            return hr;
        }

        Count = wcslen(pszPath) + 1;
        Length += Count;
        Grown = (PWSTR)LocalReAlloc(Paths, Length * sizeof(WCHAR), LMEM_MOVEABLE | LMEM_ZEROINIT);
        if (!Grown)
        {
            LocalFree(Paths);
            return E_OUTOFMEMORY;
        }
        Paths = Grown;
        CopyMemory(Paths + Used, pszPath, Count * sizeof(WCHAR));
        Used += Count;
        Paths[Used] = UNICODE_NULL;
    }

    Job = (PDISCIMAGE_MOUNT_JOB)LocalAlloc(LPTR, sizeof(*Job));
    if (!Job)
    {
        LocalFree(Paths);
        return E_OUTOFMEMORY;
    }
    if (m_pSite)
        IUnknown_GetWindow(m_pSite, &Job->hwnd);
    Job->nShow = m_nShow;
    Job->fNoShowUI = m_fNoShowUI;
    Job->Paths = Paths;

    if (!SHCreateThread(DiscImageMountThreadProc, Job, CTF_COINIT | CTF_PROCESS_REF, NULL))
    {
        hr = HRESULT_FROM_WIN32(GetLastError());
        LocalFree(Paths);
        LocalFree(Job);
        return hr;
    }
    return S_OK;
}

HRESULT WINAPI CDiscImageMountCommand::SetSelection(IShellItemArray *psia)
{
    m_pSelection = psia;
    return S_OK;
}

HRESULT WINAPI CDiscImageMountCommand::GetSelection(REFIID riid, void **ppv)
{
    if (!ppv)
        return E_POINTER;
    *ppv = NULL;
    if (!m_pSelection)
        return E_FAIL;
    return m_pSelection->QueryInterface(riid, ppv);
}

HRESULT WINAPI CDiscImageMountCommand::SetSite(IUnknown *pUnkSite)
{
    m_pSite = pUnkSite;
    return S_OK;
}

HRESULT WINAPI CDiscImageMountCommand::GetSite(REFIID riid, void **ppvSite)
{
    if (!ppvSite)
        return E_POINTER;
    *ppvSite = NULL;
    if (!m_pSite)
        return E_FAIL;
    return m_pSite->QueryInterface(riid, ppvSite);
}
