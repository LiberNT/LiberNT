/*
 * PROJECT:     LiberNT Security Shell Extension
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Security page in the properties of files, folders and drives
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <winnetwk.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <aclapi.h>
#include <atlbase.h>
#include <atlcom.h>
#include <atlstr.h>

#include <initguid.h>
#include <aclui.h>

#include "resource.h"
extern "C"
{
#include "filerights.h"
}

static const CLSID CLSID_SecurityShellExtension =
    { 0x1f2e5c40, 0x9550, 0x11ce, { 0x99, 0xd2, 0x00, 0xaa, 0x00, 0x6e, 0x08, 0x6c } };

#define EVERYTHING_IN (OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE)

static SI_ACCESS g_Access[] =
{
    { &GUID_NULL, FILE_ALL_ACCESS, MAKEINTRESOURCEW(IDS_FULL_CONTROL), SI_ACCESS_GENERAL | EVERYTHING_IN },
    { &GUID_NULL, FILE_GENERIC_READ | FILE_GENERIC_WRITE | FILE_GENERIC_EXECUTE | DELETE, MAKEINTRESOURCEW(IDS_MODIFY),
      SI_ACCESS_GENERAL | EVERYTHING_IN },
    { &GUID_NULL, FILE_GENERIC_READ | FILE_GENERIC_EXECUTE, MAKEINTRESOURCEW(IDS_READ_EXECUTE),
      SI_ACCESS_GENERAL | EVERYTHING_IN },
    { &GUID_NULL, FILE_GENERIC_READ | FILE_GENERIC_EXECUTE, MAKEINTRESOURCEW(IDS_LIST_FOLDER),
      SI_ACCESS_CONTAINER | CONTAINER_INHERIT_ACE },
    { &GUID_NULL, FILE_GENERIC_READ, MAKEINTRESOURCEW(IDS_READ), SI_ACCESS_GENERAL | EVERYTHING_IN },
    { &GUID_NULL, FILE_GENERIC_WRITE & ~READ_CONTROL, MAKEINTRESOURCEW(IDS_WRITE), SI_ACCESS_GENERAL | EVERYTHING_IN },
};
#define DEFAULT_ACCESS 2

class CFileSecurity :
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public ISecurityInformation,
    public ISecurityInformation3
{
private:
    CStringW m_Path;
    CStringW m_Name;
    CStringW m_Server;
    BOOL m_Folder;

    void FindServer()
    {
        WCHAR Drive[] = L"X:", Remote[MAX_PATH] = L"";
        DWORD Length = _countof(Remote);

        if (PathIsUNCW(m_Path))
        {
            m_Server = m_Path;
        }
        else
        {
            Drive[0] = m_Path[0];
            if (GetDriveTypeW(Drive) != DRIVE_REMOTE || WNetGetConnectionW(Drive, Remote, &Length) != NO_ERROR)
                return;
            m_Server = Remote;
        }
        m_Server = m_Server.Mid(2);
        if (m_Server.Find(L'\\') >= 0)
            m_Server = m_Server.Left(m_Server.Find(L'\\'));
    }

public:
    CFileSecurity() : m_Folder(FALSE)
    {
    }

    /* FALSE for what has no permissions, like a file on a FAT drive */
    BOOL Open(PCWSTR Path)
    {
        WCHAR Volume[MAX_PATH];
        DWORD Attributes = GetFileAttributesW(Path), Flags = 0;

        if (Attributes == INVALID_FILE_ATTRIBUTES || !GetVolumePathNameW(Path, Volume, _countof(Volume)) ||
            !GetVolumeInformationW(Volume, NULL, 0, NULL, NULL, &Flags, NULL, 0) || !(Flags & FILE_PERSISTENT_ACLS))
            return FALSE;
        m_Folder = (Attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        m_Path = Path;
        m_Name = PathIsRootW(Path) ? Path : PathFindFileNameW(Path);
        FindServer();
        return TRUE;
    }

    STDMETHOD(GetObjectInformation)(PSI_OBJECT_INFO Info) override
    {
        ZeroMemory(Info, sizeof(*Info));
        Info->dwFlags = SI_EDIT_PERMS | SI_VIEW_ONLY | SI_ADVANCED | (m_Folder ? SI_CONTAINER : 0);
        Info->hInstance = _AtlBaseModule.GetResourceInstance();
        Info->pszServerName = m_Server.IsEmpty() ? NULL : const_cast<LPWSTR>(m_Server.GetString());
        Info->pszObjectName = const_cast<LPWSTR>(m_Name.GetString());
        return S_OK;
    }

    STDMETHOD(GetSecurity)(SECURITY_INFORMATION What, PSECURITY_DESCRIPTOR *Descriptor, BOOL Default) override
    {
        PACL Acl = NULL;
        DWORD Error;

        *Descriptor = NULL;
        if (Default)
            return E_NOTIMPL;
        Error = GetNamedSecurityInfoW(const_cast<LPWSTR>(m_Path.GetString()), SE_FILE_OBJECT, What, NULL, NULL, &Acl, NULL,
                                      Descriptor);
        if (Error == ERROR_SUCCESS && (What & DACL_SECURITY_INFORMATION) && Acl != NULL)
            FileRightsToPage(Acl);
        return HRESULT_FROM_WIN32(Error);
    }

    STDMETHOD(SetSecurity)(SECURITY_INFORMATION What, PSECURITY_DESCRIPTOR Descriptor) override
    {
        SECURITY_DESCRIPTOR_CONTROL Control;
        BOOL Present, Defaulted;
        PACL Acl, Copy = NULL;
        DWORD Revision, Error;

        if (What != DACL_SECURITY_INFORMATION)
            return E_NOTIMPL;
        if (!GetSecurityDescriptorControl(Descriptor, &Control, &Revision) ||
            !GetSecurityDescriptorDacl(Descriptor, &Present, &Acl, &Defaulted))
            return HRESULT_FROM_WIN32(GetLastError());
        if (!Present)
            return E_INVALIDARG;
        if (Acl != NULL)
        {
            Copy = static_cast<PACL>(LocalAlloc(LMEM_FIXED, Acl->AclSize));
            if (Copy == NULL)
                return E_OUTOFMEMORY;
            CopyMemory(Copy, Acl, Acl->AclSize);
            FileRightsFromPage(Copy);
        }
        What |= (Control & SE_DACL_PROTECTED) ? PROTECTED_DACL_SECURITY_INFORMATION : UNPROTECTED_DACL_SECURITY_INFORMATION;
        Error = SetNamedSecurityInfoW(const_cast<LPWSTR>(m_Path.GetString()), SE_FILE_OBJECT, What, NULL, NULL, Copy, NULL);
        LocalFree(Copy);
        return HRESULT_FROM_WIN32(Error);
    }

    STDMETHOD(GetAccessRights)(const GUID *Type, DWORD Flags, PSI_ACCESS *Access, ULONG *Count, ULONG *Default) override
    {
        *Access = g_Access;
        *Count = _countof(g_Access);
        *Default = DEFAULT_ACCESS;
        return S_OK;
    }

    STDMETHOD(MapGeneric)(const GUID *Type, UCHAR *AceFlags, ACCESS_MASK *Mask) override
    {
        static GENERIC_MAPPING Mapping = { FILE_GENERIC_READ, FILE_GENERIC_WRITE, FILE_GENERIC_EXECUTE, FILE_ALL_ACCESS };

        MapGenericMask(Mask, &Mapping);
        return S_OK;
    }

    STDMETHOD(GetInheritTypes)(PSI_INHERIT_TYPE *Types, ULONG *Count) override
    {
        return E_NOTIMPL;
    }

    STDMETHOD(PropertySheetPageCallback)(HWND Window, UINT Message, SI_PAGE_TYPE Page) override
    {
        return S_OK;
    }

    STDMETHOD(GetFullResourceName)(LPWSTR *Name) override
    {
        *Name = const_cast<LPWSTR>(m_Path.GetString());
        return S_OK;
    }

    STDMETHOD(OpenElevatedEditor)(HWND Window, SI_PAGE_TYPE Page) override
    {
        return E_NOTIMPL;
    }

    BEGIN_COM_MAP(CFileSecurity)
        COM_INTERFACE_ENTRY_IID(IID_ISecurityInformation, ISecurityInformation)
        COM_INTERFACE_ENTRY_IID(IID_ISecurityInformation3, ISecurityInformation3)
    END_COM_MAP()
};

class CSecurityShellExtension :
    public CComCoClass<CSecurityShellExtension, &CLSID_SecurityShellExtension>,
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public IShellExtInit,
    public IShellPropSheetExt
{
private:
    CStringW m_Path;

public:
    STDMETHOD(Initialize)(PCIDLIST_ABSOLUTE Folder, IDataObject *Data, HKEY ProgId) override
    {
        FORMATETC Format = { CF_HDROP, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
        STGMEDIUM Medium;
        HRESULT hr;
        HDROP Drop;
        UINT Length, Count;

        m_Path.Empty();
        if (Data == NULL)
            return E_INVALIDARG;
        hr = Data->GetData(&Format, &Medium);
        if (FAILED(hr))
            return hr;
        Drop = static_cast<HDROP>(Medium.hGlobal);
        Count = DragQueryFileW(Drop, 0xffffffff, NULL, 0);
        if (Count == 1)
        {
            Length = DragQueryFileW(Drop, 0, NULL, 0);
            DragQueryFileW(Drop, 0, m_Path.GetBuffer(Length), Length + 1);
            m_Path.ReleaseBuffer();
        }
        ReleaseStgMedium(&Medium);
        /* Several files have no page together, which is no error on Windows 11 */
        return Count == 1 && m_Path.IsEmpty() ? E_FAIL : S_OK;
    }

    STDMETHOD(AddPages)(LPFNADDPROPSHEETPAGE Add, LPARAM Param) override
    {
        CComObject<CFileSecurity> *Security;
        HPROPSHEETPAGE Page = NULL;
        HRESULT hr;

        hr = CComObject<CFileSecurity>::CreateInstance(&Security);
        if (FAILED(hr))
            return hr;
        Security->AddRef();
        if (Security->Open(m_Path))
        {
            Page = CreateSecurityPage(Security);
            if (Page == NULL)
                hr = HRESULT_FROM_WIN32(GetLastError());
            else if (!Add(Page, Param))
            {
                DestroyPropertySheetPage(Page);
                hr = E_FAIL;
            }
        }
        Security->Release();
        return hr;
    }

    STDMETHOD(ReplacePage)(EXPPS PageId, LPFNADDPROPSHEETPAGE Replace, LPARAM Param) override
    {
        return E_NOTIMPL;
    }

    DECLARE_REGISTRY_RESOURCEID(IDR_RSHX32)
    DECLARE_NOT_AGGREGATABLE(CSecurityShellExtension)
    DECLARE_PROTECT_FINAL_CONSTRUCT()

    BEGIN_COM_MAP(CSecurityShellExtension)
        COM_INTERFACE_ENTRY_IID(IID_IShellExtInit, IShellExtInit)
        COM_INTERFACE_ENTRY_IID(IID_IShellPropSheetExt, IShellPropSheetExt)
    END_COM_MAP()
};

BEGIN_OBJECT_MAP(ObjectMap)
    OBJECT_ENTRY(CLSID_SecurityShellExtension, CSecurityShellExtension)
END_OBJECT_MAP()

static CComModule g_Module;

EXTERN_C BOOL WINAPI
DllMain(HINSTANCE Instance, DWORD Reason, LPVOID Reserved)
{
    if (Reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(Instance);
        g_Module.Init(ObjectMap, Instance, NULL);
    }
    else if (Reason == DLL_PROCESS_DETACH)
    {
        g_Module.Term();
    }
    return TRUE;
}

STDAPI
DllCanUnloadNow()
{
    return g_Module.DllCanUnloadNow();
}

STDAPI
DllGetClassObject(REFCLSID Clsid, REFIID Iid, LPVOID *Out)
{
    return g_Module.DllGetClassObject(Clsid, Iid, Out);
}

STDAPI
DllRegisterServer()
{
    return g_Module.DllRegisterServer(FALSE);
}

STDAPI
DllUnregisterServer()
{
    return g_Module.DllUnregisterServer(FALSE);
}
