/*
 * PROJECT:     LiberX Diagnostic Tool
 * LICENSE:     LGPL - See COPYING in the top level directory
 * PURPOSE:     Save a diagnostic report from the DxDiag provider
 */

#include "precomp.h"
#include <commdlg.h>
#include <objbase.h>
#include <oleauto.h>
#include <dxdiag.h>
#include <wincon.h>
#include <shlobj.h>
#include <winternl.h>
#include <d3dkmthk.h>

static HRESULT
WriteReportText(HANDLE file, const WCHAR *text)
{
    SIZE_T length = wcslen(text);
    DWORD bytes, written;

    if (length > MAXDWORD / sizeof(*text))
        return HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW);

    bytes = (DWORD)(length * sizeof(*text));
    if (!WriteFile(file, text, bytes, &written, NULL))
        return HRESULT_FROM_WIN32(GetLastError());
    return written == bytes ? S_OK : HRESULT_FROM_WIN32(ERROR_WRITE_FAULT);
}

static HRESULT
WriteDriverModel(HANDLE file, const WCHAR *deviceName)
{
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME open = { 0 };
    D3DKMT_QUERYADAPTERINFO query = { 0 };
    D3DKMT_CLOSEADAPTER close;
    D3DKMT_DRIVERVERSION version = 0;
    WCHAR text[64];
    UINT number;
    NTSTATUS status;
    HRESULT hr;

    if (!*deviceName ||
        FAILED(StringCchCopyW(open.DeviceName, ARRAYSIZE(open.DeviceName), deviceName)) ||
        D3DKMTOpenAdapterFromGdiDisplayName(&open) < 0)
        return S_OK;

    query.hAdapter = open.hAdapter;
    query.Type = KMTQAITYPE_DRIVERVERSION;
    query.pPrivateDriverData = &version;
    query.PrivateDriverDataSize = sizeof(version);
    status = D3DKMTQueryAdapterInfo(&query);
    close.hAdapter = open.hAdapter;
    if (D3DKMTCloseAdapter(&close) < 0 || status < 0)
        return S_OK;

    number = version;
    if (version == KMT_DRIVERVERSION_WDDM_1_1_PRERELEASE ||
        version == KMT_DRIVERVERSION_WDDM_1_1)
        number = 1100;
    if (number % 100 ||
        !((number >= KMT_DRIVERVERSION_WDDM_1_0 && number <= KMT_DRIVERVERSION_WDDM_1_3) ||
          (number >= KMT_DRIVERVERSION_WDDM_2_0 && number <= KMT_DRIVERVERSION_WDDM_3_2)))
        return S_OK;

    hr = StringCchPrintfW(text, ARRAYSIZE(text), L"Driver Model: WDDM %u.%u\r\n",
                          number / 1000, number % 1000 / 100);
    return FAILED(hr) ? hr : WriteReportText(file, text);
}

static HRESULT
WriteReportContainer(HANDLE file, IDxDiagContainer *container, const WCHAR *section,
                     BOOL displayAdapter)
{
    WCHAR name[MAX_PATH], childSection[MAX_PATH];
    DWORD count, index;
    HRESULT hr = S_OK;
    BOOL hasDriverModel = FALSE;

    if (displayAdapter)
    {
        VARIANT model;

        VariantInit(&model);
        hasDriverModel = SUCCEEDED(IDxDiagContainer_GetProp(container, L"szDriverModelEnglish", &model))
                         && V_VT(&model) == VT_BSTR && V_BSTR(&model) && *V_BSTR(&model);
        VariantClear(&model);
    }

    if (*section)
    {
        hr = WriteReportText(file, L"\r\n[");
        if (SUCCEEDED(hr)) hr = WriteReportText(file, section);
        if (SUCCEEDED(hr)) hr = WriteReportText(file, L"]\r\n");
    }

    if (SUCCEEDED(hr))
        hr = IDxDiagContainer_GetNumberOfProps(container, &count);
    for (index = 0; SUCCEEDED(hr) && index < count; ++index)
    {
        VARIANT value;
        VariantInit(&value);
        hr = IDxDiagContainer_EnumPropNames(container, index, name, ARRAYSIZE(name));
        if (SUCCEEDED(hr)) hr = IDxDiagContainer_GetProp(container, name, &value);
        if (SUCCEEDED(hr) && V_VT(&value) != VT_BSTR)
            hr = VariantChangeType(&value, &value, VARIANT_ALPHABOOL, VT_BSTR);
        if (SUCCEEDED(hr))
            hr = WriteReportText(file, hasDriverModel && !wcscmp(name, L"szDriverModelEnglish")
                                 ? L"Driver Model" : name);
        if (SUCCEEDED(hr)) hr = WriteReportText(file, L": ");
        if (SUCCEEDED(hr) && V_BSTR(&value)) hr = WriteReportText(file, V_BSTR(&value));
        if (SUCCEEDED(hr)) hr = WriteReportText(file, L"\r\n");
        if (SUCCEEDED(hr) && displayAdapter && !hasDriverModel && V_BSTR(&value) && !wcscmp(name, L"szDeviceName"))
            hr = WriteDriverModel(file, V_BSTR(&value));
        VariantClear(&value);
    }

    if (SUCCEEDED(hr))
        hr = IDxDiagContainer_GetNumberOfChildContainers(container, &count);
    for (index = 0; SUCCEEDED(hr) && index < count; ++index)
    {
        IDxDiagContainer *child;

        hr = IDxDiagContainer_EnumChildContainerNames(container, index, name, ARRAYSIZE(name));
        if (FAILED(hr))
            break;
        if (*section)
            hr = StringCchPrintfW(childSection, ARRAYSIZE(childSection), L"%ls.%ls", section, name);
        else
            hr = StringCchCopyW(childSection, ARRAYSIZE(childSection), name);
        if (SUCCEEDED(hr)) hr = IDxDiagContainer_GetChildContainer(container, name, &child);
        if (FAILED(hr))
            break;
        hr = WriteReportContainer(file, child, childSection,
                                  !wcscmp(section, L"DxDiag_DisplayDevices"));
        IDxDiagContainer_Release(child);
    }
    return hr;
}

static HRESULT
WriteDiagnosticReport(HANDLE file)
{
    DXDIAG_INIT_PARAMS parameters = { sizeof(parameters), DXDIAG_DX9_SDK_VERSION, FALSE, NULL };
    IDxDiagProvider *provider = NULL;
    IDxDiagContainer *root = NULL;
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    if (FAILED(hr))
        return hr;

    hr = CoCreateInstance(&CLSID_DxDiagProvider, NULL, CLSCTX_INPROC_SERVER,
                          &IID_IDxDiagProvider, (void **)&provider);
    if (SUCCEEDED(hr)) hr = IDxDiagProvider_Initialize(provider, &parameters);
    if (SUCCEEDED(hr)) hr = IDxDiagProvider_GetRootContainer(provider, &root);
    if (SUCCEEDED(hr)) hr = WriteReportText(file, L"\xFEFF" L"LiberX Diagnostic Report\r\n");
    if (SUCCEEDED(hr)) hr = WriteReportContainer(file, root, L"", FALSE);
    if (root) IDxDiagContainer_Release(root);
    if (provider) IDxDiagProvider_Release(provider);
    CoUninitialize();
    return hr;
}

static HRESULT
SaveReportFile(const WCHAR *destination, WORD filenameOffset)
{
    WCHAR directory[MAX_PATH], temporary[MAX_PATH];
    HANDLE file;
    DWORD flags = 0;
    HRESULT hr;

    if (!filenameOffset)
        return HRESULT_FROM_WIN32(ERROR_INVALID_NAME);
    hr = StringCchCopyNW(directory, ARRAYSIZE(directory), destination, filenameOffset);
    if (FAILED(hr))
        return hr;

    if (GetFileAttributesW(destination) != INVALID_FILE_ATTRIBUTES)
        flags = MOVEFILE_REPLACE_EXISTING;
    if (!GetTempFileNameW(directory, L"DXR", 0, temporary))
        return HRESULT_FROM_WIN32(GetLastError());

    file = CreateFileW(temporary, GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        hr = HRESULT_FROM_WIN32(GetLastError());
    else
    {
        hr = WriteDiagnosticReport(file);
        if (SUCCEEDED(hr) && !FlushFileBuffers(file))
            hr = HRESULT_FROM_WIN32(GetLastError());
        CloseHandle(file);
    }

    if (SUCCEEDED(hr) && !MoveFileExW(temporary, destination, flags))
        hr = HRESULT_FROM_WIN32(GetLastError());
    if (FAILED(hr))
        DeleteFileW(temporary);
    return hr;
}

VOID
SaveDiagnosticReport(HWND hwnd)
{
    WCHAR path[MAX_PATH] = L"DxDiag.txt", desktop[MAX_PATH];
    WCHAR title[80], message[256];
    OPENFILENAMEW dialog = { sizeof(dialog) };
    HRESULT hr;
    DWORD error;

    dialog.hwndOwner = hwnd;
    dialog.lpstrFilter = L"Text documents (*.txt)\0*.txt\0";
    dialog.lpstrDefExt = L"txt";
    dialog.lpstrFile = path;
    dialog.nMaxFile = ARRAYSIZE(path);
    if (SUCCEEDED(SHGetFolderPathW(hwnd, CSIDL_DESKTOPDIRECTORY, NULL, SHGFP_TYPE_CURRENT, desktop)))
        dialog.lpstrInitialDir = desktop;
    dialog.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR |
                   OFN_HIDEREADONLY | OFN_EXPLORER;

    if (!GetSaveFileNameW(&dialog))
    {
        if (!CommDlgExtendedError())
            return;
        hr = E_FAIL;
    }
    else
        hr = SaveReportFile(path, dialog.nFileOffset);
    if (SUCCEEDED(hr))
        return;

    error = HRESULT_FACILITY(hr) == FACILITY_WIN32 ? HRESULT_CODE(hr) : ERROR_GEN_FAILURE;
    if (!FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                        NULL, error, 0, message, ARRAYSIZE(message), NULL))
        StringCchCopyW(message, ARRAYSIZE(message), L"Unable to save the diagnostic report.");
    GetWindowTextW(hwnd, title, ARRAYSIZE(title));
    MessageBoxW(hwnd, message, title, MB_OK | MB_ICONERROR);
}
