/*
 * PROJECT:     LiberNT Shell
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     The mount verb of disc and disk image files
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <winioctl.h>
#include <ntddstor.h>
#include <virtdisk.h>

WINE_DEFAULT_DEBUG_CHANNEL(shell);

#define DISC_IMAGE_LETTER_WAIT_MS 10000

static const GUID DiscImageVendorMicrosoft = { 0xEC984AEC, 0xA0F9, 0x47E9, { 0x90, 0x1F, 0x71, 0x41, 0x5A, 0x66, 0x34, 0x5B } };

typedef DWORD (WINAPI *PFN_OPEN_VIRTUAL_DISK)(PVIRTUAL_STORAGE_TYPE, PCWSTR, VIRTUAL_DISK_ACCESS_MASK, OPEN_VIRTUAL_DISK_FLAG,
                                              POPEN_VIRTUAL_DISK_PARAMETERS, PHANDLE);
typedef DWORD (WINAPI *PFN_ATTACH_VIRTUAL_DISK)(HANDLE, PSECURITY_DESCRIPTOR, ATTACH_VIRTUAL_DISK_FLAG, ULONG,
                                                PATTACH_VIRTUAL_DISK_PARAMETERS, LPOVERLAPPED);
typedef DWORD (WINAPI *PFN_GET_VIRTUAL_DISK_PHYSICAL_PATH)(HANDLE, PULONG, PWSTR);
typedef DWORD (WINAPI *PFN_GET_STORAGE_DEPENDENCY_INFORMATION)(HANDLE, GET_STORAGE_DEPENDENCY_FLAG, ULONG,
                                                               PSTORAGE_DEPENDENCY_INFO, PULONG);

static BOOL GetDriveDeviceNumber(WCHAR chDrive, DEVICE_TYPE Type, PULONG pulNumber)
{
    WCHAR szDevice[] = L"\\\\.\\A:";
    STORAGE_DEVICE_NUMBER Number;
    DWORD dwReturned;
    HANDLE hDevice;
    BOOL bResult;

    szDevice[4] = chDrive;
    hDevice = CreateFileW(szDevice, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (hDevice == INVALID_HANDLE_VALUE)
        return FALSE;
    bResult = DeviceIoControl(hDevice, IOCTL_STORAGE_GET_DEVICE_NUMBER, NULL, 0, &Number, sizeof(Number), &dwReturned, NULL);
    CloseHandle(hDevice);
    if (!bResult || Number.DeviceType != Type)
        return FALSE;
    *pulNumber = Number.DeviceNumber;
    return TRUE;
}

static BOOL IsImageDriveType(UINT uDriveType, DEVICE_TYPE Type)
{
    if (Type == FILE_DEVICE_CD_ROM)
        return uDriveType == DRIVE_CDROM;
    return uDriveType == DRIVE_FIXED || uDriveType == DRIVE_REMOVABLE;
}

static WCHAR FindImageDrive(DEVICE_TYPE Type, ULONG ulNumber)
{
    WCHAR szRoot[] = L"A:\\";
    ULONG ulDriveNumber;
    WCHAR chDrive;

    for (chDrive = L'A'; chDrive <= L'Z'; chDrive++)
    {
        szRoot[0] = chDrive;
        if (IsImageDriveType(GetDriveTypeW(szRoot), Type) && GetDriveDeviceNumber(chDrive, Type, &ulDriveNumber) &&
            ulDriveNumber == ulNumber)
        {
            return chDrive;
        }
    }
    return 0;
}

static WCHAR FindMountedDrive(PCWSTR pszImage, ULONG ulDeviceId, PFN_GET_STORAGE_DEPENDENCY_INFORMATION pGetDependency)
{
    union
    {
        STORAGE_DEPENDENCY_INFO Info;
        BYTE Buffer[4096];
    } u;
    WCHAR szRoot[] = L"A:\\", szDevice[] = L"\\\\.\\A:", szMounted[MAX_PATH * 2];
    STORAGE_DEPENDENCY_INFO_TYPE_2 *pEntry;
    DEVICE_TYPE Type = (ulDeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_ISO) ? FILE_DEVICE_CD_ROM : FILE_DEVICE_DISK;
    HANDLE hDevice;
    ULONG ulUsed;
    DWORD dwError;
    WCHAR chDrive;

    for (chDrive = L'A'; chDrive <= L'Z'; chDrive++)
    {
        szRoot[0] = chDrive;
        if (!IsImageDriveType(GetDriveTypeW(szRoot), Type))
            continue;
        szDevice[4] = chDrive;
        hDevice = CreateFileW(szDevice, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (hDevice == INVALID_HANDLE_VALUE)
            continue;
        ZeroMemory(&u, sizeof(u));
        u.Info.Version = STORAGE_DEPENDENCY_INFO_VERSION_2;
        dwError = pGetDependency(hDevice, GET_STORAGE_DEPENDENCY_FLAG_HOST_VOLUMES, sizeof(u), &u.Info, &ulUsed);
        CloseHandle(hDevice);
        if (dwError != ERROR_SUCCESS || u.Info.NumberEntries != 1)
            continue;
        pEntry = &u.Info.Version2Entries[0];
        if (pEntry->VirtualStorageType.DeviceId != ulDeviceId || !pEntry->HostVolumeName || !pEntry->DependentVolumeRelativePath)
            continue;
        if (FAILED(StringCchCopyW(szMounted, _countof(szMounted), pEntry->HostVolumeName)) ||
            FAILED(StringCchCatW(szMounted, _countof(szMounted), pEntry->DependentVolumeRelativePath)))
        {
            continue;
        }
        if (!_wcsicmp(szMounted, pszImage))
            return chDrive;
    }
    return 0;
}

static ULONG GetImageDeviceId(PCWSTR pszPath)
{
    PCWSTR pszExtension = PathFindExtensionW(pszPath);

    if (!_wcsicmp(pszExtension, L".vhd"))
        return VIRTUAL_STORAGE_TYPE_DEVICE_VHD;
    if (!_wcsicmp(pszExtension, L".vhdx"))
        return VIRTUAL_STORAGE_TYPE_DEVICE_VHDX;
    return VIRTUAL_STORAGE_TYPE_DEVICE_ISO;
}

static DWORD OpenImage(PFN_OPEN_VIRTUAL_DISK pOpenVirtualDisk, PCWSTR pszPath, ULONG ulDeviceId, PHANDLE phDisk,
                       ATTACH_VIRTUAL_DISK_FLAG *pFlags)
{
    OPEN_VIRTUAL_DISK_PARAMETERS Parameters;
    VIRTUAL_STORAGE_TYPE Type;
    DWORD dwError;

    Type.DeviceId = ulDeviceId;
    Type.VendorId = DiscImageVendorMicrosoft;
    *pFlags = ATTACH_VIRTUAL_DISK_FLAG_PERMANENT_LIFETIME;
    if (ulDeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_ISO)
    {
        *pFlags = (ATTACH_VIRTUAL_DISK_FLAG)(*pFlags | ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY);
        return pOpenVirtualDisk(&Type, pszPath, (VIRTUAL_DISK_ACCESS_MASK)(VIRTUAL_DISK_ACCESS_ATTACH_RO | VIRTUAL_DISK_ACCESS_GET_INFO),
                                OPEN_VIRTUAL_DISK_FLAG_NONE, NULL, phDisk);
    }

    ZeroMemory(&Parameters, sizeof(Parameters));
    Parameters.Version = OPEN_VIRTUAL_DISK_VERSION_2;
    dwError = pOpenVirtualDisk(&Type, pszPath, VIRTUAL_DISK_ACCESS_NONE, OPEN_VIRTUAL_DISK_FLAG_NONE, &Parameters, phDisk);
    if (dwError != ERROR_ACCESS_DENIED && dwError != ERROR_WRITE_PROTECT)
        return dwError;
    Parameters.Version2.ReadOnly = TRUE;
    *pFlags = (ATTACH_VIRTUAL_DISK_FLAG)(*pFlags | ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY);
    return pOpenVirtualDisk(&Type, pszPath, VIRTUAL_DISK_ACCESS_NONE, OPEN_VIRTUAL_DISK_FLAG_NONE, &Parameters, phDisk);
}

static DWORD MountImage(PCWSTR pszPath, WCHAR *pchDrive)
{
    PFN_OPEN_VIRTUAL_DISK pOpenVirtualDisk;
    PFN_ATTACH_VIRTUAL_DISK pAttachVirtualDisk;
    PFN_GET_VIRTUAL_DISK_PHYSICAL_PATH pGetVirtualDiskPhysicalPath;
    PFN_GET_STORAGE_DEPENDENCY_INFORMATION pGetStorageDependencyInformation;
    WCHAR szImage[MAX_PATH * 2], szPhysical[MAX_PATH];
    ATTACH_VIRTUAL_DISK_FLAG Flags;
    PCWSTR pszPrefix;
    DEVICE_TYPE Type;
    HANDLE hFile, hDisk;
    HMODULE hVirtDisk;
    ULONG ulSize, ulNumber, ulWaited, ulDeviceId;
    SIZE_T cchPrefix;
    DWORD dwError, dwLength;
    WCHAR chDrive = 0;

    hVirtDisk = LoadLibraryW(L"virtdisk.dll");
    if (!hVirtDisk)
        return GetLastError();
    pOpenVirtualDisk = (PFN_OPEN_VIRTUAL_DISK)GetProcAddress(hVirtDisk, "OpenVirtualDisk");
    pAttachVirtualDisk = (PFN_ATTACH_VIRTUAL_DISK)GetProcAddress(hVirtDisk, "AttachVirtualDisk");
    pGetVirtualDiskPhysicalPath = (PFN_GET_VIRTUAL_DISK_PHYSICAL_PATH)GetProcAddress(hVirtDisk, "GetVirtualDiskPhysicalPath");
    pGetStorageDependencyInformation = (PFN_GET_STORAGE_DEPENDENCY_INFORMATION)GetProcAddress(hVirtDisk, "GetStorageDependencyInformation");
    if (!pOpenVirtualDisk || !pAttachVirtualDisk || !pGetVirtualDiskPhysicalPath || !pGetStorageDependencyInformation)
    {
        FreeLibrary(hVirtDisk);
        return ERROR_PROC_NOT_FOUND;
    }

    ulDeviceId = GetImageDeviceId(pszPath);
    if (ulDeviceId == VIRTUAL_STORAGE_TYPE_DEVICE_ISO)
    {
        Type = FILE_DEVICE_CD_ROM;
        pszPrefix = L"\\\\.\\CDROM";
    }
    else
    {
        Type = FILE_DEVICE_DISK;
        pszPrefix = L"\\\\.\\PhysicalDrive";
    }
    cchPrefix = wcslen(pszPrefix);

    hFile = CreateFileW(pszPath, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        NULL, OPEN_EXISTING, 0, NULL);
    if (hFile != INVALID_HANDLE_VALUE)
    {
        dwLength = GetFinalPathNameByHandleW(hFile, szImage, _countof(szImage), FILE_NAME_NORMALIZED | VOLUME_NAME_GUID);
        CloseHandle(hFile);
        if (dwLength && dwLength < _countof(szImage))
            chDrive = FindMountedDrive(szImage, ulDeviceId, pGetStorageDependencyInformation);
    }

    dwError = ERROR_SUCCESS;
    if (!chDrive)
    {
        dwError = OpenImage(pOpenVirtualDisk, pszPath, ulDeviceId, &hDisk, &Flags);
        if (dwError == ERROR_SUCCESS)
        {
            dwError = pAttachVirtualDisk(hDisk, NULL, Flags, 0, NULL, NULL);
            if (dwError == ERROR_SUCCESS)
            {
                ulSize = sizeof(szPhysical);
                dwError = pGetVirtualDiskPhysicalPath(hDisk, &ulSize, szPhysical);
            }
            CloseHandle(hDisk);
        }
        if (dwError == ERROR_SUCCESS)
        {
            if (_wcsnicmp(szPhysical, pszPrefix, cchPrefix) != 0)
            {
                dwError = ERROR_DEV_NOT_EXIST;
            }
            else
            {
                ulNumber = wcstoul(szPhysical + cchPrefix, NULL, 10);
                for (ulWaited = 0; !(chDrive = FindImageDrive(Type, ulNumber)) && ulWaited < DISC_IMAGE_LETTER_WAIT_MS; ulWaited += 50)
                    Sleep(50);
                if (!chDrive)
                    dwError = (Type == FILE_DEVICE_DISK) ? ERROR_UNRECOGNIZED_VOLUME : ERROR_PATH_NOT_FOUND;
            }
        }
    }

    FreeLibrary(hVirtDisk);
    if (dwError == ERROR_SUCCESS)
        *pchDrive = chDrive;
    return dwError;
}

HRESULT CDiscImageMount::MountSelection(IShellItemArray *psia)
{
    CComHeapPtr<WCHAR> pszPath;
    CComPtr<IShellItem> pItem;
    SHELLEXECUTEINFOW sei;
    WCHAR szRoot[] = L"A:\\";
    HWND hwnd = NULL;
    DWORD dwCount = 0, dwIndex, dwError;
    WCHAR chDrive;
    HRESULT hr;

    if (!psia)
        return E_INVALIDARG;
    IUnknown_GetWindow(m_pSite, &hwnd);
    hr = psia->GetCount(&dwCount);
    if (FAILED_UNEXPECTEDLY(hr))
        return hr;

    for (dwIndex = 0; dwIndex < dwCount; dwIndex++)
    {
        pItem.Release();
        pszPath.Free();
        hr = psia->GetItemAt(dwIndex, &pItem);
        if (SUCCEEDED(hr))
            hr = pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszPath);
        if (FAILED(hr))
        {
            dwError = ERROR_FILE_NOT_FOUND;
        }
        else
        {
            dwError = MountImage(pszPath, &chDrive);
        }

        if (dwError != ERROR_SUCCESS)
        {
            ERR("Mounting %S failed: %lu\n", (PCWSTR)pszPath, dwError);
            if (!m_bNoShowUI)
            {
                ShellMessageBoxW(shell32_hInstance, hwnd,
                                 MAKEINTRESOURCEW(dwError == ERROR_UNRECOGNIZED_VOLUME ? IDS_MOUNT_NO_VOLUME_TEXT : IDS_MOUNT_ERROR_TEXT),
                                 MAKEINTRESOURCEW(IDS_MOUNT_ERROR_TITLE), MB_OK | MB_ICONERROR);
            }
            hr = HRESULT_FROM_WIN32(dwError);
            continue;
        }

        szRoot[0] = chDrive;
        ZeroMemory(&sei, sizeof(sei));
        sei.cbSize = sizeof(sei);
        sei.fMask = m_bNoShowUI ? SEE_MASK_FLAG_NO_UI : 0;
        sei.hwnd = hwnd;
        sei.lpFile = szRoot;
        sei.nShow = m_nShow;
        ShellExecuteExW(&sei);
        hr = S_OK;
    }
    return hr;
}

HRESULT WINAPI CDiscImageMount::SetKeyState(DWORD grfKeyState)
{
    return S_OK;
}

HRESULT WINAPI CDiscImageMount::SetParameters(LPCWSTR pszParameters)
{
    return S_OK;
}

HRESULT WINAPI CDiscImageMount::SetPosition(POINT pt)
{
    return S_OK;
}

HRESULT WINAPI CDiscImageMount::SetShowWindow(int nShow)
{
    m_nShow = nShow;
    return S_OK;
}

HRESULT WINAPI CDiscImageMount::SetNoShowUI(BOOL fNoShowUI)
{
    m_bNoShowUI = fNoShowUI;
    return S_OK;
}

HRESULT WINAPI CDiscImageMount::SetDirectory(LPCWSTR pszDirectory)
{
    return S_OK;
}

HRESULT WINAPI CDiscImageMount::Execute()
{
    return MountSelection(m_pSelection);
}

HRESULT WINAPI CDiscImageMount::SetSelection(IShellItemArray *psia)
{
    m_pSelection = psia;
    return S_OK;
}

HRESULT WINAPI CDiscImageMount::GetSelection(REFIID riid, void **ppv)
{
    if (!ppv)
        return E_POINTER;
    *ppv = NULL;
    if (!m_pSelection)
        return E_FAIL;
    return m_pSelection->QueryInterface(riid, ppv);
}

HRESULT WINAPI CDiscImageMount::Initialize(LPCWSTR pszCommandName, IPropertyBag *ppb)
{
    return S_OK;
}

HRESULT WINAPI CDiscImageMount::GetTitle(IShellItemArray *psiItemArray, LPWSTR *ppszName)
{
    WCHAR szTitle[64];

    if (!ppszName)
        return E_POINTER;
    *ppszName = NULL;
    if (!LoadStringW(shell32_hInstance, IDS_MOUNT_VERB, szTitle, _countof(szTitle)))
        return E_FAIL;
    return SHStrDupW(szTitle, ppszName);
}

HRESULT WINAPI CDiscImageMount::GetIcon(IShellItemArray *psiItemArray, LPWSTR *ppszIcon)
{
    if (ppszIcon)
        *ppszIcon = NULL;
    return E_NOTIMPL;
}

HRESULT WINAPI CDiscImageMount::GetToolTip(IShellItemArray *psiItemArray, LPWSTR *ppszInfotip)
{
    if (ppszInfotip)
        *ppszInfotip = NULL;
    return E_NOTIMPL;
}

HRESULT WINAPI CDiscImageMount::GetCanonicalName(GUID *pguidCommandName)
{
    if (!pguidCommandName)
        return E_POINTER;
    *pguidCommandName = CLSID_DiscImageMount;
    return S_OK;
}

HRESULT WINAPI CDiscImageMount::GetState(IShellItemArray *psiItemArray, BOOL fOkToBeSlow, EXPCMDSTATE *pCmdState)
{
    if (!pCmdState)
        return E_POINTER;
    *pCmdState = ECS_ENABLED;
    return S_OK;
}

HRESULT WINAPI CDiscImageMount::Invoke(IShellItemArray *psiItemArray, IBindCtx *pbc)
{
    return MountSelection(psiItemArray);
}

HRESULT WINAPI CDiscImageMount::GetFlags(EXPCMDFLAGS *pFlags)
{
    if (!pFlags)
        return E_POINTER;
    *pFlags = ECF_DEFAULT;
    return S_OK;
}

HRESULT WINAPI CDiscImageMount::EnumSubCommands(IEnumExplorerCommand **ppEnum)
{
    if (ppEnum)
        *ppEnum = NULL;
    return E_NOTIMPL;
}

HRESULT WINAPI CDiscImageMount::SetSite(IUnknown *pUnkSite)
{
    m_pSite = pUnkSite;
    return S_OK;
}

HRESULT WINAPI CDiscImageMount::GetSite(REFIID riid, void **ppvSite)
{
    if (!ppvSite)
        return E_POINTER;
    *ppvSite = NULL;
    if (!m_pSite)
        return E_FAIL;
    return m_pSite->QueryInterface(riid, ppvSite);
}
