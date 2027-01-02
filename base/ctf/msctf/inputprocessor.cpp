/*
 * PROJECT:     ReactOS CTF
 * LICENSE:     LGPL-2.0-or-later (https://spdx.org/licenses/LGPL-2.0-or-later)
 * PURPOSE:     ITfInputProcessorProfiles implementation
 * COPYRIGHT:   Copyright 2009 Aric Stewart, CodeWeavers
 *              Copyright 2025 Katayama Hirofumi MZ <katayama.hirofumi.mz@gmail.com>
 */

#include "precomp.h"

#include <wine/debug.h>
WINE_DEFAULT_DEBUG_CHANNEL(msctf);

////////////////////////////////////////////////////////////////////////////

static BOOL find_user_input_method(_In_ LANGID langid, _Out_ CLSID *pclsid, _Out_ GUID *pguidProfile);

class CInputProcessorProfiles
    : public ITfInputProcessorProfiles
    , public ITfSource
    , public ITfInputProcessorProfileMgr
    // , public ITfInputProcessorProfilesEx
    // , public ITfInputProcessorProfileSubstituteLayout
{
public:
    CInputProcessorProfiles();
    virtual ~CInputProcessorProfiles();

    static HRESULT CreateInstance(IUnknown *pUnkOuter, CInputProcessorProfiles **ppOut);

    // ** IUnknown methods **
    STDMETHODIMP QueryInterface(REFIID iid, LPVOID *ppvObj) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;

    // ** ITfInputProcessorProfiles methods **
    STDMETHODIMP Register(_In_ REFCLSID rclsid) override;
    STDMETHODIMP Unregister(_In_ REFCLSID rclsid) override;
    STDMETHODIMP AddLanguageProfile(
        _In_ REFCLSID rclsid,
        _In_ LANGID langid,
        _In_ REFGUID guidProfile,
        _In_ const WCHAR *pchDesc,
        _In_ ULONG cchDesc,
        _In_ const WCHAR *pchIconFile,
        _In_ ULONG cchFile,
        _In_ ULONG uIconIndex) override;
    STDMETHODIMP RemoveLanguageProfile(
        _In_ REFCLSID rclsid,
        _In_ LANGID langid,
        _In_ REFGUID guidProfile) override;
    STDMETHODIMP EnumInputProcessorInfo(_Out_ IEnumGUID **ppEnum) override;
    STDMETHODIMP GetDefaultLanguageProfile(
        _In_ LANGID langid,
        _In_ REFGUID catid,
        _Out_ CLSID *pclsid,
        _Out_ GUID *pguidProfile) override;
    STDMETHODIMP SetDefaultLanguageProfile(
        _In_ LANGID langid,
        _In_ REFCLSID rclsid,
        _In_ REFGUID guidProfiles) override;
    STDMETHODIMP ActivateLanguageProfile(
        _In_ REFCLSID rclsid,
        _In_ LANGID langid,
        _In_ REFGUID guidProfiles) override;
    STDMETHODIMP GetActiveLanguageProfile(
        _In_ REFCLSID rclsid,
        _Out_ LANGID *plangid,
        _Out_ GUID *pguidProfile) override;
    STDMETHODIMP GetLanguageProfileDescription(
        _In_ REFCLSID rclsid,
        _In_ LANGID langid,
        _In_ REFGUID guidProfile,
        _Out_ BSTR *pbstrProfile) override;
    STDMETHODIMP GetCurrentLanguage(_Out_ LANGID *plangid) override;
    STDMETHODIMP ChangeCurrentLanguage(_In_ LANGID langid) override;
    STDMETHODIMP GetLanguageList(
        _Out_ LANGID **ppLangId,
        _Out_ ULONG *pulCount) override;
    STDMETHODIMP EnumLanguageProfiles(
        _In_ LANGID langid,
        _Out_ IEnumTfLanguageProfiles **ppEnum) override;
    STDMETHODIMP EnableLanguageProfile(
        _In_ REFCLSID rclsid,
        _In_ LANGID langid,
        _In_ REFGUID guidProfile,
        _In_ BOOL fEnable) override;
    STDMETHODIMP IsEnabledLanguageProfile(
        _In_ REFCLSID rclsid,
        _In_ LANGID langid,
        _In_ REFGUID guidProfile,
        _Out_ BOOL *pfEnable) override;
    STDMETHODIMP EnableLanguageProfileByDefault(
        _In_ REFCLSID rclsid,
        _In_ LANGID langid,
        _In_ REFGUID guidProfile,
        _In_ BOOL fEnable) override;
    STDMETHODIMP SubstituteKeyboardLayout(
        _In_ REFCLSID rclsid,
        _In_ LANGID langid,
        _In_ REFGUID guidProfile,
        _In_ HKL hKL) override;

    // ** ITfSource methods **
    STDMETHODIMP AdviseSink(
        _In_ REFIID riid,
        _In_ IUnknown *punk,
        _Out_ DWORD *pdwCookie) override;
    STDMETHODIMP UnadviseSink(_In_ DWORD dwCookie) override;

    // ** ITfInputProcessorProfileMgr methods **
    STDMETHODIMP ActivateProfile(
        _In_ DWORD dwProfileType,
        _In_ LANGID langid,
        _In_ REFCLSID clsid,
        _In_ REFGUID guidProfile,
        _In_ HKL hkl,
        _In_ DWORD dwFlags) override;
    STDMETHODIMP DeactivateProfile(
        _In_ DWORD dwProfileType,
        _In_ LANGID langid,
        _In_ REFCLSID clsid,
        _In_ REFGUID guidProfile,
        _In_ HKL hkl,
        _In_ DWORD dwFlags) override;
    STDMETHODIMP GetProfile(
        _In_ DWORD dwProfileType,
        _In_ LANGID langid,
        _In_ REFCLSID clsid,
        _In_ REFGUID guidProfile,
        _In_ HKL hkl,
        _Out_ TF_INPUTPROCESSORPROFILE *pProfile) override;
    STDMETHODIMP EnumProfiles(
        _In_ LANGID langid,
        _Out_ IEnumTfInputProcessorProfiles **ppEnum) override;
    STDMETHODIMP ReleaseInputProcessor(
        _In_ REFCLSID rclsid,
        _In_ DWORD dwFlags) override;
    STDMETHODIMP RegisterProfile(
        _In_ REFCLSID rclsid,
        _In_ LANGID langid,
        _In_ REFGUID guidProfile,
        _In_ const WCHAR *pchDesc,
        _In_ ULONG cchDesc,
        _In_ const WCHAR *pchIconFile,
        _In_ ULONG cchFile,
        _In_ ULONG uIconIndex,
        _In_ HKL hklsubstitute,
        _In_ DWORD dwPreferredLayout,
        _In_ BOOL bEnabledByDefault,
        _In_ DWORD dwFlags) override;
    STDMETHODIMP UnregisterProfile(
        _In_ REFCLSID rclsid,
        _In_ LANGID langid,
        _In_ REFGUID guidProfile,
        _In_ DWORD dwFlags) override;
    STDMETHODIMP GetActiveProfile(
        _In_ REFGUID catid,
        _Out_ TF_INPUTPROCESSORPROFILE *pProfile) override;

protected:
    LONG m_cRefs;
    LANGID m_currentLanguage;

    LANGID ActiveLanguage() const;
    struct list m_LanguageProfileNotifySink;
};

////////////////////////////////////////////////////////////////////////////

class CProfilesEnumGuid
    : public IEnumGUID
{
public:
    CProfilesEnumGuid();
    virtual ~CProfilesEnumGuid();

    static HRESULT CreateInstance(CProfilesEnumGuid **ppOut);

    // ** IUnknown methods **
    STDMETHODIMP QueryInterface(REFIID iid, LPVOID *ppvObj) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;

    // ** IEnumGUID methods **
    STDMETHODIMP Next(
        _In_ ULONG celt,
        _Out_ GUID *rgelt,
        _Out_ ULONG *pceltFetched) override;
    STDMETHODIMP Skip(_In_ ULONG celt) override;
    STDMETHODIMP Reset() override;
    STDMETHODIMP Clone(_Out_ IEnumGUID **ppenum) override;

protected:
    LONG m_cRefs;
    HKEY m_key;
    DWORD m_next_index;
};

////////////////////////////////////////////////////////////////////////////

class CEnumTfLanguageProfiles
    : public IEnumTfLanguageProfiles
{
public:
    CEnumTfLanguageProfiles(LANGID langid);
    virtual ~CEnumTfLanguageProfiles();

    static HRESULT CreateInstance(LANGID langid, CEnumTfLanguageProfiles **out);

    // ** IUnknown methods **
    STDMETHODIMP QueryInterface(REFIID iid, LPVOID *ppvObj) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;

    // ** IEnumTfLanguageProfiles methods **
    STDMETHODIMP Clone(_Out_ IEnumTfLanguageProfiles **ppEnum) override;
    STDMETHODIMP Next(
        _In_ ULONG ulCount,
        _Out_ TF_LANGUAGEPROFILE *pProfile,
        _Out_ ULONG *pcFetch) override;
    STDMETHODIMP Reset() override;
    STDMETHODIMP Skip(_In_ ULONG ulCount) override;

protected:
    LONG m_cRefs;
    HKEY m_tipkey;
    DWORD m_tip_index;
    WCHAR m_szwCurrentClsid[39];
    HKEY m_langkey;
    DWORD m_lang_index;
    LANGID m_langid;
    ITfCategoryMgr *m_catmgr;

    INT next_LanguageProfile(CLSID clsid, TF_LANGUAGEPROFILE *tflp);
};

////////////////////////////////////////////////////////////////////////////

class CEnumTfInputProcessorProfiles
    : public IEnumTfInputProcessorProfiles
{
public:
    CEnumTfInputProcessorProfiles();
    virtual ~CEnumTfInputProcessorProfiles();

    // ** IUnknown methods **
    STDMETHODIMP QueryInterface(REFIID iid, LPVOID *ppvObj) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;

    // ** IEnumTfInputProcessorProfiles methods **
    STDMETHODIMP Clone(_Out_ IEnumTfInputProcessorProfiles **ppEnum) override;
    STDMETHODIMP Next(
        _In_ ULONG ulCount,
        _Out_ TF_INPUTPROCESSORPROFILE *pProfile,
        _Out_ ULONG *pcFetch) override;
    STDMETHODIMP Reset() override;
    STDMETHODIMP Skip(_In_ ULONG ulCount) override;

    BOOL Add(_In_ const TF_INPUTPROCESSORPROFILE *pProfile);

protected:
    LONG m_cRefs;
    TF_INPUTPROCESSORPROFILE *m_profiles;
    ULONG m_count;
    ULONG m_index;
};

////////////////////////////////////////////////////////////////////////////

////////////////////////////////////////////////////////////////////////////

CInputProcessorProfiles::CInputProcessorProfiles()
    : m_cRefs(1)
    , m_currentLanguage(LOWORD(HandleToUlong(::GetKeyboardLayout(0))))
{
    if (!m_currentLanguage)
        m_currentLanguage = LANGIDFROMLCID(::GetUserDefaultLCID());
    list_init(&m_LanguageProfileNotifySink);
}

CInputProcessorProfiles::~CInputProcessorProfiles()
{
    TRACE("destroying %p\n", this);
    free_sinks(&m_LanguageProfileNotifySink);
}

STDMETHODIMP CInputProcessorProfiles::QueryInterface(REFIID iid, LPVOID *ppvObj)
{
    *ppvObj = NULL;

    if (iid == IID_IUnknown || iid == IID_ITfInputProcessorProfiles)
        *ppvObj = static_cast<ITfInputProcessorProfiles *>(this);
    else if (iid == IID_ITfInputProcessorProfileMgr)
        *ppvObj = static_cast<ITfInputProcessorProfileMgr *>(this);
    else if (iid == IID_ITfSource)
        *ppvObj = static_cast<ITfSource *>(this);

    if (!*ppvObj)
    {
        WARN("unsupported interface: %s\n", debugstr_guid(&iid));
        return E_NOINTERFACE;
    }

    AddRef();
    return S_OK;
}

STDMETHODIMP_(ULONG) CInputProcessorProfiles::AddRef()
{
    return ::InterlockedIncrement(&m_cRefs);
}

STDMETHODIMP_(ULONG) CInputProcessorProfiles::Release()
{
    ULONG ret = ::InterlockedDecrement(&m_cRefs);
    if (!ret)
        delete this;
    return ret;
}

STDMETHODIMP CInputProcessorProfiles::Register(_In_ REFCLSID rclsid)
{
    HKEY tipkey;
    WCHAR buf[39], fullkey[68];

    TRACE("(%p) %s\n", this, debugstr_guid(&rclsid));

    StringFromGUID2(rclsid, buf, _countof(buf));
    StringCchPrintfW(fullkey, _countof(fullkey), L"%s\\%s", szwSystemTIPKey, buf);

    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, fullkey, 0, NULL, 0, KEY_READ | KEY_WRITE, NULL,
                        &tipkey, NULL) != ERROR_SUCCESS)
    {
        return E_FAIL;
    }

    RegCloseKey(tipkey);
    return S_OK;
}

STDMETHODIMP CInputProcessorProfiles::Unregister(_In_ REFCLSID rclsid)
{
    WCHAR buf[39], fullkey[68];

    TRACE("(%p) %s\n", this, debugstr_guid(&rclsid));

    StringFromGUID2(rclsid, buf, _countof(buf));
    StringCchPrintfW(fullkey, _countof(fullkey), L"%s\\%s", szwSystemTIPKey, buf);

    RegDeleteTreeW(HKEY_LOCAL_MACHINE, fullkey);
    RegDeleteTreeW(HKEY_CURRENT_USER, fullkey);
    return S_OK;
}

STDMETHODIMP CInputProcessorProfiles::AddLanguageProfile(
    _In_ REFCLSID rclsid,
    _In_ LANGID langid,
    _In_ REFGUID guidProfile,
    _In_ const WCHAR *pchDesc,
    _In_ ULONG cchDesc,
    _In_ const WCHAR *pchIconFile,
    _In_ ULONG cchFile,
    _In_ ULONG uIconIndex)
{
    HKEY tipkey, fmtkey;
    WCHAR buf[39], fullkey[100];
    DWORD disposition = 0;
    LSTATUS error;

    TRACE("(%p) %s %x %s %s %s %i\n", this, debugstr_guid(&rclsid), langid,
          debugstr_guid(&guidProfile), debugstr_wn(pchDesc, cchDesc),
          debugstr_wn(pchIconFile, cchFile), uIconIndex);

    StringFromGUID2(rclsid, buf, _countof(buf));
    StringCchPrintfW(fullkey, _countof(fullkey), L"%s\\%s", szwSystemTIPKey, buf);

    error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, fullkey, 0, KEY_READ | KEY_WRITE, &tipkey);
    if (error != ERROR_SUCCESS)
        return E_FAIL;

    StringFromGUID2(guidProfile, buf, _countof(buf));
    StringCchPrintfW(fullkey, _countof(fullkey), L"%s\\0x%08x\\%s", L"LanguageProfile", langid, buf);

    error = RegCreateKeyExW(tipkey, fullkey, 0, NULL, 0, KEY_READ | KEY_WRITE,
                            NULL, &fmtkey, &disposition);
    if (error == ERROR_SUCCESS)
    {
        RegSetValueExW(fmtkey, L"Description", 0, REG_SZ, (PBYTE)pchDesc, cchDesc * sizeof(WCHAR));
        RegSetValueExW(fmtkey, L"IconFile", 0, REG_SZ, (PBYTE)pchIconFile, cchFile * sizeof(WCHAR));
        RegSetValueExW(fmtkey, L"IconIndex", 0, REG_DWORD, (PBYTE)&uIconIndex, sizeof(uIconIndex));
        RegCloseKey(fmtkey);
    }
    RegCloseKey(tipkey);

    return (error == ERROR_SUCCESS) ? S_OK : E_FAIL;
}

STDMETHODIMP CInputProcessorProfiles::RemoveLanguageProfile(
    _In_ REFCLSID rclsid,
    _In_ LANGID langid,
    _In_ REFGUID guidProfile)
{
    HKEY tipkey;
    WCHAR buf[39], buf2[39], fullkey[168];

    TRACE("(%p) %s %x %s\n", this, debugstr_guid(&rclsid), langid, debugstr_guid(&guidProfile));

    if (cicIsNullPtr(&rclsid) || cicIsNullPtr(&guidProfile))
        return E_INVALIDARG;

    StringFromGUID2(rclsid, buf, _countof(buf));
    StringCchPrintfW(fullkey, _countof(fullkey), L"%s\\%s", szwSystemTIPKey, buf);
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, fullkey, 0, KEY_READ | KEY_WRITE, &tipkey) != ERROR_SUCCESS)
        return E_FAIL;
    RegCloseKey(tipkey);

    StringFromGUID2(guidProfile, buf2, _countof(buf2));
    StringCchPrintfW(fullkey, _countof(fullkey), L"%s\\%s\\%s\\0x%08x\\%s", szwSystemTIPKey, buf,
                     L"LanguageProfile", langid, buf2);
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, fullkey);
    RegDeleteTreeW(HKEY_CURRENT_USER, fullkey);
    return S_OK;
}

STDMETHODIMP CInputProcessorProfiles::EnumInputProcessorInfo(_Out_ IEnumGUID **ppEnum)
{
    TRACE("(%p) %p\n", this, ppEnum);

    return CProfilesEnumGuid::CreateInstance((CProfilesEnumGuid **)ppEnum);
}

STDMETHODIMP CInputProcessorProfiles::GetDefaultLanguageProfile(
    _In_ LANGID langid,
    _In_ REFGUID catid,
    _Out_ CLSID *pclsid,
    _Out_ GUID *pguidProfile)
{
    WCHAR fullkey[168], buf[39];
    HKEY hKey;
    DWORD count;
    LSTATUS error;

    TRACE("%p) %x %s %p %p\n", this, langid, debugstr_guid(&catid), pclsid, pguidProfile);

    if (cicIsNullPtr(&catid) || !pclsid || !pguidProfile)
        return E_INVALIDARG;

    StringFromGUID2(catid, buf, _countof(buf));
    StringCchPrintfW(fullkey, _countof(fullkey), L"%s\\%s\\0x%08x\\%s", szwSystemCTFKey,
                     L"Assemblies", langid, buf);

    error = RegOpenKeyExW(HKEY_CURRENT_USER, fullkey, 0, KEY_READ | KEY_WRITE, &hKey);
    if (error != ERROR_SUCCESS)
        return S_FALSE;

    count = sizeof(buf);
    error = RegQueryValueExW(hKey, L"Default", 0, NULL, (PBYTE)buf, &count);
    if (error != ERROR_SUCCESS)
    {
        RegCloseKey(hKey);
        return S_FALSE;
    }
    CLSIDFromString(buf, pclsid);

    count = sizeof(buf);
    error = RegQueryValueExW(hKey, L"Profile", 0, NULL, (PBYTE)buf, &count);
    if (error == ERROR_SUCCESS)
        CLSIDFromString(buf, pguidProfile);

    RegCloseKey(hKey);

    return S_OK;
}

STDMETHODIMP CInputProcessorProfiles::SetDefaultLanguageProfile(
    _In_ LANGID langid,
    _In_ REFCLSID rclsid,
    _In_ REFGUID guidProfiles)
{
    WCHAR fullkey[168], buf[39];
    HKEY hKey;
    GUID catid;
    HRESULT hr;
    ITfCategoryMgr *catmgr;
    LSTATUS error;
    static const GUID * tipcats[3] = { &GUID_TFCAT_TIP_KEYBOARD,
                                       &GUID_TFCAT_TIP_SPEECH,
                                       &GUID_TFCAT_TIP_HANDWRITING };

    TRACE("(%p) %x %s %s\n", this, langid, debugstr_guid(&rclsid), debugstr_guid(&guidProfiles));

    if (cicIsNullPtr(&rclsid) || cicIsNullPtr(&guidProfiles))
        return E_INVALIDARG;

    hr = CategoryMgr_Constructor(NULL, (IUnknown**)&catmgr);
    if (FAILED(hr))
        return hr;

    if (catmgr->FindClosestCategory(rclsid, &catid, tipcats, _countof(tipcats)) != S_OK)
        hr = catmgr->FindClosestCategory(rclsid, &catid, NULL, 0);
    catmgr->Release();
    if (FAILED(hr))
        return E_FAIL;

    StringFromGUID2(catid, buf, _countof(buf));
    StringCchPrintfW(fullkey, _countof(fullkey), L"%s\\%s\\0x%08x\\%s", szwSystemCTFKey, L"Assemblies", langid, buf);

    error = RegCreateKeyExW(HKEY_CURRENT_USER, fullkey, 0, NULL, 0, KEY_READ | KEY_WRITE,
                            NULL, &hKey, NULL);
    if (error != ERROR_SUCCESS)
        return E_FAIL;

    StringFromGUID2(rclsid, buf, _countof(buf));
    RegSetValueExW(hKey, L"Default", 0, REG_SZ, (PBYTE)buf, sizeof(buf));
    StringFromGUID2(guidProfiles, buf, _countof(buf));
    RegSetValueExW(hKey, L"Profile", 0, REG_SZ, (PBYTE)buf, sizeof(buf));
    RegCloseKey(hKey);

    return S_OK;
}

STDMETHODIMP CInputProcessorProfiles::ActivateLanguageProfile(
    _In_ REFCLSID rclsid,
    _In_ LANGID langid,
    _In_ REFGUID guidProfiles)
{
    HRESULT hr;
    BOOL enabled;
    TF_LANGUAGEPROFILE LanguageProfile;

    TRACE("(%p) %s %x %s\n", this, debugstr_guid(&rclsid), langid, debugstr_guid(&guidProfiles));

    if (langid != ActiveLanguage())
        return E_INVALIDARG;

    if (get_active_textservice(rclsid, NULL))
    {
        TRACE("Already Active\n");
        return E_FAIL;
    }

    hr = IsEnabledLanguageProfile(rclsid, langid, guidProfiles, &enabled);
    if (FAILED(hr) || !enabled)
    {
        TRACE("Not Enabled\n");
        return E_FAIL;
    }

    LanguageProfile.clsid = rclsid;
    LanguageProfile.langid = langid;
    LanguageProfile.guidProfile = guidProfiles;
    LanguageProfile.fActive = TRUE;
    return add_active_textservice(&LanguageProfile);
}

STDMETHODIMP CInputProcessorProfiles::GetActiveLanguageProfile(
    _In_ REFCLSID rclsid,
    _Out_ LANGID *plangid,
    _Out_ GUID *pguidProfile)
{
    TF_LANGUAGEPROFILE profile;

    TRACE("(%p) %s %p %p\n", this, debugstr_guid(&rclsid), plangid, pguidProfile);

    if (cicIsNullPtr(&rclsid) || !plangid || !pguidProfile)
        return E_INVALIDARG;

    if (get_active_textservice(rclsid, &profile))
    {
        *plangid = profile.langid;
        *pguidProfile = profile.guidProfile;
        return S_OK;
    }
    else
    {
        *pguidProfile = GUID_NULL;
        return S_FALSE;
    }
}

static BOOL
open_language_profile_key(
    _In_ REFCLSID rclsid,
    _In_ LANGID langid,
    _In_ REFGUID guidProfile,
    _In_ REGSAM sam,
    _Out_ HKEY *phKey)
{
    WCHAR buf[39], buf2[39], fullkey[168];

    StringFromGUID2(rclsid, buf, _countof(buf));
    StringFromGUID2(guidProfile, buf2, _countof(buf2));
    StringCchPrintfW(fullkey, _countof(fullkey), L"%s\\%s\\%s\\0x%08x\\%s", szwSystemTIPKey, buf,
                     L"LanguageProfile", langid, buf2);
    return RegOpenKeyExW(HKEY_LOCAL_MACHINE, fullkey, 0, sam, phKey) == ERROR_SUCCESS;
}

STDMETHODIMP CInputProcessorProfiles::GetLanguageProfileDescription(
    _In_ REFCLSID rclsid,
    _In_ LANGID langid,
    _In_ REFGUID guidProfile,
    _Out_ BSTR *pbstrProfile)
{
    HKEY hKey;
    WCHAR szDesc[MAX_PATH];
    DWORD cb = sizeof(szDesc) - sizeof(WCHAR), dwType;
    LSTATUS error;

    TRACE("(%p) %s %x %s %p\n", this, debugstr_guid(&rclsid), langid, debugstr_guid(&guidProfile), pbstrProfile);

    if (!pbstrProfile)
        return E_INVALIDARG;
    *pbstrProfile = NULL;
    if (!open_language_profile_key(rclsid, langid, guidProfile, KEY_READ, &hKey))
        return E_FAIL;
    error = RegQueryValueExW(hKey, L"Description", NULL, &dwType, (BYTE *)szDesc, &cb);
    RegCloseKey(hKey);
    if (error != ERROR_SUCCESS || dwType != REG_SZ)
        return E_FAIL;
    szDesc[cb / sizeof(WCHAR)] = UNICODE_NULL;
    *pbstrProfile = SysAllocString(szDesc);
    return *pbstrProfile ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP CInputProcessorProfiles::GetCurrentLanguage(_Out_ LANGID *plangid)
{
    TRACE("(%p) 0x%x\n", this, m_currentLanguage);

    if (!plangid)
        return E_INVALIDARG;

    *plangid = ActiveLanguage();
    return S_OK;
}

LANGID CInputProcessorProfiles::ActiveLanguage() const
{
    DWORD processId = 0;

    ::GetWindowThreadProcessId(::GetForegroundWindow(), &processId);
    if (processId == ::GetCurrentProcessId())
        return LOWORD(HandleToUlong(::GetKeyboardLayout(0)));
    return m_currentLanguage;
}

STDMETHODIMP CInputProcessorProfiles::ChangeCurrentLanguage(_In_ LANGID langid)
{
    ITfLanguageProfileNotifySink *sink;
    struct list *cursor;

    TF_LANGUAGEPROFILE active;

    TRACE("(%p) %x\n", this, langid);

    if (LOWORD(HandleToUlong(GetKeyboardLayout(0))) != langid)
    {
        HKL ahkl[64], hkl = NULL;
        int c = GetKeyboardLayoutList(_countof(ahkl), ahkl);
        for (int i = 0; i < c && !hkl; ++i)
        {
            if (LOWORD(HandleToUlong(ahkl[i])) == langid)
                hkl = ahkl[i];
        }
        if (!hkl)
            return E_INVALIDARG;
        if (!ActivateKeyboardLayout(hkl, 0))
            return E_FAIL;
    }

    if (m_currentLanguage == langid)
    {
        if (TlsGetValue(g_dwTLSIndex) != NULL)
        {
            CLSID desiredClsid;
            GUID desiredProfile;
            BOOL hasActive = get_active_textservice_by_category(GUID_TFCAT_TIP_KEYBOARD, &active) != FALSE;
            BOOL hasDesired = find_user_input_method(langid, &desiredClsid, &desiredProfile);

            if (hasActive != hasDesired ||
                (hasActive && hasDesired &&
                 (active.clsid != desiredClsid || active.guidProfile != desiredProfile)))
            {
                if (hasActive)
                    deactivate_textservice_by_category(GUID_TFCAT_TIP_KEYBOARD);
                if (hasDesired)
                    activate_default_textservice(langid);
            }
        }
        return S_OK;
    }

    m_currentLanguage = langid;
    if (get_active_textservice_by_category(GUID_TFCAT_TIP_KEYBOARD, &active) && active.langid != langid)
        deactivate_textservice_by_category(GUID_TFCAT_TIP_KEYBOARD);
    activate_default_textservice(langid);

    SINK_FOR_EACH(cursor, &m_LanguageProfileNotifySink, ITfLanguageProfileNotifySink, sink)
    {
        sink->OnLanguageChanged();
    }
    return S_OK;
}

STDMETHODIMP CInputProcessorProfiles::GetLanguageList(
    _Out_ LANGID **ppLangId,
    _Out_ ULONG *pulCount)
{
    HKL *phkl;
    LANGID *plangid;
    INT chkl, ihkl;
    ULONG count = 0, i;

    TRACE("(%p)\n", this);

    chkl = ::GetKeyboardLayoutList(0, NULL);
    phkl = (HKL *)cicMemAlloc(max(chkl, 1) * sizeof(HKL));
    plangid = (LANGID *)CoTaskMemAlloc(max(chkl, 1) * sizeof(LANGID));
    if (!phkl || !plangid)
    {
        cicMemFree(phkl);
        CoTaskMemFree(plangid);
        return E_OUTOFMEMORY;
    }

    chkl = ::GetKeyboardLayoutList(chkl, phkl);
    for (ihkl = 0; ihkl < chkl; ++ihkl)
    {
        LANGID langid = LOWORD(phkl[ihkl]);

        for (i = 0; i < count && plangid[i] != langid; ++i)
            ;
        if (i == count)
            plangid[count++] = langid;
    }
    cicMemFree(phkl);

    *ppLangId = plangid;
    *pulCount = count;
    return S_OK;
}

STDMETHODIMP CInputProcessorProfiles::EnumLanguageProfiles(
    _In_ LANGID langid,
    _Out_ IEnumTfLanguageProfiles **ppEnum)
{
    TRACE("(%p) %x %p\n", this, langid, ppEnum);

    if (!ppEnum)
        return E_INVALIDARG;

    CEnumTfLanguageProfiles *profenum;
    HRESULT hr = CEnumTfLanguageProfiles::CreateInstance(langid, &profenum);
    *ppEnum = static_cast<IEnumTfLanguageProfiles *>(profenum);
    return hr;
}

STDMETHODIMP CInputProcessorProfiles::EnableLanguageProfile(
    _In_ REFCLSID rclsid,
    _In_ LANGID langid,
    _In_ REFGUID guidProfile,
    _In_ BOOL fEnable)
{
    HKEY key;
    WCHAR buf[39], buf2[39], fullkey[168];
    LSTATUS error;

    TRACE("(%p) %s %x %s %i\n", this, debugstr_guid(&rclsid), langid, debugstr_guid(&guidProfile), fEnable);

    StringFromGUID2(rclsid, buf, _countof(buf));
    StringFromGUID2(guidProfile, buf2, _countof(buf2));
    StringCchPrintfW(fullkey, _countof(fullkey), L"%s\\%s\\%s\\0x%08x\\%s", szwSystemTIPKey, buf,
                     L"LanguageProfile", langid, buf2);

    error = RegCreateKeyExW(HKEY_CURRENT_USER, fullkey, 0, NULL, 0, KEY_READ | KEY_WRITE, NULL, &key, NULL);
    if (error != ERROR_SUCCESS)
        return E_FAIL;

    RegSetValueExW(key, L"Enable", 0, REG_DWORD, (LPBYTE)&fEnable, sizeof(fEnable));
    RegCloseKey(key);
    return S_OK;
}

static HRESULT
get_language_profile_enabled(
    _In_ REFCLSID rclsid,
    _In_ LANGID langid,
    _In_ REFGUID guidProfile,
    _Out_ BOOL *pfEnable)
{
    HKEY key;
    WCHAR buf[39], buf2[39], fullkey[168];
    LSTATUS error;
    DWORD dwEnable, count;

    StringFromGUID2(rclsid, buf, _countof(buf));
    StringFromGUID2(guidProfile, buf2, _countof(buf2));
    StringCchPrintfW(fullkey, _countof(fullkey), L"%s\\%s\\%s\\0x%08x\\%s", szwSystemTIPKey,
                     buf, L"LanguageProfile", langid, buf2);

    error = RegOpenKeyExW(HKEY_CURRENT_USER, fullkey, 0, KEY_READ, &key);
    if (error == ERROR_SUCCESS)
    {
        count = sizeof(dwEnable);
        error = RegQueryValueExW(key, L"Enable", 0, NULL, (LPBYTE)&dwEnable, &count);
        RegCloseKey(key);
        if (error == ERROR_SUCCESS)
        {
            *pfEnable = (dwEnable != 0);
            return S_OK;
        }
    }

    error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, fullkey, 0, KEY_READ, &key);
    if (error != ERROR_SUCCESS)
    {
        *pfEnable = TRUE;
        return S_OK;
    }
    count = sizeof(dwEnable);
    error = RegQueryValueExW(key, L"Enable", 0, NULL, (LPBYTE)&dwEnable, &count);
    RegCloseKey(key);
    *pfEnable = (error != ERROR_SUCCESS) || (dwEnable != 0);
    return S_OK;
}

STDMETHODIMP CInputProcessorProfiles::IsEnabledLanguageProfile(
    _In_ REFCLSID rclsid,
    _In_ LANGID langid,
    _In_ REFGUID guidProfile,
    _Out_ BOOL *pfEnable)
{
    TRACE("(%p) %s, %i, %s, %p\n", this, debugstr_guid(&rclsid), langid, debugstr_guid(&guidProfile), pfEnable);

    if (!pfEnable)
        return E_INVALIDARG;

    return get_language_profile_enabled(rclsid, langid, guidProfile, pfEnable);
}

STDMETHODIMP CInputProcessorProfiles::EnableLanguageProfileByDefault(
    _In_ REFCLSID rclsid,
    _In_ LANGID langid,
    _In_ REFGUID guidProfile,
    _In_ BOOL fEnable)
{
    HKEY key;
    WCHAR buf[39], buf2[39], fullkey[168];
    LSTATUS error;

    TRACE("(%p) %s %x %s %i\n", this, debugstr_guid(&rclsid), langid, debugstr_guid(&guidProfile), fEnable);

    StringFromGUID2(rclsid, buf, _countof(buf));
    StringFromGUID2(guidProfile, buf2, _countof(buf2));
    StringCchPrintfW(fullkey, _countof(fullkey), L"%s\\%s\\%s\\0x%08x\\%s", szwSystemTIPKey,
                     buf, L"LanguageProfile", langid, buf2);

    error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, fullkey, 0, KEY_READ | KEY_WRITE, &key);
    if (error != ERROR_SUCCESS)
        return E_FAIL;

    RegSetValueExW(key, L"Enable", 0, REG_DWORD, (PBYTE)&fEnable, sizeof(fEnable));
    RegCloseKey(key);
    return S_OK;
}

STDMETHODIMP CInputProcessorProfiles::SubstituteKeyboardLayout(
    _In_ REFCLSID rclsid,
    _In_ LANGID langid,
    _In_ REFGUID guidProfile,
    _In_ HKL hKL)
{
    HKEY hTipKey, hKey;
    WCHAR szClsid[39], szProfile[39], szSubKey[168], szText[32];
    LSTATUS error;

    TRACE("(%p) %s %x %s %p\n", this, debugstr_guid(&rclsid), langid, debugstr_guid(&guidProfile), hKL);

    if (cicIsNullPtr(&rclsid) || cicIsNullPtr(&guidProfile))
        return E_INVALIDARG;

    StringFromGUID2(rclsid, szClsid, _countof(szClsid));
    StringCchPrintfW(szSubKey, _countof(szSubKey), L"%s\\%s", szwSystemTIPKey, szClsid);
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, szSubKey, 0, KEY_READ | KEY_WRITE, &hTipKey) != ERROR_SUCCESS)
        return E_FAIL;

    StringFromGUID2(guidProfile, szProfile, _countof(szProfile));
    StringCchPrintfW(szSubKey, _countof(szSubKey), L"LanguageProfile\\0x%08x\\%s", langid, szProfile);
    error = RegCreateKeyExW(hTipKey, szSubKey, 0, NULL, 0, KEY_READ | KEY_WRITE, NULL, &hKey, NULL);
    RegCloseKey(hTipKey);
    if (error != ERROR_SUCCESS)
        return E_FAIL;

    StringCchPrintfW(szText, _countof(szText), L"0x%08x", HandleToUlong(hKL));
    error = RegSetValueExW(hKey, L"SubstituteLayout", 0, REG_SZ, (const BYTE *)szText,
                           (DWORD)((wcslen(szText) + 1) * sizeof(WCHAR)));
    RegCloseKey(hKey);
    return (error == ERROR_SUCCESS) ? S_OK : E_FAIL;
}

static void
fill_input_processor_profile(
    _In_ REFCLSID rclsid,
    _In_ LANGID langid,
    _In_ REFGUID guidProfile,
    _Out_ TF_INPUTPROCESSORPROFILE *pProfile)
{
    static const GUID *s_categories[] = { &GUID_TFCAT_TIP_KEYBOARD, &GUID_TFCAT_TIP_SPEECH,
                                          &GUID_TFCAT_TIP_HANDWRITING };
    static const struct
    {
        const GUID *pCategory;
        DWORD dwCaps;
    } s_caps[] = {
        { &GUID_TFCAT_TIPCAP_SECUREMODE, TF_IPP_CAPS_SECUREMODESUPPORT },
        { &GUID_TFCAT_TIPCAP_UIELEMENTENABLED, TF_IPP_CAPS_UIELEMENTENABLED },
        { &GUID_TFCAT_TIPCAP_COMLESS, TF_IPP_CAPS_COMLESSSUPPORT },
    };
    ITfCategoryMgr *pCatMgr = NULL;
    BOOL fEnabled = FALSE;

    ZeroMemory(pProfile, sizeof(*pProfile));
    pProfile->dwProfileType = TF_PROFILETYPE_INPUTPROCESSOR;
    pProfile->langid = langid;
    pProfile->clsid = rclsid;
    pProfile->guidProfile = guidProfile;
    if (SUCCEEDED(CategoryMgr_Constructor(NULL, (IUnknown **)&pCatMgr)))
    {
        GUID catid = GUID_NULL;
        if (pCatMgr->FindClosestCategory(rclsid, &catid, s_categories, _countof(s_categories)) == S_OK)
            pProfile->catid = catid;
        for (const auto &entry : s_caps)
        {
            const GUID *pCategory = entry.pCategory;
            if (pCatMgr->FindClosestCategory(rclsid, &catid, &pCategory, 1) == S_OK && catid == *entry.pCategory)
                pProfile->dwCaps |= entry.dwCaps;
        }
        pCatMgr->Release();
    }
    if (SUCCEEDED(get_language_profile_enabled(rclsid, langid, guidProfile, &fEnabled)) && fEnabled)
        pProfile->dwFlags = TF_IPP_FLAG_ACTIVE | TF_IPP_FLAG_ENABLED;
}

static BOOL
is_installed_layout(_In_ HKL hkl)
{
    INT cLayouts = GetKeyboardLayoutList(0, NULL);
    BOOL fFound = FALSE;
    if (cLayouts <= 0)
        return FALSE;
    HKL *phkls = (HKL *)cicMemAlloc(cLayouts * sizeof(HKL));
    if (!phkls)
        return FALSE;
    cLayouts = GetKeyboardLayoutList(cLayouts, phkls);
    for (INT i = 0; i < cLayouts && !fFound; ++i)
        fFound = (phkls[i] == hkl);
    cicMemFree(phkls);
    return fFound;
}

static void
fill_layout_profile(_In_ HKL hkl, _Out_ TF_INPUTPROCESSORPROFILE *pProfile)
{
    ZeroMemory(pProfile, sizeof(*pProfile));
    pProfile->dwProfileType = TF_PROFILETYPE_KEYBOARDLAYOUT;
    pProfile->langid = LOWORD(HandleToUlong(hkl));
    pProfile->catid = GUID_TFCAT_TIP_KEYBOARD;
    pProfile->hkl = hkl;
    /* TODO: Set TF_IPP_FLAG_ACTIVE and TF_IPP_FLAG_ENABLED as Windows 11 does for layout profiles */
}

static void
add_tip_profiles(_In_ CEnumTfInputProcessorProfiles *pEnum, _In_ LANGID langid, _In_ BOOL fAll)
{
    HKEY hTips;
    WCHAR szClsid[39], szLang[16], szProfile[39], szKey[100];

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, szwSystemTIPKey, 0, KEY_READ, &hTips) != ERROR_SUCCESS)
        return;
    for (DWORD iTip = 0;; ++iTip)
    {
        DWORD cch = _countof(szClsid);
        CLSID clsid;
        HKEY hLangs;
        if (RegEnumKeyExW(hTips, iTip, szClsid, &cch, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        if (FAILED(CLSIDFromString(szClsid, &clsid)))
            continue;
        StringCchPrintfW(szKey, _countof(szKey), L"%s\\LanguageProfile", szClsid);
        if (RegOpenKeyExW(hTips, szKey, 0, KEY_READ, &hLangs) != ERROR_SUCCESS)
            continue;
        for (DWORD iLang = 0;; ++iLang)
        {
            HKEY hProfiles;
            cch = _countof(szLang);
            if (RegEnumKeyExW(hLangs, iLang, szLang, &cch, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
                break;
            LANGID lid = (LANGID)wcstoul(szLang, NULL, 16);
            if (!fAll && lid != langid)
                continue;
            if (RegOpenKeyExW(hLangs, szLang, 0, KEY_READ, &hProfiles) != ERROR_SUCCESS)
                continue;
            for (DWORD iProfile = 0;; ++iProfile)
            {
                TF_INPUTPROCESSORPROFILE profile;
                GUID guidProfile;
                cch = _countof(szProfile);
                if (RegEnumKeyExW(hProfiles, iProfile, szProfile, &cch, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
                    break;
                if (FAILED(CLSIDFromString(szProfile, &guidProfile)))
                    continue;
                fill_input_processor_profile(clsid, lid, guidProfile, &profile);
                pEnum->Add(&profile);
            }
            RegCloseKey(hProfiles);
        }
        RegCloseKey(hLangs);
    }
    RegCloseKey(hTips);
}

STDMETHODIMP CInputProcessorProfiles::ActivateProfile(
    _In_ DWORD dwProfileType,
    _In_ LANGID langid,
    _In_ REFCLSID clsid,
    _In_ REFGUID guidProfile,
    _In_ HKL hkl,
    _In_ DWORD dwFlags)
{
    TRACE("(%p)->(%d %x %s %s %p %x)\n", this, dwProfileType, langid, debugstr_guid(&clsid),
          debugstr_guid(&guidProfile), hkl, dwFlags);

    switch (dwProfileType)
    {
        case TF_PROFILETYPE_INPUTPROCESSOR:
        {
            TF_LANGUAGEPROFILE active;
            if (get_active_textservice(clsid, &active) && active.langid == langid && active.guidProfile == guidProfile)
                return S_OK;
            return ActivateLanguageProfile(clsid, langid, guidProfile);
        }
        case TF_PROFILETYPE_KEYBOARDLAYOUT:
            /* FIXME: Windows 11 also fails an installed layout when the thread has no active thread manager */
            if (!is_installed_layout(hkl))
                return E_FAIL;
            deactivate_textservice_by_category(GUID_TFCAT_TIP_KEYBOARD);
            return ActivateKeyboardLayout(hkl, 0) ? S_OK : E_FAIL;
        default:
            return E_INVALIDARG;
    }
}

STDMETHODIMP CInputProcessorProfiles::DeactivateProfile(
    _In_ DWORD dwProfileType,
    _In_ LANGID langid,
    _In_ REFCLSID clsid,
    _In_ REFGUID guidProfile,
    _In_ HKL hkl,
    _In_ DWORD dwFlags)
{
    TF_LANGUAGEPROFILE active;

    TRACE("(%p)->(%d %x %s %s %p %x)\n", this, dwProfileType, langid, debugstr_guid(&clsid),
          debugstr_guid(&guidProfile), hkl, dwFlags);

    if (dwProfileType == TF_PROFILETYPE_INPUTPROCESSOR && get_active_textservice(clsid, &active) &&
        active.langid == langid && active.guidProfile == guidProfile)
    {
        deactivate_textservice_by_category(active.catid);
    }
    return S_OK;
}

STDMETHODIMP CInputProcessorProfiles::GetProfile(
    _In_ DWORD dwProfileType,
    _In_ LANGID langid,
    _In_ REFCLSID clsid,
    _In_ REFGUID guidProfile,
    _In_ HKL hkl,
    _Out_ TF_INPUTPROCESSORPROFILE *pProfile)
{
    TRACE("(%p)->(%d %x %s %s %p %p)\n", this, dwProfileType, langid, debugstr_guid(&clsid),
          debugstr_guid(&guidProfile), hkl, pProfile);

    if (!pProfile)
        return E_INVALIDARG;

    switch (dwProfileType)
    {
        case TF_PROFILETYPE_INPUTPROCESSOR:
        {
            HKEY hKey;
            if (!open_language_profile_key(clsid, langid, guidProfile, KEY_READ, &hKey))
                return E_FAIL;
            RegCloseKey(hKey);
            fill_input_processor_profile(clsid, langid, guidProfile, pProfile);
            return S_OK;
        }
        case TF_PROFILETYPE_KEYBOARDLAYOUT:
            if (!is_installed_layout(hkl))
                return E_INVALIDARG;
            fill_layout_profile(hkl, pProfile);
            return S_OK;
        default:
            return E_INVALIDARG;
    }
}

STDMETHODIMP CInputProcessorProfiles::EnumProfiles(
    _In_ LANGID langid,
    _Out_ IEnumTfInputProcessorProfiles **ppEnum)
{
    TRACE("(%p)->(%x %p)\n", this, langid, ppEnum);

    if (!ppEnum)
        return E_INVALIDARG;
    *ppEnum = NULL;

    CEnumTfInputProcessorProfiles *pEnum = new(cicNoThrow) CEnumTfInputProcessorProfiles();
    if (!pEnum)
        return E_OUTOFMEMORY;

    INT cLayouts = GetKeyboardLayoutList(0, NULL);
    HKL *phkls = (cLayouts > 0) ? (HKL *)cicMemAlloc(cLayouts * sizeof(HKL)) : NULL;
    if (phkls)
    {
        cLayouts = GetKeyboardLayoutList(cLayouts, phkls);
        for (INT i = 0; i < cLayouts; ++i)
        {
            TF_INPUTPROCESSORPROFILE profile;
            if (langid && LOWORD(HandleToUlong(phkls[i])) != langid)
                continue;
            fill_layout_profile(phkls[i], &profile);
            pEnum->Add(&profile);
        }
        cicMemFree(phkls);
    }
    if (langid)
    {
        add_tip_profiles(pEnum, langid, FALSE);
        add_tip_profiles(pEnum, 0, FALSE);
    }
    else
    {
        add_tip_profiles(pEnum, 0, TRUE);
    }

    *ppEnum = pEnum;
    return S_OK;
}

STDMETHODIMP CInputProcessorProfiles::ReleaseInputProcessor(
    _In_ REFCLSID rclsid,
    _In_ DWORD dwFlags)
{
    TRACE("(%p)->(%s %x)\n", this, debugstr_guid(&rclsid), dwFlags);
    /* TODO: Unload the text service DLL as dwFlags requests */
    return S_OK;
}

STDMETHODIMP CInputProcessorProfiles::RegisterProfile(
    _In_ REFCLSID rclsid,
    _In_ LANGID langid,
    _In_ REFGUID guidProfile,
    _In_ const WCHAR *pchDesc,
    _In_ ULONG cchDesc,
    _In_ const WCHAR *pchIconFile,
    _In_ ULONG cchFile,
    _In_ ULONG uIconIndex,
    _In_ HKL hklsubstitute,
    _In_ DWORD dwPreferredLayout,
    _In_ BOOL bEnabledByDefault,
    _In_ DWORD dwFlags)
{
    HKEY hKey;
    WCHAR buf[39], buf2[39], fullkey[168], szText[MAX_PATH];
    LSTATUS error;
    HRESULT hr;

    TRACE("(%p)->(%s %x %s %s %d %s %u %u %p %x %x %x)\n", this, debugstr_guid(&rclsid), langid,
          debugstr_guid(&guidProfile), debugstr_wn(pchDesc, cchDesc), cchDesc, debugstr_wn(pchIconFile, cchFile),
          cchFile, uIconIndex, hklsubstitute, dwPreferredLayout, bEnabledByDefault, dwFlags);

    if ((cchDesc && !pchDesc) || (cchFile && !pchIconFile))
        return E_INVALIDARG;

    hr = Register(rclsid);
    if (FAILED(hr))
        return hr;

    StringFromGUID2(rclsid, buf, _countof(buf));
    StringFromGUID2(guidProfile, buf2, _countof(buf2));
    StringCchPrintfW(fullkey, _countof(fullkey), L"%s\\%s\\%s\\0x%08x\\%s", szwSystemTIPKey, buf,
                     L"LanguageProfile", langid, buf2);
    error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, fullkey, 0, NULL, 0, KEY_READ | KEY_WRITE, NULL, &hKey, NULL);
    if (error != ERROR_SUCCESS)
        return HRESULT_FROM_WIN32(error);

    StringCchCopyNW(szText, _countof(szText), pchDesc ? pchDesc : L"", cchDesc);
    RegSetValueExW(hKey, L"Description", 0, REG_SZ, (const BYTE *)szText, (wcslen(szText) + 1) * sizeof(WCHAR));
    if (cchFile)
    {
        StringCchCopyNW(szText, _countof(szText), pchIconFile, cchFile);
        RegSetValueExW(hKey, L"IconFile", 0, REG_SZ, (const BYTE *)szText, (wcslen(szText) + 1) * sizeof(WCHAR));
        RegSetValueExW(hKey, L"IconIndex", 0, REG_DWORD, (const BYTE *)&uIconIndex, sizeof(uIconIndex));
    }
    if (hklsubstitute)
    {
        StringCchPrintfW(szText, _countof(szText), L"0x%08x", HandleToUlong(hklsubstitute));
        RegSetValueExW(hKey, L"SubstituteLayout", 0, REG_SZ, (const BYTE *)szText,
                       (wcslen(szText) + 1) * sizeof(WCHAR));
    }
    DWORD dwEnable = !!bEnabledByDefault;
    RegSetValueExW(hKey, L"Enable", 0, REG_DWORD, (const BYTE *)&dwEnable, sizeof(dwEnable));
    /* TODO: Store dwPreferredLayout */
    RegCloseKey(hKey);
    return S_OK;
}

STDMETHODIMP CInputProcessorProfiles::UnregisterProfile(
    _In_ REFCLSID rclsid,
    _In_ LANGID langid,
    _In_ REFGUID guidProfile,
    _In_ DWORD dwFlags)
{
    WCHAR buf[39], buf2[39], fullkey[168];

    TRACE("(%p)->(%s %x %s %x)\n", this, debugstr_guid(&rclsid), langid, debugstr_guid(&guidProfile), dwFlags);

    StringFromGUID2(rclsid, buf, _countof(buf));
    StringFromGUID2(guidProfile, buf2, _countof(buf2));
    StringCchPrintfW(fullkey, _countof(fullkey), L"%s\\%s\\%s\\0x%08x\\%s", szwSystemTIPKey, buf,
                     L"LanguageProfile", langid, buf2);
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, fullkey);
    RegDeleteTreeW(HKEY_CURRENT_USER, fullkey);
    return S_OK;
}

STDMETHODIMP CInputProcessorProfiles::GetActiveProfile(
    _In_ REFGUID catid,
    _Out_ TF_INPUTPROCESSORPROFILE *pProfile)
{
    TF_LANGUAGEPROFILE languageProfile;
    TF_INPUTPROCESSORPROFILE profile = {};

    TRACE("(%p)->(%s %p)\n", this, debugstr_guid(&catid), pProfile);

    if (cicIsNullPtr(&catid) || !pProfile || catid != GUID_TFCAT_TIP_KEYBOARD)
        return E_INVALIDARG;

    profile.catid = catid;
    profile.dwFlags = TF_IPP_FLAG_ACTIVE | TF_IPP_FLAG_ENABLED;
    if (get_active_textservice_by_category(catid, &languageProfile))
    {
        profile.dwProfileType = TF_PROFILETYPE_INPUTPROCESSOR;
        profile.langid = languageProfile.langid;
        profile.clsid = languageProfile.clsid;
        profile.guidProfile = languageProfile.guidProfile;
    }
    else
    {
        profile.hkl = GetKeyboardLayout(0);
        if (!profile.hkl)
            return S_FALSE;

        profile.dwProfileType = TF_PROFILETYPE_KEYBOARDLAYOUT;
        profile.langid = LOWORD(HandleToUlong(profile.hkl));
    }

    *pProfile = profile;
    return S_OK;
}

STDMETHODIMP CInputProcessorProfiles::AdviseSink(
    _In_ REFIID riid,
    _In_ IUnknown *punk,
    _Out_ DWORD *pdwCookie)
{
    TRACE("(%p) %s %p %p\n", this, debugstr_guid(&riid), punk, pdwCookie);

    if (cicIsNullPtr(&riid) || !punk || !pdwCookie)
        return E_INVALIDARG;

    if (riid == IID_ITfLanguageProfileNotifySink)
        return advise_sink(&m_LanguageProfileNotifySink, IID_ITfLanguageProfileNotifySink,
                           COOKIE_MAGIC_IPPSINK, punk, pdwCookie);

    FIXME("(%p) Unhandled Sink: %s\n", this, debugstr_guid(&riid));
    return E_NOTIMPL;
}

STDMETHODIMP CInputProcessorProfiles::UnadviseSink(_In_ DWORD dwCookie)
{
    TRACE("(%p) %x\n", this, dwCookie);

    if (get_Cookie_magic(dwCookie) != COOKIE_MAGIC_IPPSINK)
        return E_INVALIDARG;

    return unadvise_sink(dwCookie);
}

HRESULT CInputProcessorProfiles::CreateInstance(IUnknown *pUnkOuter, CInputProcessorProfiles **ppOut)
{
    if (pUnkOuter)
        return CLASS_E_NOAGGREGATION;

    CInputProcessorProfiles *This = new(cicNoThrow) CInputProcessorProfiles();
    if (!This)
        return E_OUTOFMEMORY;

    *ppOut = This;
    TRACE("returning %p\n", *ppOut);
    return S_OK;
}

////////////////////////////////////////////////////////////////////////////

CProfilesEnumGuid::CProfilesEnumGuid()
    : m_cRefs(1)
    , m_key(NULL)
    , m_next_index(0)
{
}

CProfilesEnumGuid::~CProfilesEnumGuid()
{
    TRACE("destroying %p\n", this);
    RegCloseKey(m_key);
}

STDMETHODIMP CProfilesEnumGuid::QueryInterface(REFIID iid, LPVOID *ppvObj)
{
    *ppvObj = NULL;

    if (iid == IID_IUnknown || iid == IID_IEnumGUID)
        *ppvObj = static_cast<IEnumGUID *>(this);

    if (*ppvObj)
    {
        AddRef();
        return S_OK;
    }

    WARN("unsupported interface: %s\n", debugstr_guid(&iid));
    return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG) CProfilesEnumGuid::AddRef()
{
    return ::InterlockedIncrement(&m_cRefs);
}

STDMETHODIMP_(ULONG) CProfilesEnumGuid::Release()
{
    ULONG ret = ::InterlockedDecrement(&m_cRefs);
    if (!ret)
        delete this;
    return ret;
}

STDMETHODIMP CProfilesEnumGuid::Next(
    _In_ ULONG celt,
    _Out_ GUID *rgelt,
    _Out_ ULONG *pceltFetched)
{
    ULONG fetched = 0;

    TRACE("(%p)\n", this);

    if (!rgelt)
        return E_POINTER;

    if (m_key)
    {
        while (fetched < celt)
        {
            LSTATUS error;
            HRESULT hr;
            WCHAR catid[39];
            DWORD cName = _countof(catid);

            error = RegEnumKeyExW(m_key, m_next_index, catid, &cName, NULL, NULL, NULL, NULL);
            if (error != ERROR_SUCCESS && error != ERROR_MORE_DATA)
                break;

            ++m_next_index;

            hr = CLSIDFromString(catid, rgelt);
            if (FAILED(hr))
                continue;

            ++fetched;
            ++rgelt;
        }
    }

    if (pceltFetched)
        *pceltFetched = fetched;
    return fetched == celt ? S_OK : S_FALSE;
}

STDMETHODIMP CProfilesEnumGuid::Skip(_In_ ULONG celt)
{
    TRACE("(%p)\n", this);
    m_next_index += celt;
    return S_OK;
}

STDMETHODIMP CProfilesEnumGuid::Reset()
{
    TRACE("(%p)\n", this);
    m_next_index = 0;
    return S_OK;
}

STDMETHODIMP CProfilesEnumGuid::Clone(_Out_ IEnumGUID **ppenum)
{
    TRACE("(%p)\n", this);

    if (!ppenum)
        return E_POINTER;

    *ppenum = NULL;

    CProfilesEnumGuid *pEnum;
    HRESULT hr = CProfilesEnumGuid::CreateInstance(&pEnum);
    if (SUCCEEDED(hr))
    {
        pEnum->m_next_index = m_next_index;
        *ppenum = static_cast<IEnumGUID *>(pEnum);
    }

    return hr;
}

HRESULT CProfilesEnumGuid::CreateInstance(CProfilesEnumGuid **ppOut)
{
    CProfilesEnumGuid *This = new(cicNoThrow) CProfilesEnumGuid();
    if (!This)
        return E_OUTOFMEMORY;

    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, szwSystemTIPKey, 0, NULL, 0,
                        KEY_READ | KEY_WRITE, NULL, &This->m_key, NULL) != ERROR_SUCCESS)
    {
        delete This;
        return E_FAIL;
    }

    *ppOut = This;
    TRACE("returning %p\n", *ppOut);
    return S_OK;
}

////////////////////////////////////////////////////////////////////////////

CEnumTfLanguageProfiles::CEnumTfLanguageProfiles(LANGID langid)
    : m_cRefs(1)
    , m_langid(langid)
{
}

CEnumTfLanguageProfiles::~CEnumTfLanguageProfiles()
{
    TRACE("destroying %p\n", this);
    RegCloseKey(m_tipkey);
    if (m_langkey)
        RegCloseKey(m_langkey);
    m_catmgr->Release();
}

HRESULT CEnumTfLanguageProfiles::CreateInstance(LANGID langid, CEnumTfLanguageProfiles **out)
{
    HRESULT hr;
    CEnumTfLanguageProfiles *This = new(cicNoThrow) CEnumTfLanguageProfiles(langid);
    if (!This)
        return E_OUTOFMEMORY;

    hr = CategoryMgr_Constructor(NULL, (IUnknown**)&This->m_catmgr);
    if (FAILED(hr))
    {
        delete This;
        return hr;
    }

    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, szwSystemTIPKey, 0, NULL, 0,
                        KEY_READ | KEY_WRITE, NULL, &This->m_tipkey, NULL) != ERROR_SUCCESS)
    {
        delete This;
        return E_FAIL;
    }

    *out = This;
    TRACE("returning %p\n", *out);
    return S_OK;
}

STDMETHODIMP CEnumTfLanguageProfiles::QueryInterface(REFIID iid, LPVOID *ppvObj)
{
    *ppvObj = NULL;

    if (iid == IID_IUnknown || iid == IID_IEnumTfLanguageProfiles)
        *ppvObj = static_cast<IEnumTfLanguageProfiles *>(this);

    if (*ppvObj)
    {
        AddRef();
        return S_OK;
    }

    WARN("unsupported interface: %s\n", debugstr_guid(&iid));
    return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG) CEnumTfLanguageProfiles::AddRef()
{
    return ::InterlockedIncrement(&m_cRefs);
}

STDMETHODIMP_(ULONG) CEnumTfLanguageProfiles::Release()
{
    ULONG ret = ::InterlockedDecrement(&m_cRefs);
    if (!ret)
        delete this;
    return ret;
}

INT CEnumTfLanguageProfiles::next_LanguageProfile(CLSID clsid, TF_LANGUAGEPROFILE *tflp)
{
    WCHAR fullkey[168], profileid[39];
    LSTATUS error;
    DWORD cName = _countof(profileid);
    GUID profile;

    if (!m_langkey)
    {
        StringCchPrintfW(fullkey, _countof(fullkey), L"%s\\%s\\0x%08x", m_szwCurrentClsid,
                         L"LanguageProfile", m_langid);
        error = RegOpenKeyExW(m_tipkey, fullkey, 0, KEY_READ | KEY_WRITE, &m_langkey);
        if (error != ERROR_SUCCESS)
        {
            m_langkey = NULL;
            return -1;
        }
        m_lang_index = 0;
    }

    error = RegEnumKeyExW(m_langkey, m_lang_index, profileid, &cName, NULL, NULL, NULL, NULL);
    if (error != ERROR_SUCCESS && error != ERROR_MORE_DATA)
    {
        RegCloseKey(m_langkey);
        m_langkey = NULL;
        return -1;
    }
    ++m_lang_index;

    if (tflp)
    {
        static const GUID * tipcats[3] = { &GUID_TFCAT_TIP_KEYBOARD,
                                           &GUID_TFCAT_TIP_SPEECH,
                                           &GUID_TFCAT_TIP_HANDWRITING };
        HRESULT hr = CLSIDFromString(profileid, &profile);
        if (FAILED(hr))
            return 0;

        tflp->clsid = clsid;
        tflp->langid = m_langid;
        tflp->fActive = get_active_textservice(clsid, NULL);
        tflp->guidProfile = profile;
        if (m_catmgr->FindClosestCategory(clsid, &tflp->catid, tipcats, 3) != S_OK)
            m_catmgr->FindClosestCategory(clsid, &tflp->catid, NULL, 0);
    }

    return 1;
}

STDMETHODIMP CEnumTfLanguageProfiles::Next(
    _In_ ULONG ulCount,
    _Out_ TF_LANGUAGEPROFILE *pProfile,
    _Out_ ULONG *pcFetch)
{
    ULONG fetched = 0;

    TRACE("(%p)\n", this);

    if (!pProfile)
        return E_POINTER;

    if (m_tipkey)
    {
        while (fetched < ulCount)
        {
            LSTATUS error;
            HRESULT hr;
            DWORD cName = _countof(m_szwCurrentClsid);
            CLSID clsid;

            if (!m_langkey)
            {
                error = RegEnumKeyExW(m_tipkey, m_tip_index, m_szwCurrentClsid, &cName, NULL, NULL,
                                      NULL, NULL);
                if (error != ERROR_SUCCESS && error != ERROR_MORE_DATA)
                    break;

                ++m_tip_index;
            }

            hr = CLSIDFromString(m_szwCurrentClsid, &clsid);
            if (FAILED(hr))
                continue;

            while (fetched < ulCount)
            {
                INT res = next_LanguageProfile(clsid, pProfile);
                if (res == 1)
                {
                    ++fetched;
                    ++pProfile;
                }
                else if (res == -1)
                {
                    break;
                }
            }
        }
    }

    if (pcFetch)
        *pcFetch = fetched;
    return (fetched == ulCount) ? S_OK : S_FALSE;
}

STDMETHODIMP CEnumTfLanguageProfiles::Skip(_In_ ULONG celt)
{
    FIXME("STUB (%p)\n", this);
    return E_NOTIMPL;
}

STDMETHODIMP CEnumTfLanguageProfiles::Reset()
{
    TRACE("(%p)\n", this);
    m_tip_index = 0;
    if (m_langkey)
        RegCloseKey(m_langkey);
    m_langkey = NULL;
    m_lang_index = 0;
    return S_OK;
}

STDMETHODIMP CEnumTfLanguageProfiles::Clone(_Out_ IEnumTfLanguageProfiles **ppEnum)
{
    TRACE("(%p)\n", this);

    if (!ppEnum)
        return E_POINTER;

    *ppEnum = NULL;

    CEnumTfLanguageProfiles *new_This;
    HRESULT hr = CEnumTfLanguageProfiles::CreateInstance(m_langid, &new_This);
    if (FAILED(hr))
        return hr;

    new_This->m_tip_index = m_tip_index;
    lstrcpynW(new_This->m_szwCurrentClsid, m_szwCurrentClsid, _countof(new_This->m_szwCurrentClsid));

    if (m_langkey)
    {
        WCHAR fullkey[168];
        StringCchPrintfW(fullkey, _countof(fullkey), L"%s\\%s\\0x%08x", m_szwCurrentClsid, L"LanguageProfile", m_langid);
        RegOpenKeyExW(new_This->m_tipkey, fullkey, 0, KEY_READ | KEY_WRITE, &new_This->m_langkey);
        new_This->m_lang_index = m_lang_index;
    }

    *ppEnum = static_cast<IEnumTfLanguageProfiles *>(new_This);
    return hr;
}

////////////////////////////////////////////////////////////////////////////

CEnumTfInputProcessorProfiles::CEnumTfInputProcessorProfiles()
    : m_cRefs(1)
    , m_profiles(NULL)
    , m_count(0)
    , m_index(0)
{
}

CEnumTfInputProcessorProfiles::~CEnumTfInputProcessorProfiles()
{
    cicMemFree(m_profiles);
}

BOOL CEnumTfInputProcessorProfiles::Add(_In_ const TF_INPUTPROCESSORPROFILE *pProfile)
{
    TF_INPUTPROCESSORPROFILE *profiles =
        (TF_INPUTPROCESSORPROFILE *)cicMemReAlloc(m_profiles, (m_count + 1) * sizeof(*profiles));
    if (!profiles)
        return FALSE;
    m_profiles = profiles;
    m_profiles[m_count++] = *pProfile;
    return TRUE;
}

STDMETHODIMP CEnumTfInputProcessorProfiles::QueryInterface(REFIID iid, LPVOID *ppvObj)
{
    if (!ppvObj)
        return E_POINTER;

    *ppvObj = NULL;
    if (iid == IID_IUnknown || iid == IID_IEnumTfInputProcessorProfiles)
        *ppvObj = static_cast<IEnumTfInputProcessorProfiles *>(this);

    if (*ppvObj)
    {
        AddRef();
        return S_OK;
    }

    WARN("unsupported interface: %s\n", debugstr_guid(&iid));
    return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG) CEnumTfInputProcessorProfiles::AddRef()
{
    return ::InterlockedIncrement(&m_cRefs);
}

STDMETHODIMP_(ULONG) CEnumTfInputProcessorProfiles::Release()
{
    ULONG ret = ::InterlockedDecrement(&m_cRefs);
    if (!ret)
        delete this;
    return ret;
}

STDMETHODIMP CEnumTfInputProcessorProfiles::Clone(_Out_ IEnumTfInputProcessorProfiles **ppEnum)
{
    if (!ppEnum)
        return E_INVALIDARG;
    *ppEnum = NULL;
    CEnumTfInputProcessorProfiles *pClone = new(cicNoThrow) CEnumTfInputProcessorProfiles();
    if (!pClone)
        return E_OUTOFMEMORY;
    for (ULONG i = 0; i < m_count; ++i)
    {
        if (!pClone->Add(&m_profiles[i]))
        {
            pClone->Release();
            return E_OUTOFMEMORY;
        }
    }
    pClone->m_index = m_index;
    *ppEnum = pClone;
    return S_OK;
}

STDMETHODIMP CEnumTfInputProcessorProfiles::Next(
    _In_ ULONG ulCount,
    _Out_ TF_INPUTPROCESSORPROFILE *pProfile,
    _Out_ ULONG *pcFetch)
{
    ULONG fetched = 0;

    if (!pProfile && ulCount && m_index < m_count)
        return E_INVALIDARG;
    while (fetched < ulCount && m_index < m_count)
        pProfile[fetched++] = m_profiles[m_index++];
    if (pcFetch)
        *pcFetch = fetched;
    return (fetched == ulCount) ? S_OK : S_FALSE;
}

STDMETHODIMP CEnumTfInputProcessorProfiles::Reset()
{
    m_index = 0;
    return S_OK;
}

STDMETHODIMP CEnumTfInputProcessorProfiles::Skip(_In_ ULONG ulCount)
{
    if (ulCount > m_count - m_index)
    {
        m_index = m_count;
        return S_FALSE;
    }
    m_index += ulCount;
    return S_OK;
}

////////////////////////////////////////////////////////////////////////////

EXTERN_C
HRESULT InputProcessorProfiles_Constructor(IUnknown *pUnkOuter, IUnknown **ppOut)
{
    return CInputProcessorProfiles::CreateInstance(pUnkOuter, (CInputProcessorProfiles **)ppOut);
}

static BOOL
parse_input_method(_In_ LPCWSTR psz, _Out_ LANGID *plangid, _Out_ CLSID *pclsid, _Out_ GUID *pguidProfile)
{
    WCHAR buf[39];
    LPWSTR end;
    ULONG langid = wcstoul(psz, &end, 16);
    if (end == psz || *end != L':' || langid > 0xFFFF)
        return FALSE;
    psz = end + 1;
    if (wcslen(psz) != 76 || psz[0] != L'{' || psz[38] != L'{')
        return FALSE;
    StringCchCopyNW(buf, _countof(buf), psz, 38);
    if (FAILED(CLSIDFromString(buf, pclsid)))
        return FALSE;
    StringCchCopyNW(buf, _countof(buf), psz + 38, 38);
    if (FAILED(CLSIDFromString(buf, pguidProfile)))
        return FALSE;
    *plangid = (LANGID)langid;
    return TRUE;
}

struct USER_TIP_ENTRY
{
    CLSID clsid;
    GUID guidProfile;
    DWORD order;
};

static BOOL
find_tip_in_list(
    _In_reads_(cTips) const USER_TIP_ENTRY *pTips,
    _In_ UINT cTips,
    _In_ REFCLSID clsid,
    _In_ REFGUID guidProfile)
{
    assert(pTips != NULL);
    for (UINT i = 0; i < cTips; ++i)
    {
        if (IsEqualCLSID(pTips[i].clsid, clsid) && IsEqualGUID(pTips[i].guidProfile, guidProfile))
            return TRUE;
    }
    return FALSE;
}

static BOOL
find_default_assembly_tip(
    _In_ LANGID langid,
    _In_reads_(cTips) const USER_TIP_ENTRY *pTips,
    _In_ UINT cTips,
    _Out_ CLSID *pclsid,
    _Out_ GUID *pguidProfile)
{
    WCHAR szCatid[39], szGuid[39], szKey[168];
    DWORD cb, dwType;
    CLSID clsid;
    GUID guidProfile;
    HKEY hKey;
    BOOL bFound = FALSE;

    StringFromGUID2(GUID_TFCAT_TIP_KEYBOARD, szCatid, _countof(szCatid));
    StringCchPrintfW(szKey, _countof(szKey), L"%s\\Assemblies\\0x%08x\\%s", szwSystemCTFKey, langid, szCatid);
    if (RegOpenKeyExW(HKEY_CURRENT_USER, szKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
        return FALSE;

    cb = sizeof(szGuid);
    ZeroMemory(szGuid, sizeof(szGuid));
    if (RegQueryValueExW(hKey, L"Default", NULL, &dwType, (LPBYTE)szGuid, &cb) == ERROR_SUCCESS &&
        dwType == REG_SZ && SUCCEEDED(CLSIDFromString(szGuid, &clsid)))
    {
        cb = sizeof(szGuid);
        ZeroMemory(szGuid, sizeof(szGuid));
        if (RegQueryValueExW(hKey, L"Profile", NULL, &dwType, (LPBYTE)szGuid, &cb) == ERROR_SUCCESS &&
            dwType == REG_SZ && SUCCEEDED(CLSIDFromString(szGuid, &guidProfile)) &&
            find_tip_in_list(pTips, cTips, clsid, guidProfile))
        {
            *pclsid = clsid;
            *pguidProfile = guidProfile;
            bFound = TRUE;
        }
    }
    RegCloseKey(hKey);
    return bFound;
}

static BOOL
find_sorted_tip(
    _In_ LANGID langid,
    _In_reads_(cTips) const USER_TIP_ENTRY *pTips,
    _In_ UINT cTips,
    _Out_ CLSID *pclsid,
    _Out_ GUID *pguidProfile)
{
    WCHAR szCatid[39], szGuid[39], szName[16], szKey[168];
    HKEY hKey, hItem;
    BOOL bFound = FALSE;

    StringFromGUID2(GUID_TFCAT_TIP_KEYBOARD, szCatid, _countof(szCatid));
    StringCchPrintfW(szKey, _countof(szKey), L"%s\\SortOrder\\AssemblyItem\\0x%08x\\%s",
                     szwSystemCTFKey, langid, szCatid);
    if (RegOpenKeyExW(HKEY_CURRENT_USER, szKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
        return FALSE;

    for (UINT i = 0; !bFound && i < 64; ++i)
    {
        DWORD cb, dwType;
        CLSID clsid;
        GUID guidProfile;

        StringCchPrintfW(szName, _countof(szName), L"%08u", i);
        if (RegOpenKeyExW(hKey, szName, 0, KEY_READ, &hItem) != ERROR_SUCCESS)
            break;
        cb = sizeof(szGuid);
        ZeroMemory(szGuid, sizeof(szGuid));
        if (RegQueryValueExW(hItem, L"CLSID", NULL, &dwType, (LPBYTE)szGuid, &cb) == ERROR_SUCCESS &&
            dwType == REG_SZ && SUCCEEDED(CLSIDFromString(szGuid, &clsid)))
        {
            cb = sizeof(szGuid);
            ZeroMemory(szGuid, sizeof(szGuid));
            if (RegQueryValueExW(hItem, L"Profile", NULL, &dwType, (LPBYTE)szGuid, &cb) == ERROR_SUCCESS &&
                dwType == REG_SZ && SUCCEEDED(CLSIDFromString(szGuid, &guidProfile)) &&
                find_tip_in_list(pTips, cTips, clsid, guidProfile))
            {
                *pclsid = clsid;
                *pguidProfile = guidProfile;
                bFound = TRUE;
            }
        }
        RegCloseKey(hItem);
    }
    RegCloseKey(hKey);
    return bFound;
}

static BOOL
find_user_input_method(_In_ LANGID langid, _Out_ CLSID *pclsid, _Out_ GUID *pguidProfile)
{
    USER_TIP_ENTRY aTips[64];
    UINT cTips = 0, iBest = 0;
    HKEY hUserProfile;
    WCHAR name[MAX_PATH], prefix[6];
    DWORD cb, dwType;
    LANGID found;

    assert(pclsid != NULL);
    assert(pguidProfile != NULL);

    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\International\\User Profile", 0, KEY_READ,
                      &hUserProfile) != ERROR_SUCCESS)
        return FALSE;

    StringCchPrintfW(prefix, _countof(prefix), L"%04X:", langid);

    cb = sizeof(name);
    ZeroMemory(name, sizeof(name));
    if (RegQueryValueExW(hUserProfile, L"InputMethodOverride", NULL, &dwType, (LPBYTE)name, &cb) == ERROR_SUCCESS &&
        dwType == REG_SZ)
    {
        name[_countof(name) - 1] = UNICODE_NULL;
        if (parse_input_method(name, &found, pclsid, pguidProfile))
        {
            BOOL fOverrideEnabled = FALSE;
            if (found == langid &&
                SUCCEEDED(get_language_profile_enabled(*pclsid, langid, *pguidProfile, &fOverrideEnabled)) &&
                fOverrideEnabled)
            {
                RegCloseKey(hUserProfile);
                return TRUE;
            }
        }
        else if (!_wcsnicmp(name, prefix, 5))
        {
            RegCloseKey(hUserProfile);
            return FALSE;
        }
    }

    WCHAR subkey[LOCALE_NAME_MAX_LENGTH + 1];
    for (DWORD index = 0;; ++index)
    {
        DWORD cchSubkey = _countof(subkey);
        HKEY hLang;
        if (RegEnumKeyExW(hUserProfile, index, subkey, &cchSubkey, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        if (RegOpenKeyExW(hUserProfile, subkey, 0, KEY_QUERY_VALUE, &hLang) != ERROR_SUCCESS)
            continue;
        for (DWORD value = 0; cTips < _countof(aTips); ++value)
        {
            DWORD cchName = _countof(name), type, order = 0, cbOrder = sizeof(order);
            CLSID itemClsid;
            GUID itemProfile;
            BOOL fItemEnabled = FALSE;
            LSTATUS error = RegEnumValueW(hLang, value, name, &cchName, NULL, &type, (LPBYTE)&order, &cbOrder);
            if (error == ERROR_MORE_DATA)
                continue;
            if (error != ERROR_SUCCESS)
                break;
            if (type != REG_DWORD || _wcsnicmp(name, prefix, 5))
                continue;
            if (!parse_input_method(name, &found, &itemClsid, &itemProfile) || found != langid)
                continue;
            if (FAILED(get_language_profile_enabled(itemClsid, langid, itemProfile, &fItemEnabled)) || !fItemEnabled)
                continue;
            aTips[cTips].clsid = itemClsid;
            aTips[cTips].guidProfile = itemProfile;
            aTips[cTips].order = order;
            ++cTips;
        }
        RegCloseKey(hLang);
    }
    RegCloseKey(hUserProfile);

    if (cTips == 0)
        return FALSE;

    if (find_default_assembly_tip(langid, aTips, cTips, pclsid, pguidProfile))
        return TRUE;

    if (find_sorted_tip(langid, aTips, cTips, pclsid, pguidProfile))
        return TRUE;

    for (UINT i = 1; i < cTips; ++i)
    {
        if (aTips[i].order < aTips[iBest].order)
            iBest = i;
    }
    *pclsid = aTips[iBest].clsid;
    *pguidProfile = aTips[iBest].guidProfile;
    return TRUE;
}

static BOOL
is_secure_desktop(void)
{
    WCHAR szName[32];
    HDESK hDesk = GetThreadDesktop(GetCurrentThreadId());
    if (!hDesk || !GetUserObjectInformationW(hDesk, UOI_NAME, szName, sizeof(szName), NULL))
        return FALSE;
    return !_wcsicmp(szName, L"Winlogon");
}

static BOOL
supports_secure_mode(REFCLSID clsid)
{
    ITfCategoryMgr *catmgr;
    const GUID *required = &GUID_TFCAT_TIPCAP_SECUREMODE;
    GUID category;
    HRESULT hr;

    if (FAILED(CategoryMgr_Constructor(NULL, (IUnknown **)&catmgr)))
        return FALSE;
    hr = catmgr->FindClosestCategory(clsid, &category, &required, 1);
    catmgr->Release();
    return hr == S_OK && category == GUID_TFCAT_TIPCAP_SECUREMODE;
}

EXTERN_C
HRESULT activate_default_textservice(LANGID langid)
{
    TF_LANGUAGEPROFILE profile;

    if (get_active_textservice_by_category(GUID_TFCAT_TIP_KEYBOARD, &profile))
        return S_OK;

    CLSID clsid;
    GUID guidProfile;
    if (!find_user_input_method(langid, &clsid, &guidProfile))
        return S_FALSE;

    BOOL fEnabled;
    if (FAILED(get_language_profile_enabled(clsid, langid, guidProfile, &fEnabled)) || !fEnabled)
        return S_FALSE;

    if (is_secure_desktop() && !supports_secure_mode(clsid))
        return S_FALSE;

    TRACE("activating %s %s for %04x\n", debugstr_guid(&clsid), debugstr_guid(&guidProfile), langid);
    ZeroMemory(&profile, sizeof(profile));
    profile.clsid = clsid;
    profile.langid = langid;
    profile.guidProfile = guidProfile;
    profile.fActive = TRUE;
    return add_active_textservice(&profile);
}
