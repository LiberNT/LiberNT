/*
 * PROJECT:     ReactX Direct3D 9
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Process state and object creation shared by the runtimes built on the Direct3D 9 core
 * COPYRIGHT:   Copyright 2026 Justin Miller <justinmiller100@gmail.com>
 */

#include "d3d9.hpp"

#include <sddl.h>
#include <aclapi.h>

D9Globals D9State;

/* 31 is the one older header version still accepted */
static constexpr UINT D9SdkVersionOld = 31;
static constexpr UINT D9SdkVersionLastRejected = 131;

static constexpr UINT D9SdkDebugFlag = 0x80000000;

static
HANDLE
D9CreateSessionMutex(
    _In_z_ PCWSTR Name)
{
    PSECURITY_DESCRIPTOR Descriptor = nullptr;
    SECURITY_ATTRIBUTES Attributes;
    PSID LowLabel = nullptr;
    HANDLE Mutex;
    ACL* Sacl;
    BYTE SaclBuffer[64];
    DWORD Error = ERROR_INVALID_PARAMETER;

    /* Everyone gets query, synchronize and read control */
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:(A;;0x120001;;;WD)", SDDL_REVISION_1,
                                                              &Descriptor, nullptr))
    {
        return OpenMutexW(SYNCHRONIZE, FALSE, Name);
    }

    Attributes.nLength = sizeof(Attributes);
    Attributes.lpSecurityDescriptor = Descriptor;
    Attributes.bInheritHandle = TRUE;
    Mutex = CreateMutexW(&Attributes, FALSE, Name);
    LocalFree(Descriptor);
    if (Mutex == NULL)
        return OpenMutexW(SYNCHRONIZE, FALSE, Name);

    /* Low integrity processes must be able to wait on it too */
    if (ConvertStringSidToSidW(L"LW", &LowLabel))
    {
        Sacl = reinterpret_cast<ACL*>(SaclBuffer);
        if (InitializeAcl(Sacl, sizeof(SaclBuffer), ACL_REVISION) &&
            AddMandatoryAce(Sacl, ACL_REVISION, 0, SYSTEM_MANDATORY_LABEL_NO_WRITE_UP, LowLabel))
        {
            Error = SetSecurityInfo(Mutex, SE_KERNEL_OBJECT, LABEL_SECURITY_INFORMATION, nullptr, nullptr,
                                    nullptr, Sacl);
        }
        LocalFree(LowLabel);
    }

    if (Error != ERROR_SUCCESS)
    {
        CloseHandle(Mutex);
        return NULL;
    }
    return Mutex;
}

static
HRESULT
D9CreateExclusiveModeMutexes(VOID)
{
    HRESULT hr = S_OK;

    EnterCriticalSection(&D9State.Lock);
    if (D9State.ExclusiveMode == NULL)
    {
        D9State.ExclusiveMode = D9CreateSessionMutex(L"Local\\__DDrawExclMode__");
        D9State.CheckExclusiveMode = D9CreateSessionMutex(L"Local\\__DDrawCheckExclMode__");
        if (D9State.ExclusiveMode == NULL || D9State.CheckExclusiveMode == NULL)
        {
            D9Trace(L"cannot create the exclusive mode mutexes (%lu)", GetLastError());
            if (D9State.ExclusiveMode != NULL)
                CloseHandle(D9State.ExclusiveMode);
            if (D9State.CheckExclusiveMode != NULL)
                CloseHandle(D9State.CheckExclusiveMode);
            D9State.ExclusiveMode = NULL;
            D9State.CheckExclusiveMode = NULL;
            hr = E_FAIL;
        }
    }
    LeaveCriticalSection(&D9State.Lock);
    return hr;
}

static
BOOLEAN
D9IsSdkVersionAccepted(
    _In_ UINT SdkVersion)
{
    UINT Version = SdkVersion & ~D9SdkDebugFlag;

    if (Version == D9SdkVersionOld)
        return TRUE;
    return Version >= D9SdkVersion && (Version == D9SdkVersion || Version > D9SdkVersionLastRejected);
}

HRESULT
D9CreateObject(
    _In_ UINT SdkVersion,
    _In_ BOOLEAN IsEx,
    _Outptr_result_maybenull_ IDirect3D9Ex** Result,
    _In_reads_opt_(OverrideCount) const D3D9ON12_ARGS* Overrides,
    _In_ UINT OverrideCount)
{
    SYSTEM_INFO System = {};
    CHAR Message[256];
    D9Enum* Object;
    HRESULT hr;

    *Result = nullptr;
    if (FAILED(D9CreateExclusiveModeMutexes()))
        return E_OUTOFMEMORY;

    GetNativeSystemInfo(&System);
    if (System.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_IA64)
        return D3DERR_NOTAVAILABLE;

    if (!D9IsSdkVersionAccepted(SdkVersion))
    {
        StringCbPrintfA(Message, sizeof(Message),
                        "\nD3D ERROR: D3D header version mismatch.\n"
                        "The application was compiled against and will only work with D3D_SDK_VERSION (%d), "
                        "but the currently installed runtime is version (%d).\n"
                        "Recompile the application against the appropriate SDK for the installed runtime.\n\n",
                        SdkVersion & ~D9SdkDebugFlag, D9SdkVersion);
        OutputDebugStringA(Message);
        return D3DERR_NOTAVAILABLE;
    }

    Object = new (std::nothrow) D9Enum(SdkVersion, IsEx);
    if (Object == nullptr)
        return E_OUTOFMEMORY;

    hr = Object->Initialize(Overrides, OverrideCount);
    if (FAILED(hr))
    {
        Object->Release();
        return hr;
    }

    /* The extended object needs a display driver of the Vista driver model or later */
    if (IsEx && !D9State.HasWddmDriver)
    {
        D9Trace(L"Direct3DCreate9Ex refused: no display has a WDDM driver");
        Object->Release();
        return D3DERR_NOTAVAILABLE;
    }

    *Result = Object;
    return S_OK;
}

VOID
D9RuntimeAttach(
    _In_ HMODULE Module)
{
    D9State.Module = Module;
    InitializeCriticalSection(&D9State.Lock);
}

VOID
D9RuntimeDetach(VOID)
{
    if (D9State.ExclusiveMode != NULL)
        CloseHandle(D9State.ExclusiveMode);
    if (D9State.CheckExclusiveMode != NULL)
        CloseHandle(D9State.CheckExclusiveMode);
    DeleteCriticalSection(&D9State.Lock);
}
