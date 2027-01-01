/*
 * PROJECT:     LiberNT Settings
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Input languages, keyboard layouts and input methods
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "settings.h"
#include <algorithm>
#include <libernt/inputlayout.h>
#include <msctf.h>

#define USER_PROFILE_KEY L"Control Panel\\International\\User Profile"
#define LAYOUTS_KEY      L"SYSTEM\\CurrentControlSet\\Control\\Keyboard Layouts"
#define CTF_TIP_KEY      L"SOFTWARE\\Microsoft\\CTF\\TIP"

#define LOTP_INPUTPROCESSOR 1
#define LOTP_KEYBOARDLAYOUT 2
#define LOT_DEFAULTVALUE    0x00000001
#define LOT_DISABLED        0x00000002
#define ILOT_UNINSTALL      0x00000001

typedef struct
{
    DWORD dwProfileType;
    LANGID langid;
    CLSID clsid;
    GUID guidProfile;
    GUID catid;
    DWORD dwSubstituteLayout;
    DWORD dwFlags;
    WCHAR szId[MAX_PATH];
} LAYOUTORTIPPROFILE;

typedef UINT (WINAPI *PFN_ENUMENABLEDLAYOUTORTIP)(LPCWSTR, LPCWSTR, LPCWSTR, LAYOUTORTIPPROFILE *, UINT);
typedef BOOL (WINAPI *PFN_INSTALLLAYOUTORTIP)(LPCWSTR, DWORD);
typedef BOOL (WINAPI *PFN_SETDEFAULTLAYOUTORTIP)(LPCWSTR, DWORD);
typedef HRESULT (WINAPI *PFN_TFCREATEINPUTPROCESSORPROFILES)(ITfInputProcessorProfiles **);

struct InputEntry
{
    std::wstring Id;
    std::wstring Name;
    LANGID Language;
    bool Default;
};

struct InputLanguage
{
    std::wstring Tag;
    std::wstring Name;
    LANGID Language;
    std::vector<InputEntry> Entries;
};

static HMODULE
InputModule()
{
    static HMODULE module;

    if (!module)
        module = LoadLibraryW(L"input.dll");
    return module;
}

static FARPROC
InputProc(LPCSTR name)
{
    HMODULE module = InputModule();

    return module ? GetProcAddress(module, name) : NULL;
}

static ITfInputProcessorProfiles *
CreateProfiles()
{
    static HMODULE msctf;
    PFN_TFCREATEINPUTPROCESSORPROFILES create;
    ITfInputProcessorProfiles *profiles = NULL;

    if (!msctf)
        msctf = LoadLibraryW(L"msctf.dll");
    create = msctf ? (PFN_TFCREATEINPUTPROCESSORPROFILES)GetProcAddress(msctf, "TF_CreateInputProcessorProfiles")
                   : NULL;
    if (!create || FAILED(create(&profiles)))
        return NULL;
    return profiles;
}

static bool
IsLayoutKeyPresent(LPCWSTR klid)
{
    HKEY handle;

    if (!klid || !klid[0])
        return false;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, (std::wstring(LAYOUTS_KEY) + L"\\" + klid).c_str(),
                      0, KEY_QUERY_VALUE, &handle) != ERROR_SUCCESS)
    {
        return false;
    }
    RegCloseKey(handle);
    return true;
}

static bool
IsCarrierAliasKlid(LPCWSTR klid)
{
    DWORD value = wcstoul(klid, NULL, 16);
    std::wstring file;

    if ((value >> 28) == 0xE)
        return true;
    if (value == 0x00000409)
        return false;
    file = ReadString(HKEY_LOCAL_MACHINE, (std::wstring(LAYOUTS_KEY) + L"\\" + klid).c_str(), L"Layout File");
    return !_wcsicmp(file.c_str(), L"kbdus.dll");
}

static std::wstring
LayoutName(DWORD klid)
{
    WCHAR text[256];
    std::wstring key = Printf(L"%s\\%08lX", LAYOUTS_KEY, klid);
    std::wstring name;
    HKEY handle;
    DWORD size;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, key.c_str(), 0, KEY_QUERY_VALUE, &handle) == ERROR_SUCCESS)
    {
        if (RegLoadMUIStringW(handle, L"Layout Display Name", text, sizeof(text), &size, 0, NULL) == ERROR_SUCCESS)
            name = text;
        RegCloseKey(handle);
    }
    if (name.empty())
        name = ReadString(HKEY_LOCAL_MACHINE, key.c_str(), L"Layout Text");
    return name.empty() ? Printf(L"%08lX", klid) : name;
}

static std::wstring
TipName(ITfInputProcessorProfiles *profiles, REFCLSID clsid, LANGID language, REFGUID profile)
{
    BSTR description = NULL;
    std::wstring name;

    if (profiles && SUCCEEDED(profiles->GetLanguageProfileDescription(clsid, language, profile, &description)) &&
        description)
    {
        name = description;
        SysFreeString(description);
    }
    return name;
}

static bool
IsTipDefaultEnabledInMachine(LPCWSTR clsid, LANGID language, LPCWSTR profile)
{
    std::wstring path = Printf(L"%s\\%s\\LanguageProfile\\0x%08x\\%s", CTF_TIP_KEY, clsid, (UINT)language, profile);
    DWORD enabled = 1, size = sizeof(enabled);

    if (RegGetValueW(HKEY_LOCAL_MACHINE, path.c_str(), L"Enable",
                     RRF_RT_REG_DWORD | RRF_SUBKEY_WOW6464KEY, NULL, &enabled, &size) == ERROR_SUCCESS)
    {
        return enabled != 0;
    }
    return true;
}

static std::wstring
LanguageName(LANGID language, std::wstring *tag)
{
    WCHAR locale[LOCALE_NAME_MAX_LENGTH] = L"", name[256] = L"";

    LCIDToLocaleName(MAKELCID(language, SORT_DEFAULT), locale, _countof(locale), 0);
    if (tag)
        *tag = locale;
    if (!GetLocaleInfoEx(locale, LOCALE_SLOCALIZEDDISPLAYNAME, name, _countof(name)))
        return locale;
    return name;
}

static LANGID
TagLanguage(const std::wstring &tag)
{
    return LANGIDFROMLCID(LocaleNameToLCID(tag.c_str(), 0));
}

static std::vector<std::wstring>
UserLanguageTags()
{
    std::vector<std::wstring> tags;
    std::vector<WCHAR> buffer(4096);
    DWORD size = (DWORD)(buffer.size() * sizeof(WCHAR));

    if (RegGetValueW(HKEY_CURRENT_USER, USER_PROFILE_KEY, L"Languages", RRF_RT_REG_MULTI_SZ, NULL, &buffer[0],
                     &size) != ERROR_SUCCESS)
        return tags;
    buffer.back() = UNICODE_NULL;
    for (PCWSTR entry = &buffer[0]; *entry; entry += wcslen(entry) + 1)
        tags.push_back(entry);
    return tags;
}

static std::vector<InputLanguage>
EnabledLanguages()
{
    PFN_ENUMENABLEDLAYOUTORTIP enumerate = (PFN_ENUMENABLEDLAYOUTORTIP)InputProc("EnumEnabledLayoutOrTip");
    std::vector<InputLanguage> languages;
    std::vector<LAYOUTORTIPPROFILE> items;
    std::vector<std::wstring> tags = UserLanguageTags();
    ITfInputProcessorProfiles *profiles;
    UINT count;

    for (size_t i = 0; i < tags.size(); i++)
    {
        InputLanguage language;
        language.Tag = tags[i];
        language.Language = TagLanguage(tags[i]);
        if (!language.Language)
            continue;
        language.Name = LanguageName(language.Language, NULL);
        languages.push_back(language);
    }
    if (!enumerate)
        return languages;
    count = enumerate(NULL, NULL, NULL, NULL, 0);
    if (!count)
        return languages;
    items.resize(count);
    count = enumerate(NULL, NULL, NULL, &items[0], count);
    items.resize(count);

    profiles = CreateProfiles();
    for (size_t i = 0; i < items.size(); i++)
    {
        InputEntry entry;
        size_t index;

        if (items[i].dwFlags & LOT_DISABLED)
            continue;
        if (items[i].dwProfileType != LOTP_INPUTPROCESSOR && !IsLayoutShownToUser(HKEY_CURRENT_USER, items[i].szId))
            continue;
        entry.Id = items[i].szId;
        entry.Language = items[i].langid;
        entry.Default = (items[i].dwFlags & LOT_DEFAULTVALUE) != 0;
        if (items[i].dwProfileType == LOTP_INPUTPROCESSOR)
        {
            entry.Name = TipName(profiles, items[i].clsid, items[i].langid, items[i].guidProfile);
        }
        else
        {
            LPCWSTR colon = wcschr(items[i].szId, L':');
            DWORD klid = items[i].dwSubstituteLayout ? items[i].dwSubstituteLayout
                                                     : wcstoul(colon ? colon + 1 : items[i].szId, NULL, 16);
            entry.Name = LayoutName(klid);
        }
        if (entry.Name.empty())
            entry.Name = entry.Id;

        for (index = 0; index < languages.size(); index++)
        {
            if (languages[index].Language == entry.Language)
                break;
        }
        if (index == languages.size())
        {
            InputLanguage language;
            language.Language = entry.Language;
            language.Name = LanguageName(entry.Language, &language.Tag);
            languages.push_back(language);
        }
        languages[index].Entries.push_back(entry);
    }
    if (profiles)
        profiles->Release();
    return languages;
}

static size_t
TotalEntryCount(const std::vector<InputLanguage> &languages)
{
    size_t total = 0;

    for (size_t i = 0; i < languages.size(); i++)
        total += languages[i].Entries.size();
    return total;
}

static bool
InstallEntry(SettingsHost *host, const std::wstring &id, DWORD flags)
{
    PFN_INSTALLLAYOUTORTIP install = (PFN_INSTALLLAYOUTORTIP)InputProc("InstallLayoutOrTip");

    if (!install || !install(id.c_str(), flags))
    {
        ShowError(host->Window(), install ? GetLastError() : ERROR_PROC_NOT_FOUND);
        return false;
    }
    BroadcastSetting(L"intl");
    host->Refresh();
    return true;
}

static void
MakeDefault(SettingsHost *host, const std::wstring &id)
{
    PFN_SETDEFAULTLAYOUTORTIP set = (PFN_SETDEFAULTLAYOUTORTIP)InputProc("SetDefaultLayoutOrTip");

    if (!set || !set(id.c_str(), 0))
    {
        ShowError(host->Window(), set ? GetLastError() : ERROR_PROC_NOT_FOUND);
        return;
    }
    BroadcastSetting(L"intl");
    host->Refresh();
}

static std::wstring
KeyboardSummary(const InputLanguage &language)
{
    std::wstring text;

    for (size_t i = 0; i < language.Entries.size(); i++)
    {
        if (!text.empty())
            text += L", ";
        text += language.Entries[i].Name;
    }
    return text;
}

static std::wstring
DefaultInstallForLanguage(LANGID language, ITfInputProcessorProfiles *sharedProfiles = NULL)
{
    ITfInputProcessorProfiles *ownedProfiles = sharedProfiles ? NULL : CreateProfiles();
    ITfInputProcessorProfiles *profiles = sharedProfiles ? sharedProfiles : ownedProfiles;
    IEnumTfLanguageProfiles *tips = NULL;
    TF_LANGUAGEPROFILE tip;
    ULONG fetched;
    std::wstring tipList, firstTip;
    WCHAR keyboards[512] = L"";
    WCHAR fallbackKlid[KL_NAMELENGTH];

    if (profiles && SUCCEEDED(profiles->EnumLanguageProfiles(language, &tips)) && tips)
    {
        while (tips->Next(1, &tip, &fetched) == S_OK && fetched == 1)
        {
            WCHAR clsid[64], guid[64];
            std::wstring id;

            if (tip.catid != GUID_TFCAT_TIP_KEYBOARD)
                continue;
            StringFromGUID2(tip.clsid, clsid, _countof(clsid));
            StringFromGUID2(tip.guidProfile, guid, _countof(guid));
            id = Printf(L"%04X:%s%s", language, clsid, guid);
            if (firstTip.empty())
                firstTip = id;
            if (IsTipDefaultEnabledInMachine(clsid, language, guid))
            {
                if (!tipList.empty())
                    tipList += L";";
                tipList += id;
            }
        }
        tips->Release();
    }
    if (ownedProfiles)
        ownedProfiles->Release();

    if (!tipList.empty())
        return tipList;
    if (!firstTip.empty())
        return firstTip;
    if (PRIMARYLANGID(language) == LANG_CHINESE)
        return std::wstring();

    if (GetLocaleInfoW(MAKELCID(language, SORT_DEFAULT), LOCALE_SKEYBOARDSTOINSTALL, keyboards, _countof(keyboards)))
    {
        for (PWSTR entry = keyboards, next = NULL; entry && *entry; entry = next)
        {
            PWSTR colon;

            next = wcspbrk(entry, L";,");
            if (next)
                *next++ = UNICODE_NULL;
            colon = wcschr(entry, L':');
            if (!colon || (LANGID)wcstoul(entry, NULL, 16) != language)
                continue;
            if (!IsCarrierAliasKlid(colon + 1) && IsLayoutKeyPresent(colon + 1))
                return Printf(L"%04X:%s", language, colon + 1);
        }
    }

    StringCchPrintfW(fallbackKlid, _countof(fallbackKlid), L"%08X", (UINT)language);
    if (!IsCarrierAliasKlid(fallbackKlid) && IsLayoutKeyPresent(fallbackKlid))
        return Printf(L"%04X:%s", language, fallbackKlid);

    if (GetLocaleInfoW(MAKELCID(language, SORT_DEFAULT), LOCALE_SKEYBOARDSTOINSTALL, keyboards, _countof(keyboards)))
    {
        for (PWSTR entry = keyboards, next = NULL; entry && *entry; entry = next)
        {
            PWSTR colon;

            next = wcspbrk(entry, L";,");
            if (next)
                *next++ = UNICODE_NULL;
            colon = wcschr(entry, L':');
            if (!colon)
                continue;
            if (!IsCarrierAliasKlid(colon + 1) && IsLayoutKeyPresent(colon + 1))
                return Printf(L"%04X:%s", language, colon + 1);
        }
    }

    if (PRIMARYLANGID(language) == LANG_ENGLISH && IsLayoutKeyPresent(L"00000409"))
        return Printf(L"%04X:00000409", language);

    return std::wstring();
}

static std::vector<std::pair<std::wstring, LANGID>> *LocaleChoices;

static BOOL CALLBACK
LocaleProc(LPWSTR name, DWORD, LPARAM)
{
    WCHAR display[256];
    LANGID language = TagLanguage(name);

    if (*name && wcschr(name, L'-') && language &&
        GetLocaleInfoEx(name, LOCALE_SLOCALIZEDDISPLAYNAME, display, _countof(display)))
    {
        LocaleChoices->push_back(std::make_pair(std::wstring(display), language));
    }
    return TRUE;
}

static void
AddLanguage(SettingsHost *host)
{
    std::vector<std::pair<std::wstring, LANGID>> locales;
    std::vector<std::pair<std::wstring, std::wstring>> installable;
    std::vector<InputLanguage> current = EnabledLanguages();
    std::vector<std::wstring> names;
    ITfInputProcessorProfiles *profiles;
    int chosen;

    LocaleChoices = &locales;
    EnumSystemLocalesEx(LocaleProc, LOCALE_SPECIFICDATA, 0, NULL);
    LocaleChoices = NULL;
    std::sort(locales.begin(), locales.end());
    locales.erase(std::unique(locales.begin(), locales.end()), locales.end());

    profiles = CreateProfiles();
    for (size_t j = 0; j < locales.size(); j++)
    {
        bool alreadyEnabled = false;
        std::wstring spec;

        for (size_t i = 0; i < current.size(); i++)
        {
            if (locales[j].second == current[i].Language)
            {
                alreadyEnabled = true;
                break;
            }
        }
        if (alreadyEnabled)
            continue;
        spec = DefaultInstallForLanguage(locales[j].second, profiles);
        if (spec.empty())
            continue;
        installable.push_back(std::make_pair(locales[j].first, spec));
        names.push_back(locales[j].first);
    }
    if (profiles)
        profiles->Release();

    chosen = PickFromMenu(host->Window(), names, -1);
    if (chosen < 0)
        return;
    InstallEntry(host, installable[chosen].second, 0);
}

static bool
IsEnabled(const std::vector<InputLanguage> &languages, const std::wstring &id)
{
    for (size_t i = 0; i < languages.size(); i++)
    {
        for (size_t j = 0; j < languages[i].Entries.size(); j++)
        {
            if (!_wcsicmp(languages[i].Entries[j].Id.c_str(), id.c_str()))
                return true;
        }
    }
    return false;
}

static std::vector<std::pair<std::wstring, std::wstring>>
CollectAddableKeyboards(const std::vector<InputLanguage> &current, LANGID language)
{
    std::vector<std::pair<std::wstring, std::wstring>> choices;
    ITfInputProcessorProfiles *profiles = CreateProfiles();
    IEnumTfLanguageProfiles *tips = NULL;
    TF_LANGUAGEPROFILE tip;
    ULONG fetched;
    HKEY key;

    if (profiles && SUCCEEDED(profiles->EnumLanguageProfiles(language, &tips)) && tips)
    {
        while (tips->Next(1, &tip, &fetched) == S_OK && fetched == 1)
        {
            WCHAR clsid[64], guid[64];
            std::wstring name, id;

            if (tip.catid != GUID_TFCAT_TIP_KEYBOARD)
                continue;
            name = TipName(profiles, tip.clsid, language, tip.guidProfile);
            StringFromGUID2(tip.clsid, clsid, _countof(clsid));
            StringFromGUID2(tip.guidProfile, guid, _countof(guid));
            id = Printf(L"%04X:%s%s", language, clsid, guid);
            if (!name.empty() && !IsEnabled(current, id))
                choices.push_back(std::make_pair(name, id));
        }
        tips->Release();
    }
    if (profiles)
        profiles->Release();
    std::sort(choices.begin(), choices.end());

    if (PRIMARYLANGID(language) != LANG_CHINESE &&
        RegOpenKeyExW(HKEY_LOCAL_MACHINE, LAYOUTS_KEY, 0, KEY_READ, &key) == ERROR_SUCCESS)
    {
        std::vector<std::pair<std::wstring, std::wstring>> layouts;

        for (DWORD i = 0; ; i++)
        {
            WCHAR klid[KL_NAMELENGTH + 8];
            DWORD length = _countof(klid);

            if (RegEnumKeyExW(key, i, klid, &length, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
                break;
            if (IsCarrierAliasKlid(klid))
                continue;
            std::wstring id = Printf(L"%04X:%s", language, klid);
            if (IsEnabled(current, id))
                continue;
            layouts.push_back(std::make_pair(LayoutName(wcstoul(klid, NULL, 16)), id));
        }
        RegCloseKey(key);
        std::sort(layouts.begin(), layouts.end());
        choices.insert(choices.end(), layouts.begin(), layouts.end());
    }

    return choices;
}

static void
AddKeyboard(SettingsHost *host, LANGID language)
{
    std::vector<InputLanguage> current = EnabledLanguages();
    std::vector<std::pair<std::wstring, std::wstring>> choices = CollectAddableKeyboards(current, language);
    std::vector<std::wstring> names;
    int chosen;

    if (choices.empty())
        return;
    for (size_t i = 0; i < choices.size(); i++)
        names.push_back(choices[i].first);
    chosen = PickFromMenu(host->Window(), names, -1);
    if (chosen >= 0)
        InstallEntry(host, choices[chosen].second, 0);
}

void
BuildInputLanguages(PageBuilder &page)
{
    SettingsHost *host = page.Host;
    std::vector<InputLanguage> languages = page.Indexing ? std::vector<InputLanguage>() : EnabledLanguages();

    page.Group(Str(IDS_PREFERRED_LANGUAGES));
    page.Button(Str(IDS_ADD_LANGUAGE), Str(IDS_ADD_LANGUAGE_DESC), L"local_language_20_regular", Str(IDS_ADD),
                [host](int) { AddLanguage(host); }).Keywords = Str(IDS_KEYBOARD_KEYWORDS);
    for (size_t i = 0; i < languages.size(); i++)
    {
        page.Navigate(languages[i].Name, KeyboardSummary(languages[i]), L"keyboard_20_regular",
                      PageId::LanguageOptions, Printf(L"%04X", languages[i].Language));
    }
}

void
BuildLanguageOptions(PageBuilder &page)
{
    SettingsHost *host = page.Host;
    std::vector<InputLanguage> languages;
    LANGID language;
    size_t index, totalEntries;

    if (page.Indexing || page.Param.empty())
        return;
    language = (LANGID)wcstoul(page.Param.c_str(), NULL, 16);
    languages = EnabledLanguages();
    totalEntries = TotalEntryCount(languages);
    for (index = 0; index < languages.size(); index++)
    {
        if (languages[index].Language == language)
            break;
    }
    page.Title = index < languages.size() ? languages[index].Name : LanguageName(language, NULL);

    page.Group(Str(IDS_KEYBOARDS));
    page.Button(Str(IDS_ADD_KEYBOARD), Str(IDS_ADD_KEYBOARD_DESC), L"keyboard_20_regular", Str(IDS_ADD),
                [host, language](int) { AddKeyboard(host, language); }).Enabled =
        !CollectAddableKeyboards(languages, language).empty();
    if (index == languages.size())
        return;

    const std::vector<InputEntry> &entries = languages[index].Entries;
    bool canRemoveEntry = totalEntries > 1;
    for (size_t i = 0; i < entries.size(); i++)
    {
        std::wstring id = entries[i].Id;
        bool isDefault = entries[i].Default;
        SettingRow &row = page.Button(entries[i].Name, Str(isDefault ? IDS_DEFAULT_KEYBOARD : IDS_INSTALLED),
                                      L"keyboard_20_regular", std::wstring(),
                                      [host, id, isDefault, canRemoveEntry](int action)
                                      {
                                          if (!isDefault && action == 0)
                                              MakeDefault(host, id);
                                          else if (canRemoveEntry)
                                              InstallEntry(host, id, ILOT_UNINSTALL);
                                      });
        if (!isDefault)
            row.Actions.push_back(Str(IDS_MAKE_DEFAULT));
        if (canRemoveEntry)
            row.Actions.push_back(Str(IDS_REMOVE));
    }

    page.Group();
    page.Button(Str(IDS_REMOVE_LANGUAGE), Str(IDS_REMOVE_LANGUAGE_DESC), L"delete_20_regular", Str(IDS_REMOVE),
                [host, entries](int)
                {
                    std::wstring ids;
                    for (size_t i = 0; i < entries.size(); i++)
                    {
                        if (!ids.empty())
                            ids += L";";
                        ids += entries[i].Id;
                    }
                    if (!ids.empty() && InstallEntry(host, ids, ILOT_UNINSTALL))
                        host->Back();
                }).Enabled = !entries.empty() && totalEntries > entries.size();
}
