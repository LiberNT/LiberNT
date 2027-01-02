/*
 * PROJECT:     LiberNT Settings
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Apps pages: installed apps, default apps and startup apps
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "settings.h"
#include "defaultchoice.h"
#include "appwatch.h"
#include "appreg.h"
#include <algorithm>

#define RUN_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define APPROVED_RUN_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run"
#define APPROVED_FOLDER_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\StartupFolder"

static const struct
{
    HKEY Root;
    REGSAM View;
} AppLocations[] = {
    { HKEY_LOCAL_MACHINE, 0 },
    { HKEY_LOCAL_MACHINE, KEY_WOW64_32KEY },
    { HKEY_CURRENT_USER, 0 }
};

void
InstalledAppsWatch::Reset(bool active)
{
    for (HKEY key : Keys)
        RegCloseKey(key);
    Keys.clear();
    for (HANDLE event : Events)
        CloseHandle(event);
    Events.clear();
    if (!active)
        return;

    for (const auto &location : AppLocations)
    {
        HANDLE event = CreateEventW(NULL, FALSE, FALSE, NULL);
        if (!event)
            continue;
        HKEY key = WatchApps(location.Root, location.View, event);
        if (key)
        {
            Keys.push_back(key);
            Events.push_back(event);
        }
        else
            CloseHandle(event);
    }
}

struct InstalledApp
{
    std::wstring Key;
    std::wstring Name;
    std::wstring Publisher;
    std::wstring Version;
    std::wstring Icon;
    std::wstring Uninstall;
    std::wstring Modify;
    DWORD SizeKb;
    DWORD Date;
};

static int SortOrder;

static std::wstring
UninstallCommand(HKEY key, LPCWSTR name)
{
    std::wstring command = KeyString(key, L"UninstallString");
    WCHAR system[MAX_PATH];
    GUID product;

    if (command.empty() || !KeyDword(key, L"WindowsInstaller", 0) || FAILED(IIDFromString(name, &product)) ||
        !GetSystemDirectoryW(system, _countof(system)))
        return command;
    return L"\"" + std::wstring(system) + L"\\msiexec.exe\" /qb /x " + name;
}

static bool
ReadInstalledApp(HKEY key, LPCWSTR name, InstalledApp &app)
{
    std::wstring release, date;

    app.Key = name;
    app.Name = KeyString(key, L"DisplayName");
    release = KeyString(key, L"ReleaseType");
    if (app.Name.empty() || KeyDword(key, L"SystemComponent", 0) || !KeyString(key, L"ParentKeyName").empty() ||
        !lstrcmpiW(release.c_str(), L"Update") || !lstrcmpiW(release.c_str(), L"Hotfix") ||
        !lstrcmpiW(release.c_str(), L"Security Update"))
        return false;
    app.Publisher = KeyString(key, L"Publisher");
    app.Version = KeyString(key, L"DisplayVersion");
    app.Icon = InstalledAppIcon(key, name);
    app.Uninstall = KeyDword(key, L"NoRemove", 0) ? std::wstring() : UninstallCommand(key, name);
    app.Modify = KeyString(key, L"ModifyPath");
    if (KeyDword(key, L"NoModify", 0))
        app.Modify.clear();
    app.SizeKb = KeyDword(key, L"EstimatedSize", 0);
    date = KeyString(key, L"InstallDate");
    app.Date = date.length() == 8 ? wcstoul(date.c_str(), NULL, 10) : 0;
    return true;
}

static bool
FindInstalledApp(const std::wstring &name, InstalledApp &app)
{
    bool found = false;

    if (name.empty() || name.find(L'\\') != std::wstring::npos)
        return false;
    for (const auto &location : AppLocations)
    {
        HKEY key;

        if (RegOpenKeyExW(location.Root, (UNINSTALL_KEY L"\\" + name).c_str(), 0, KEY_READ | location.View, &key) != ERROR_SUCCESS)
            continue;
        found = ReadInstalledApp(key, name.c_str(), app);
        RegCloseKey(key);
        if (found)
            break;
    }
    return found;
}

bool
InstalledAppExists(const std::wstring &key)
{
    InstalledApp app;

    return FindInstalledApp(key, app);
}

static void
CollectApps(HKEY root, REGSAM view, std::vector<InstalledApp> &apps)
{
    HKEY uninstall;
    WCHAR name[256];

    if (RegOpenKeyExW(root, UNINSTALL_KEY, 0, KEY_READ | view, &uninstall) != ERROR_SUCCESS)
        return;
    for (DWORD i = 0; ; i++)
    {
        DWORD length = _countof(name);
        HKEY key;
        InstalledApp app;
        bool listed;

        if (RegEnumKeyExW(uninstall, i, name, &length, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        if (RegOpenKeyExW(uninstall, name, 0, KEY_READ | view, &key) != ERROR_SUCCESS)
            continue;
        listed = ReadInstalledApp(key, name, app);
        RegCloseKey(key);
        if (!listed)
            continue;
        bool duplicate = false;
        for (size_t j = 0; j < apps.size() && !duplicate; j++)
            duplicate = apps[j].Name == app.Name && apps[j].Version == app.Version;
        if (!duplicate)
            apps.push_back(app);
    }
    RegCloseKey(uninstall);
}

static HICON
AppIcon(const std::wstring &source)
{
    WCHAR path[MAX_PATH * 2];
    HICON icon = NULL;
    int index;

    if (source.empty())
        return NULL;
    ExpandEnvironmentStringsW(source.c_str(), path, _countof(path));
    PathUnquoteSpacesW(path);
    index = PathParseIconLocationW(path);
    PathUnquoteSpacesW(path);
    if (ExtractIconExW(path, index, &icon, NULL, 1) != 1)
        icon = NULL;
    return icon;
}

static std::wstring
DateText(DWORD yyyymmdd)
{
    SYSTEMTIME time = { };
    WCHAR text[64];

    if (!yyyymmdd)
        return std::wstring();
    time.wYear = (WORD)(yyyymmdd / 10000);
    time.wMonth = (WORD)(yyyymmdd / 100 % 100);
    time.wDay = (WORD)(yyyymmdd % 100);
    if (!GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_SHORTDATE, &time, NULL, text, _countof(text), NULL))
        return std::wstring();
    return text;
}

static void
RunCommand(HWND owner, const std::wstring &command)
{
    WCHAR expanded[4096];
    STARTUPINFOW startup = { sizeof(startup) };
    PROCESS_INFORMATION process;

    ExpandEnvironmentStringsW(command.c_str(), expanded, _countof(expanded));
    if (!CreateProcessW(NULL, expanded, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &process))
    {
        ShowError(owner, GetLastError());
        return;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
}

void
BuildApps(PageBuilder &page)
{
    page.Group();
    page.Navigate(Str(IDS_PAGE_INSTALLED), Str(IDS_INSTALLED_DESC), L"apps_list_20_regular", PageId::InstalledApps)
        .Keywords = Str(IDS_INSTALLED_KEYWORDS);
    page.Navigate(Str(IDS_PAGE_DEFAULT_APPS), Str(IDS_DEFAULT_APPS_DESC), L"apps_add_in_20_regular", PageId::DefaultApps);
    page.Navigate(Str(IDS_PAGE_STARTUP), Str(IDS_STARTUP_DESC), L"rocket_20_regular", PageId::Startup);
    page.Group(Str(IDS_RELATED));
    page.Link(Str(IDS_APP_STORE), Str(IDS_APP_STORE_DESC), L"arrow_download_20_regular", [](int) { Launch(L"lntget.exe", L"gui"); });
}

static void
AddDetail(std::wstring &detail, const std::wstring &part)
{
    if (!part.empty())
        detail += (detail.empty() ? L"" : L" \x00B7 ") + part;
}

static void
AddInstalledApp(PageBuilder &page, const InstalledApp &app, const std::wstring &detail)
{
    SettingsHost *host = page.Host;
    SettingRow &row = page.Button(app.Name, detail, L"apps_20_regular", std::wstring(),
                                  [host, app](int action)
                                  {
                                      if (!app.Modify.empty() && action == 0)
                                      {
                                          RunCommand(host->Window(), app.Modify);
                                          return;
                                      }
                                      if (Confirm(host->Window(), Format(IDS_UNINSTALL_TITLE, app.Name.c_str()),
                                                  Str(IDS_UNINSTALL_TEXT), Str(IDS_UNINSTALL)))
                                          RunCommand(host->Window(), app.Uninstall);
                                  });

    if (!app.Modify.empty())
        row.Actions.push_back(Str(IDS_MODIFY));
    if (!app.Uninstall.empty())
        row.Actions.push_back(Str(IDS_UNINSTALL));
    row.Image = AppIcon(app.Icon);
    row.Keywords = app.Publisher;
}

void
BuildInstalledApp(PageBuilder &page)
{
    InstalledApp app;
    std::wstring detail;

    if (page.Indexing || !FindInstalledApp(page.Param, app))
        return;
    page.Title = app.Name;
    page.Group();
    AddDetail(detail, app.Publisher);
    if (app.SizeKb)
        AddDetail(detail, Bytes((ULONGLONG)app.SizeKb * 1024));
    AddInstalledApp(page, app, detail);
    if (!app.Version.empty())
        page.Info(Str(IDS_VERSION), app.Version);
    if (app.Date)
        page.Info(Str(IDS_INSTALLED_ON), DateText(app.Date));
}

void
SearchInstalledApps(PageBuilder &page, LPCWSTR query)
{
    std::vector<InstalledApp> apps;

    for (const auto &location : AppLocations)
        CollectApps(location.Root, location.View, apps);
    for (const InstalledApp &app : apps)
    {
        if (StrStrIW(app.Name.c_str(), query))
            page.Navigate(app.Name, Str(IDS_PAGE_APPS) + L" \x203A " + Str(IDS_PAGE_INSTALLED), L"apps_20_regular",
                          PageId::InstalledApp, app.Key);
    }
}

void
BuildInstalledApps(PageBuilder &page)
{
    std::vector<InstalledApp> apps;
    std::vector<std::wstring> orders;
    ULONGLONG total = 0;

    orders.push_back(Str(IDS_SORT_NAME));
    orders.push_back(Str(IDS_SORT_SIZE));
    orders.push_back(Str(IDS_SORT_DATE));
    page.Group();
    page.Choice(Str(IDS_SORT_BY), std::wstring(), L"arrow_sort_20_regular", orders, SortOrder,
                [](int index) { SortOrder = index; });
    if (page.Indexing)
        return;
    for (const auto &location : AppLocations)
        CollectApps(location.Root, location.View, apps);
    std::sort(apps.begin(), apps.end(), [](const InstalledApp &a, const InstalledApp &b)
              {
                  if (SortOrder == 1 && a.SizeKb != b.SizeKb)
                      return a.SizeKb > b.SizeKb;
                  if (SortOrder == 2 && a.Date != b.Date)
                      return a.Date > b.Date;
                  return lstrcmpiW(a.Name.c_str(), b.Name.c_str()) < 0;
              });
    for (size_t i = 0; i < apps.size(); i++)
        total += (ULONGLONG)apps[i].SizeKb * 1024;
    page.Group(apps.size() == 1 ? Str(IDS_APP_FOUND) : Format(IDS_APPS_FOUND, (UINT)apps.size()));
    if (total)
        page.Groups.back().Title += L" \x00B7 " + Bytes(total);
    if (apps.empty())
        page.Text(Str(IDS_NO_APPS));
    for (size_t i = 0; i < apps.size(); i++)
    {
        const InstalledApp &app = apps[i];
        std::wstring detail = app.Publisher;

        AddDetail(detail, app.Version);
        if (app.Date)
            AddDetail(detail, DateText(app.Date));
        if (app.SizeKb)
            AddDetail(detail, Bytes((ULONGLONG)app.SizeKb * 1024));
        AddInstalledApp(page, app, detail);
    }
}

static const LPCWSTR DefaultTypes[] =
{
    L".htm", L".html", L".pdf", L".txt", L".jpg", L".png", L".gif", L".bmp", L".mp3", L".wav", L".mp4", L".avi",
    L".zip", L".7z", L".xml", L".json",
};

static const LPCWSTR DefaultProtocols[] = { L"http", L"https", L"mailto", L"ftp" };

static std::wstring
Association(LPCWSTR item, ASSOCSTR what, ASSOCF flags)
{
    WCHAR text[512];
    DWORD size = _countof(text);

    if (FAILED(AssocQueryStringW(flags, what, item, NULL, text, &size)))
        return std::wstring();
    return text;
}

struct RegisteredApp
{
    std::wstring Key;
    std::wstring Name;
    std::wstring Icon;
    std::vector<std::pair<std::wstring, std::wstring>> Types;
};

static bool
IsLinkType(const std::wstring &type)
{
    return !type.empty() && type[0] != L'.';
}

static void
ReadAssociations(HKEY root, const std::wstring &capabilities, LPCWSTR list,
                 std::vector<std::pair<std::wstring, std::wstring>> &types)
{
    std::vector<std::pair<std::wstring, std::wstring>> found;
    HKEY key;
    WCHAR name[256], progId[256];

    if (RegOpenKeyExW(root, (capabilities + L"\\" + list).c_str(), 0, KEY_READ, &key) != ERROR_SUCCESS)
        return;
    for (DWORD i = 0;; i++)
    {
        DWORD nameLength = _countof(name), size = sizeof(progId), type;
        LSTATUS status = RegEnumValueW(key, i, name, &nameLength, NULL, &type, (LPBYTE)progId, &size);
        if (status == ERROR_MORE_DATA)
            continue;
        if (status != ERROR_SUCCESS)
            break;
        if (type != REG_SZ || !name[0] || size < sizeof(WCHAR))
            continue;
        progId[min(size / sizeof(WCHAR), (DWORD)_countof(progId) - 1)] = UNICODE_NULL;
        if (progId[0])
            found.push_back(std::make_pair(std::wstring(name), std::wstring(progId)));
    }
    RegCloseKey(key);
    std::sort(found.begin(), found.end(),
              [](const std::pair<std::wstring, std::wstring> &a, const std::pair<std::wstring, std::wstring> &b)
              { return lstrcmpiW(a.first.c_str(), b.first.c_str()) < 0; });
    types.insert(types.end(), found.begin(), found.end());
}

static bool
LoadRegisteredApp(const std::wstring &registered, RegisteredApp &app)
{
    static const HKEY Roots[] = { HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE };

    for (UINT i = 0; i < _countof(Roots); i++)
    {
        std::wstring capabilities = ReadString(Roots[i], L"Software\\RegisteredApplications", registered.c_str());
        WCHAR name[512];

        if (capabilities.empty())
            continue;
        app.Key = registered;
        app.Name = ReadString(Roots[i], capabilities.c_str(), L"ApplicationName");
        if (!app.Name.empty() && app.Name[0] == L'@' &&
            SUCCEEDED(SHLoadIndirectString(app.Name.c_str(), name, _countof(name), NULL)))
            app.Name = name;
        if (app.Name.empty())
            app.Name = registered;
        app.Icon = ReadString(Roots[i], capabilities.c_str(), L"ApplicationIcon");
        app.Types.clear();
        ReadAssociations(Roots[i], capabilities, L"FileAssociations", app.Types);
        ReadAssociations(Roots[i], capabilities, L"URLAssociations", app.Types);
        return true;
    }
    return false;
}

static std::vector<RegisteredApp>
RegisteredApps()
{
    static const HKEY Roots[] = { HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE };
    std::vector<RegisteredApp> apps;

    for (UINT i = 0; i < _countof(Roots); i++)
    {
        HKEY key;
        WCHAR name[256];

        if (RegOpenKeyExW(Roots[i], L"Software\\RegisteredApplications", 0, KEY_READ, &key) != ERROR_SUCCESS)
            continue;
        for (DWORD index = 0;; index++)
        {
            DWORD length = _countof(name);
            LSTATUS status = RegEnumValueW(key, index, name, &length, NULL, NULL, NULL, NULL);
            RegisteredApp app;
            bool duplicate = false;
            if (status == ERROR_MORE_DATA)
                continue;
            if (status != ERROR_SUCCESS)
                break;
            for (const RegisteredApp &other : apps)
                duplicate = duplicate || !lstrcmpiW(other.Key.c_str(), name);
            if (!duplicate && LoadRegisteredApp(name, app))
                apps.push_back(app);
        }
        RegCloseKey(key);
    }
    std::sort(apps.begin(), apps.end(), [](const RegisteredApp &a, const RegisteredApp &b)
              { return lstrcmpiW(a.Name.c_str(), b.Name.c_str()) < 0; });
    return apps;
}

static bool
SetUserChoice(const std::wstring &type, const std::wstring &progId)
{
    std::wstring key = IsLinkType(type) ?
                       L"Software\\Microsoft\\Windows\\Shell\\Associations\\UrlAssociations\\" + type + L"\\UserChoice" :
                       L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\" + type + L"\\UserChoice";

    RegDeleteKeyW(HKEY_CURRENT_USER, key.c_str());
    return WriteString(HKEY_CURRENT_USER, key.c_str(), L"ProgId", progId);
}

static std::wstring
TypeDescription(const std::wstring &type)
{
    if (IsLinkType(type))
        return ReadString(HKEY_CLASSES_ROOT, type.c_str(), NULL);
    return Association(type.c_str(), ASSOCSTR_FRIENDLYDOCNAME, 0);
}

static std::wstring
TypeTitle(const std::wstring &type)
{
    std::wstring title = type;

    if (IsLinkType(type))
        std::transform(title.begin(), title.end(), title.begin(), towupper);
    return title;
}

static void
ChooseTypeDefault(SettingsHost *host, const std::wstring &type)
{
    std::vector<RegisteredApp> apps = RegisteredApps();
    std::vector<std::wstring> names, progIds;
    int chosen;

    for (const RegisteredApp &app : apps)
    {
        for (const auto &entry : app.Types)
        {
            if (!lstrcmpiW(entry.first.c_str(), type.c_str()))
            {
                names.push_back(app.Name);
                progIds.push_back(entry.second);
                break;
            }
        }
    }
    if (names.empty())
        return;
    chosen = PickFromMenu(host->Window(), names, -1);
    if (chosen < 0 || chosen >= (int)progIds.size())
        return;
    if (!SetUserChoice(type, progIds[chosen]))
    {
        ShowError(host->Window(), ERROR_ACCESS_DENIED);
        return;
    }
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, NULL, NULL);
    host->Refresh();
}

void
BuildDefaultApp(PageBuilder &page)
{
    static const LPCWSTR BrowserTypes[] = { L"http", L"https", L".htm", L".html" };
    SettingsHost *host = page.Host;
    RegisteredApp app;
    bool browser = false;

    if (page.Indexing || page.Param.empty() || !LoadRegisteredApp(page.Param, app))
        return;
    page.Title = app.Name;
    for (const auto &entry : app.Types)
    {
        if (!lstrcmpiW(entry.first.c_str(), L"http") || !lstrcmpiW(entry.first.c_str(), L"https"))
            browser = true;
    }
    if (browser)
    {
        std::vector<std::pair<std::wstring, std::wstring>> types = app.Types;
        page.Group();
        page.Button(Format(IDS_MAKE_DEFAULT_BROWSER, app.Name.c_str()), std::wstring(), L"globe_20_regular",
                    Str(IDS_SET_DEFAULT_APP),
                    [host, types](int)
                    {
                        bool ok = true;
                        for (const auto &entry : types)
                        {
                            for (UINT i = 0; i < _countof(BrowserTypes); i++)
                            {
                                if (!lstrcmpiW(entry.first.c_str(), BrowserTypes[i]))
                                    ok = SetUserChoice(entry.first, entry.second) && ok;
                            }
                        }
                        if (!ok)
                            ShowError(host->Window(), ERROR_ACCESS_DENIED);
                        SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, NULL, NULL);
                        host->Refresh();
                    });
    }
    page.Group(Str(IDS_APP_DEFAULT_TYPES));
    for (const auto &entry : app.Types)
    {
        std::wstring type = entry.first;
        std::wstring current = Association(type.c_str(), ASSOCSTR_FRIENDLYAPPNAME,
                                           IsLinkType(type) ? ASSOCF_IS_PROTOCOL : 0);
        SettingRow &row = page.Navigate(TypeTitle(type), TypeDescription(type),
                                        IsLinkType(type) ? L"globe_20_regular" : L"document_20_regular", PageId::None);
        row.Value = current.empty() ? Str(IDS_CHOOSE_DEFAULT) : current;
        row.Invoke = [host, type](int) { ChooseTypeDefault(host, type); };
    }
}

void
BuildDefaultApps(PageBuilder &page)
{
    SettingsHost *host = page.Host;

    page.Group();
    page.Button(Str(IDS_DEFAULT_BY_TYPE), Str(IDS_DEFAULT_BY_TYPE_DESC), L"apps_add_in_20_regular", Str(IDS_CHOOSE),
                [host](int)
                {
                    std::wstring extension;
                    if (!InputBox(host->Window(), Str(IDS_DEFAULT_BY_TYPE), Str(IDS_ENTER_EXTENSION), extension) ||
                        extension.empty())
                        return;
                    if (extension[0] != L'.')
                        extension.insert(extension.begin(), L'.');
                    ChooseDefault(host, extension);
                });
    page.Group(Str(IDS_FILE_TYPES));
    for (UINT i = 0; i < _countof(DefaultTypes); i++)
    {
        std::wstring extension = DefaultTypes[i];
        std::wstring app = page.Indexing ? std::wstring() : Association(DefaultTypes[i], ASSOCSTR_FRIENDLYAPPNAME, 0);
        std::wstring type = page.Indexing ? std::wstring() : Association(DefaultTypes[i], ASSOCSTR_FRIENDLYDOCNAME, 0);
        SettingRow &row = page.Navigate(extension, type, L"document_20_regular", PageId::None);
        row.Value = app.empty() ? Str(IDS_CHOOSE_DEFAULT) : app;
        row.Invoke = [host, extension](int) { ChooseDefault(host, extension); };
    }
    page.Group(Str(IDS_LINK_TYPES));
    for (UINT i = 0; i < _countof(DefaultProtocols); i++)
    {
        std::wstring app = page.Indexing ? std::wstring() :
                           Association(DefaultProtocols[i], ASSOCSTR_FRIENDLYAPPNAME, ASSOCF_IS_PROTOCOL);
        page.Info(DefaultProtocols[i], app.empty() ? Str(IDS_NONE) : app, L"globe_20_regular");
    }
    if (page.Indexing)
        return;
    page.Group(Str(IDS_DEFAULTS_FOR_APPS));
    for (const RegisteredApp &app : RegisteredApps())
    {
        SettingRow &row = page.Navigate(app.Name, std::wstring(), L"apps_20_regular", PageId::DefaultApp, app.Key);
        row.Image = AppIcon(app.Icon);
    }
}

struct StartupItem
{
    std::wstring Name;
    std::wstring Command;
    HKEY Root;
    bool Folder;
    bool Enabled;
};

static bool
StartupApproved(HKEY root, LPCWSTR key, const std::wstring &name)
{
    BYTE data[32];
    DWORD size = sizeof(data);

    if (RegGetValueW(root, key, name.c_str(), RRF_RT_REG_BINARY, NULL, data, &size) != ERROR_SUCCESS || size < 1)
        return true;
    return !(data[0] & 1);
}

static void
SetStartupApproved(HWND owner, const StartupItem &item, bool enabled)
{
    BYTE data[12] = { enabled ? (BYTE)2 : (BYTE)3 };
    FILETIME now;
    LSTATUS result;

    if (!enabled)
    {
        GetSystemTimeAsFileTime(&now);
        CopyMemory(&data[4], &now, sizeof(now));
    }
    result = RegSetKeyValueW(item.Root, item.Folder ? APPROVED_FOLDER_KEY : APPROVED_RUN_KEY, item.Name.c_str(),
                             REG_BINARY, data, sizeof(data));
    if (result != ERROR_SUCCESS)
        ShowError(owner, (DWORD)result);
}

static void
CollectRun(HKEY root, REGSAM view, std::vector<StartupItem> &items)
{
    HKEY key;
    WCHAR name[256], command[2048];

    if (RegOpenKeyExW(root, RUN_KEY, 0, KEY_READ | view, &key) != ERROR_SUCCESS)
        return;
    for (DWORD i = 0; ; i++)
    {
        DWORD nameLength = _countof(name), size = sizeof(command), type;
        StartupItem item;

        if (RegEnumValueW(key, i, name, &nameLength, NULL, &type, (BYTE *)command, &size) != ERROR_SUCCESS)
            break;
        if (type != REG_SZ && type != REG_EXPAND_SZ)
            continue;
        command[min(size / sizeof(WCHAR), (DWORD)_countof(command) - 1)] = UNICODE_NULL;
        item.Name = name;
        item.Command = command;
        item.Root = root;
        item.Folder = false;
        item.Enabled = StartupApproved(root, APPROVED_RUN_KEY, item.Name);
        items.push_back(item);
    }
    RegCloseKey(key);
}

static void
CollectFolder(int csidl, HKEY root, std::vector<StartupItem> &items)
{
    WCHAR folder[MAX_PATH];
    WIN32_FIND_DATAW data;
    HANDLE find;

    if (FAILED(SHGetFolderPathW(NULL, csidl, NULL, SHGFP_TYPE_CURRENT, folder)))
        return;
    find = FindFirstFileW((std::wstring(folder) + L"\\*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE)
        return;
    do
    {
        StartupItem item;
        if (data.cFileName[0] == L'.' || (data.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_HIDDEN)))
            continue;
        item.Name = data.cFileName;
        item.Command = std::wstring(folder) + L"\\" + data.cFileName;
        item.Root = root;
        item.Folder = true;
        item.Enabled = StartupApproved(root, APPROVED_FOLDER_KEY, item.Name);
        items.push_back(item);
    } while (FindNextFileW(find, &data));
    FindClose(find);
}

void
BuildStartup(PageBuilder &page)
{
    SettingsHost *host = page.Host;
    std::vector<StartupItem> items;

    page.Group();
    page.Text(Str(IDS_STARTUP_INTRO));
    if (page.Indexing)
        return;
    CollectRun(HKEY_CURRENT_USER, 0, items);
    CollectRun(HKEY_LOCAL_MACHINE, 0, items);
    CollectFolder(CSIDL_STARTUP, HKEY_CURRENT_USER, items);
    CollectFolder(CSIDL_COMMON_STARTUP, HKEY_LOCAL_MACHINE, items);
    std::sort(items.begin(), items.end(), [](const StartupItem &a, const StartupItem &b)
              { return lstrcmpiW(a.Name.c_str(), b.Name.c_str()) < 0; });
    page.Group(Str(IDS_PAGE_STARTUP));
    if (items.empty())
        page.Text(Str(IDS_NO_STARTUP));
    for (size_t i = 0; i < items.size(); i++)
    {
        StartupItem item = items[i];
        SettingRow &row = page.Toggle(item.Folder ? std::wstring(PathFindFileNameW(item.Name.c_str())) : item.Name,
                                      item.Command, L"rocket_20_regular", item.Enabled,
                                      [host, item](int on) { SetStartupApproved(host->Window(), item, on != 0); });
        row.Enabled = item.Root == HKEY_CURRENT_USER || IsAdmin();
    }
}
