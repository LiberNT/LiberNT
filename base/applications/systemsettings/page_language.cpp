/*
 * PROJECT:     LiberNT Settings
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Input languages and their keyboards and input methods
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "settings.h"
#include <algorithm>
#include <msctf.h>

#define USER_PROFILE_KEY L"Control Panel\\International\\User Profile"
#define LAYOUTS_KEY L"SYSTEM\\CurrentControlSet\\Control\\Keyboard Layouts"

#define LOTP_INPUTPROCESSOR 1
#define LOTP_KEYBOARDLAYOUT 2
#define LOT_DEFAULTVALUE 0x00000001
#define ILOT_UNINSTALL 0x00000001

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

        entry.Id = items[i].szId;
        entry.Language = items[i].langid;
        entry.Default = (items[i].dwFlags & LOT_DEFAULTVALUE) != 0;
        if (items[i].dwProfileType == LOTP_INPUTPROCESSOR)
            entry.Name = TipName(profiles, items[i].clsid, items[i].langid, items[i].guidProfile);
        else
            entry.Name = LayoutName(items[i].dwSubstituteLayout ? items[i].dwSubstituteLayout
                                                                : wcstoul(wcschr(items[i].szId, L':') ?
                                                                          wcschr(items[i].szId, L':') + 1 :
                                                                          items[i].szId, NULL, 16));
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

static bool
InstallEntry(HWND owner, const std::wstring &id, DWORD flags)
{
    PFN_INSTALLLAYOUTORTIP install = (PFN_INSTALLLAYOUTORTIP)InputProc("InstallLayoutOrTip");

    if (!install || !install(id.c_str(), flags))
    {
        ShowError(owner, install ? GetLastError() : ERROR_PROC_NOT_FOUND);
        return false;
    }
    BroadcastSetting(L"intl");
    return true;
}

static void
MakeDefault(HWND owner, const std::wstring &id)
{
    PFN_SETDEFAULTLAYOUTORTIP set = (PFN_SETDEFAULTLAYOUTORTIP)InputProc("SetDefaultLayoutOrTip");

    if (!set || !set(id.c_str(), 0))
        ShowError(owner, set ? GetLastError() : ERROR_PROC_NOT_FOUND);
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

static std::vector<std::pair<std::wstring, LANGID>> *LocaleChoices;

static BOOL CALLBACK
LocaleProc(LPWSTR name, DWORD, LPARAM)
{
    WCHAR display[256];
    LANGID language = TagLanguage(name);

    if (*name && wcschr(name, L'-') && language &&
        GetLocaleInfoEx(name, LOCALE_SLOCALIZEDDISPLAYNAME, display, _countof(display)))
        LocaleChoices->push_back(std::make_pair(std::wstring(display), language));
    return TRUE;
}

static void
AddLanguage(HWND owner)
{
    std::vector<std::pair<std::wstring, LANGID>> locales;
    std::vector<InputLanguage> current = EnabledLanguages();
    std::vector<std::wstring> names;
    WCHAR keyboards[512];
    int chosen;

    LocaleChoices = &locales;
    EnumSystemLocalesEx(LocaleProc, LOCALE_SPECIFICDATA, 0, NULL);
    LocaleChoices = NULL;
    std::sort(locales.begin(), locales.end());
    locales.erase(std::unique(locales.begin(), locales.end()), locales.end());
    for (size_t i = 0; i < current.size(); i++)
    {
        for (size_t j = 0; j < locales.size(); )
        {
            if (locales[j].second == current[i].Language)
                locales.erase(locales.begin() + j);
            else
                j++;
        }
    }
    for (size_t i = 0; i < locales.size(); i++)
        names.push_back(locales[i].first);
    chosen = PickFromMenu(owner, names, -1);
    if (chosen < 0)
        return;
    if (!GetLocaleInfoW(MAKELCID(locales[chosen].second, SORT_DEFAULT), LOCALE_SKEYBOARDSTOINSTALL, keyboards,
                        _countof(keyboards)) || !keyboards[0])
        StringCchPrintfW(keyboards, _countof(keyboards), L"%04X:%08X", locales[chosen].second,
                         locales[chosen].second);
    InstallEntry(owner, keyboards, 0);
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

static void
AddKeyboard(HWND owner, LANGID language)
{
    std::vector<InputLanguage> current = EnabledLanguages();
    std::vector<std::pair<std::wstring, std::wstring>> choices;
    std::vector<std::wstring> names;
    ITfInputProcessorProfiles *profiles = CreateProfiles();
    IEnumTfLanguageProfiles *tips = NULL;
    TF_LANGUAGEPROFILE tip;
    ULONG fetched;
    HKEY key;
    int chosen;

    if (profiles && SUCCEEDED(profiles->EnumLanguageProfiles(language, &tips)) && tips)
    {
        while (tips->Next(1, &tip, &fetched) == S_OK && fetched == 1)
        {
            WCHAR clsid[64], guid[64];
            std::wstring name;

            if (tip.catid != GUID_TFCAT_TIP_KEYBOARD)
                continue;
            name = TipName(profiles, tip.clsid, language, tip.guidProfile);
            StringFromGUID2(tip.clsid, clsid, _countof(clsid));
            StringFromGUID2(tip.guidProfile, guid, _countof(guid));
            std::wstring id = Printf(L"%04X:%s%s", language, clsid, guid);
            if (!name.empty() && !IsEnabled(current, id))
                choices.push_back(std::make_pair(name, id));
        }
        tips->Release();
    }
    if (profiles)
        profiles->Release();
    std::sort(choices.begin(), choices.end());

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, LAYOUTS_KEY, 0, KEY_READ, &key) == ERROR_SUCCESS)
    {
        std::vector<std::pair<std::wstring, std::wstring>> layouts;

        for (DWORD i = 0; ; i++)
        {
            WCHAR klid[KL_NAMELENGTH + 8];
            DWORD length = _countof(klid);
            if (RegEnumKeyExW(key, i, klid, &length, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
                break;
            std::wstring id = Printf(L"%04X:%s", language, klid);
            if (wcstoul(klid, NULL, 16) >> 28 == 0xE || IsEnabled(current, id))
                continue;
            layouts.push_back(std::make_pair(LayoutName(wcstoul(klid, NULL, 16)), id));
        }
        RegCloseKey(key);
        std::sort(layouts.begin(), layouts.end());
        choices.insert(choices.end(), layouts.begin(), layouts.end());
    }

    for (size_t i = 0; i < choices.size(); i++)
        names.push_back(choices[i].first);
    chosen = PickFromMenu(owner, names, -1);
    if (chosen >= 0)
        InstallEntry(owner, choices[chosen].second, 0);
}

void
BuildInputLanguages(PageBuilder &page)
{
    SettingsHost *host = page.Host;
    std::vector<InputLanguage> languages = page.Indexing ? std::vector<InputLanguage>() : EnabledLanguages();

    page.Group(Str(IDS_PREFERRED_LANGUAGES));
    page.Button(Str(IDS_ADD_LANGUAGE), Str(IDS_ADD_LANGUAGE_DESC), L"local_language_20_regular", Str(IDS_ADD),
                [host](int) { AddLanguage(host->Window()); }).Keywords = Str(IDS_KEYBOARD_KEYWORDS);
    for (size_t i = 0; i < languages.size(); i++)
        page.Navigate(languages[i].Name, KeyboardSummary(languages[i]), L"keyboard_20_regular",
                      PageId::LanguageOptions, Printf(L"%04X", languages[i].Language));
}

void
BuildLanguageOptions(PageBuilder &page)
{
    SettingsHost *host = page.Host;
    std::vector<InputLanguage> languages;
    LANGID language;
    size_t index;

    if (page.Indexing || page.Param.empty())
        return;
    language = (LANGID)wcstoul(page.Param.c_str(), NULL, 16);
    languages = EnabledLanguages();
    for (index = 0; index < languages.size(); index++)
    {
        if (languages[index].Language == language)
            break;
    }
    page.Title = index < languages.size() ? languages[index].Name : LanguageName(language, NULL);

    page.Group(Str(IDS_KEYBOARDS));
    page.Button(Str(IDS_ADD_KEYBOARD), Str(IDS_ADD_KEYBOARD_DESC), L"keyboard_20_regular", Str(IDS_ADD),
                [host, language](int) { AddKeyboard(host->Window(), language); });
    if (index == languages.size())
        return;

    const std::vector<InputEntry> &entries = languages[index].Entries;
    for (size_t i = 0; i < entries.size(); i++)
    {
        std::wstring id = entries[i].Id;
        bool isDefault = entries[i].Default;
        SettingRow &row = page.Button(entries[i].Name, Str(isDefault ? IDS_DEFAULT_KEYBOARD : IDS_INSTALLED),
                                      L"keyboard_20_regular", std::wstring(),
                                      [host, id, isDefault](int action)
                                      {
                                          if (!isDefault && action == 0)
                                              MakeDefault(host->Window(), id);
                                          else
                                              InstallEntry(host->Window(), id, ILOT_UNINSTALL);
                                      });
        if (!isDefault)
            row.Actions.push_back(Str(IDS_MAKE_DEFAULT));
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
                    if (!ids.empty())
                        InstallEntry(host->Window(), ids, ILOT_UNINSTALL);
                });
}
