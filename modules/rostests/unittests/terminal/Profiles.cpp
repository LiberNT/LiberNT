/*
 * PROJECT:     LiberNT Terminal unit tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check how Terminal finds PowerShell and adds the profiles of the programs it finds
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "terminal.h"
#include <apitest.h>

static std::wstring Base;

static bool MakeDirectory(const std::wstring &path)
{
    return CreateDirectoryW(path.c_str(), NULL) || GetLastError() == ERROR_ALREADY_EXISTS;
}

static bool MakeFile(const std::wstring &path)
{
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);

    if (file == INVALID_HANDLE_VALUE)
        return false;
    CloseHandle(file);
    return true;
}

static void Install(const std::wstring &root, const wchar_t *version, bool program)
{
    ok(MakeDirectory(root), "cannot create %ls\n", root.c_str());
    ok(MakeDirectory(root + L"\\" + version), "cannot create %ls\\%ls\n", root.c_str(), version);
    if (program)
        ok(MakeFile(root + L"\\" + version + L"\\pwsh.exe"), "cannot create pwsh.exe in %ls\n", version);
}

static void RemoveTree(const std::wstring &path)
{
    WIN32_FIND_DATAW data;
    HANDLE find = FindFirstFileW((path + L"\\*").c_str(), &data);

    if (find != INVALID_HANDLE_VALUE)
    {
        do
        {
            std::wstring child = path + L"\\" + data.cFileName;

            if (!wcscmp(data.cFileName, L".") || !wcscmp(data.cFileName, L".."))
                continue;
            if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                RemoveTree(child);
            else
                DeleteFileW(child.c_str());
        } while (FindNextFileW(find, &data));
        FindClose(find);
    }
    RemoveDirectoryW(path.c_str());
}

static void TestFindPowerShell(void)
{
    std::wstring native = Base + L"\\Native", wow = Base + L"\\Wow", empty = Base + L"\\Empty";
    std::vector<std::wstring> roots;

    ok(SettingsStore::FindPowerShell(roots).empty(), "found PowerShell with no folder to look in\n");
    roots.push_back(Base + L"\\Missing");
    ok(SettingsStore::FindPowerShell(roots).empty(), "found PowerShell in a missing folder\n");

    Install(empty, L"7", false);
    Install(empty, L"7.bak", true);
    Install(empty, L"latest", true);
    ok(MakeFile(empty + L"\\9"), "cannot create a file named 9\n");
    ok(MakeDirectory(empty + L"\\8"), "cannot create 8\n");
    ok(MakeDirectory(empty + L"\\8\\pwsh.exe"), "cannot create a folder named pwsh.exe\n");
    roots.assign(1, empty);
    ok(SettingsStore::FindPowerShell(roots).empty(), "found %ls\n", SettingsStore::FindPowerShell(roots).c_str());

    Install(wow, L"7", true);
    roots.push_back(wow);
    ok(SettingsStore::FindPowerShell(roots) == wow + L"\\7\\pwsh.exe", "found %ls\n",
       SettingsStore::FindPowerShell(roots).c_str());

    Install(native, L"8-preview", true);
    roots.assign(1, native);
    roots.push_back(wow);
    ok(SettingsStore::FindPowerShell(roots) == wow + L"\\7\\pwsh.exe", "a preview beat a release: %ls\n",
       SettingsStore::FindPowerShell(roots).c_str());

    Install(native, L"7", true);
    ok(SettingsStore::FindPowerShell(roots) == native + L"\\7\\pwsh.exe", "the first folder did not win a tie: %ls\n",
       SettingsStore::FindPowerShell(roots).c_str());

    Install(wow, L"10", true);
    ok(SettingsStore::FindPowerShell(roots) == wow + L"\\10\\pwsh.exe", "the newest release did not win: %ls\n",
       SettingsStore::FindPowerShell(roots).c_str());

    roots.assign(1, native);
    Install(native, L"9-PREVIEW", true);
    ok(SettingsStore::FindPowerShell(roots) == native + L"\\7\\pwsh.exe", "a preview beat a release: %ls\n",
       SettingsStore::FindPowerShell(roots).c_str());
}

static void TestRoots(void)
{
    std::vector<std::wstring> roots = SettingsStore::PowerShellRoots();
    wchar_t programs[MAX_PATH];
    DWORD length = GetEnvironmentVariableW(L"ProgramFiles", programs, MAX_PATH);

    ok(!roots.empty(), "no folder to look for PowerShell in\n");
    for (size_t i = 0; i < roots.size(); i++)
    {
        ok(roots[i].size() > 11 && !_wcsicmp(roots[i].c_str() + roots[i].size() - 11, L"\\PowerShell"),
           "unexpected folder %ls\n", roots[i].c_str());
        ok(roots[i].find(L'%') == std::wstring::npos, "unexpanded folder %ls\n", roots[i].c_str());
        for (size_t j = 0; j < i; j++)
            ok(_wcsicmp(roots[i].c_str(), roots[j].c_str()) != 0, "folder %ls listed twice\n", roots[i].c_str());
    }
    if (length && length < MAX_PATH)
    {
        bool listed = false;

        for (const std::wstring &root : roots)
            listed = listed || !_wcsicmp(root.c_str(), (std::wstring(programs) + L"\\PowerShell").c_str());
        ok(listed, "%ls\\PowerShell is not searched\n", programs);
    }
}

static Profile Named(const wchar_t *name, const wchar_t *commandLine)
{
    Profile profile;

    profile.Name = name;
    profile.CommandLine = commandLine;
    profile.StartingDirectory = L"D:\\Work";
    return profile;
}

static void TestMerge(void)
{
    std::wstring pwsh = Base + L"\\Native\\7\\pwsh.exe";
    std::wstring quoted = L"\"" + pwsh + L"\"";
    DetectedPrograms none, all;
    Profile base = Named(L"Command Prompt", L"cmd.exe");
    Settings settings;

    base.StartingDirectory = L"%USERPROFILE%";
    base.ColorScheme = L"LiberNT Dark";
    all.WindowsPowerShell = true;
    all.PowerShell = pwsh;
    all.Ubuntu = true;

    settings.DefaultProfile = L"Work";
    settings.Profiles.push_back(Named(L"Work", L"work.exe"));
    SettingsStore::MergeDetectedProfiles(settings, base, none);
    ok(settings.Profiles.size() == 1, "%u profiles with nothing detected\n", (unsigned)settings.Profiles.size());

    SettingsStore::MergeDetectedProfiles(settings, base, all);
    ok(settings.Profiles.size() == 4, "%u profiles\n", (unsigned)settings.Profiles.size());
    if (settings.Profiles.size() == 4)
    {
        ok(settings.Profiles[1].Name == L"Windows PowerShell", "profile 1 is %ls\n", settings.Profiles[1].Name.c_str());
        ok(settings.Profiles[1].CommandLine == L"%SystemRoot%\\System32\\WindowsPowerShell\\v1.0\\powershell.exe",
           "Windows PowerShell runs %ls\n", settings.Profiles[1].CommandLine.c_str());
        ok(settings.Profiles[1].AutoDiscovered, "Windows PowerShell was not marked as discovered\n");
        ok(settings.Profiles[2].Name == L"PowerShell", "profile 2 is %ls\n", settings.Profiles[2].Name.c_str());
        ok(settings.Profiles[2].CommandLine == quoted, "PowerShell runs %ls\n", settings.Profiles[2].CommandLine.c_str());
        ok(settings.Profiles[2].StartingDirectory == L"%USERPROFILE%", "PowerShell starts in %ls\n",
           settings.Profiles[2].StartingDirectory.c_str());
        ok(settings.Profiles[2].ColorScheme == L"LiberNT Dark", "PowerShell uses %ls\n",
           settings.Profiles[2].ColorScheme.c_str());
        ok(settings.Profiles[2].AutoDiscovered, "PowerShell was not marked as discovered\n");
        ok(settings.Profiles[3].Name == L"Ubuntu" && settings.Profiles[3].StartingDirectory.empty(),
           "profile 3 is %ls in %ls\n", settings.Profiles[3].Name.c_str(), settings.Profiles[3].StartingDirectory.c_str());
        ok(settings.Profiles[3].AutoDiscovered, "Ubuntu was not marked as discovered\n");
    }
    ok(settings.DefaultProfile == L"Work", "the default profile became %ls\n", settings.DefaultProfile.c_str());
    ok(settings.Profiles[0].CommandLine == L"work.exe" && settings.Profiles[0].StartingDirectory == L"D:\\Work",
       "the existing profile changed\n");
    ok(settings.GeneratedProfiles.size() == 3, "%u generated profiles\n", (unsigned)settings.GeneratedProfiles.size());
    SettingsStore::MergeDetectedProfiles(settings, base, all);
    ok(settings.Profiles.size() == 4, "merging again made %u profiles\n", (unsigned)settings.Profiles.size());
    ok(settings.GeneratedProfiles.size() == 3, "merging again made %u generated profiles\n",
       (unsigned)settings.GeneratedProfiles.size());

    settings.Profiles.erase(settings.Profiles.begin() + 2);
    SettingsStore::MergeDetectedProfiles(settings, base, all);
    ok(settings.Profiles.size() == 3, "a removed profile came back: %u profiles\n", (unsigned)settings.Profiles.size());

    settings.Profiles.assign(1, Named(L"Work", L"work.exe"));
    settings.GeneratedProfiles.assign(1, L"POWERSHELL");
    SettingsStore::MergeDetectedProfiles(settings, base, all);
    ok(settings.Profiles.size() == 3, "%u profiles with PowerShell removed\n", (unsigned)settings.Profiles.size());
    for (const Profile &profile : settings.Profiles)
        ok(profile.Name != L"PowerShell", "the removed PowerShell profile came back\n");
    ok(settings.GeneratedProfiles.size() == 3, "%u generated profiles\n", (unsigned)settings.GeneratedProfiles.size());

    settings.Profiles.assign(1, Named(L"Work", L"work.exe"));
    settings.GeneratedProfiles.clear();
    SettingsStore::MergeDetectedProfiles(settings, base, none);
    ok(settings.GeneratedProfiles.empty(), "a program that is not installed was recorded\n");

    settings.GeneratedProfiles.clear();
    settings.Profiles.assign(1, Named(L"pOwErShElL", L"custom.exe -NoLogo"));
    settings.Profiles[0].Hidden = true;
    settings.Profiles.push_back(Named(L"windows powershell", L"old.exe"));
    settings.Profiles[1].Hidden = true;
    SettingsStore::MergeDetectedProfiles(settings, base, all);
    ok(settings.Profiles.size() == 3, "%u profiles after a merge with hidden ones\n", (unsigned)settings.Profiles.size());
    ok(settings.Profiles[0].CommandLine == L"custom.exe -NoLogo" && settings.Profiles[0].Hidden,
       "a hidden custom PowerShell profile changed: %ls\n", settings.Profiles[0].CommandLine.c_str());
    ok(settings.Profiles[1].CommandLine == L"old.exe" && settings.Profiles[1].Hidden,
       "a hidden Windows PowerShell profile changed\n");

    settings.Profiles.assign(1, Named(L"PowerShell", L"\"C:\\Gone\\PowerShell\\6\\pwsh.exe\" -NoLogo -NoExit"));
    SettingsStore::MergeDetectedProfiles(settings, base, all);
    ok(settings.Profiles[0].CommandLine == quoted + L" -NoLogo -NoExit", "a missing pwsh was not replaced: %ls\n",
       settings.Profiles[0].CommandLine.c_str());
    ok(settings.Profiles[0].StartingDirectory == L"D:\\Work", "repairing the profile changed its folder\n");

    settings.Profiles.assign(1, Named(L"PowerShell", L"C:\\Gone\\pwsh.exe -NoLogo"));
    SettingsStore::MergeDetectedProfiles(settings, base, all);
    ok(settings.Profiles[0].CommandLine == quoted + L" -NoLogo", "an unquoted missing pwsh was not replaced: %ls\n",
       settings.Profiles[0].CommandLine.c_str());

    settings.Profiles.assign(1, Named(L"PowerShell", L"C:\\Gone\\powershell.exe"));
    SettingsStore::MergeDetectedProfiles(settings, base, all);
    ok(settings.Profiles[0].CommandLine == L"C:\\Gone\\powershell.exe", "a program other than pwsh was replaced\n");

    settings.Profiles.assign(1, Named(L"PowerShell", (L"\"" + Base + L"\\Wow\\7\\pwsh.exe\"").c_str()));
    SettingsStore::MergeDetectedProfiles(settings, base, all);
    ok(settings.Profiles[0].CommandLine == L"\"" + Base + L"\\Wow\\7\\pwsh.exe\"",
       "a working pwsh was replaced by %ls\n", settings.Profiles[0].CommandLine.c_str());

    settings.Profiles.assign(1, Named(L"PowerShell", L"C:\\Gone\\pwsh.exe"));
    SettingsStore::MergeDetectedProfiles(settings, base, none);
    ok(settings.Profiles[0].CommandLine == L"C:\\Gone\\pwsh.exe", "a profile changed with no pwsh installed\n");
}

static void TestPersistence(void)
{
    const std::wstring pwsh = Base + L"\\Native\\7\\pwsh.exe";
    DetectedPrograms found, none;
    Profile existing = Named(L"Work", L"work.exe");
    Settings settings;
    WCHAR tempFile[MAX_PATH];

    found.PowerShell = pwsh;
    settings.DefaultProfile = existing.Name;
    settings.Profiles.push_back(existing);
    if (!GetTempFileNameW(Base.c_str(), L"lnt", 0, tempFile))
    {
        skip("unable to create a temporary settings file\n");
        return;
    }

    ok(SettingsStore::SaveToPath(tempFile, settings, NULL), "could not save the initial settings\n");
    settings = SettingsStore::LoadFromPath(tempFile, found, NULL);
    ok(settings.FindProfile(L"PowerShell") != NULL, "the installed profile is missing\n");
    settings.CopyOnSelect = true;
    ok(SettingsStore::SaveToPath(tempFile, settings, NULL), "could not save the edited settings\n");
    settings = SettingsStore::LoadFromPath(tempFile, found, NULL);
    ok(settings.FindProfile(L"PowerShell") != NULL, "the installed profile disappeared after saving\n");
    ok(settings.CopyOnSelect, "the unrelated setting did not survive reload\n");
    settings = SettingsStore::LoadFromPath(tempFile, none, NULL);
    ok(settings.FindProfile(L"PowerShell") == NULL, "the discovered profile persisted after uninstalling\n");
    ok(settings.FindProfile(L"Work") != NULL, "the saved Work profile is missing\n");

    settings = SettingsStore::LoadFromPath(tempFile, found, NULL);
    for (size_t i = 0; i < settings.Profiles.size(); i++)
    {
        if (!_wcsicmp(settings.Profiles[i].Name.c_str(), L"PowerShell"))
        {
            settings.Profiles.erase(settings.Profiles.begin() + i);
            break;
        }
    }
    ok(SettingsStore::SaveToPath(tempFile, settings, NULL), "could not save the removed profile\n");
    settings = SettingsStore::LoadFromPath(tempFile, found, NULL);
    ok(settings.FindProfile(L"PowerShell") == NULL, "the removed discovered profile came back\n");

    Profile custom = Named(L"PowerShell", L"custom.exe -NoLogo");

    custom.Hidden = true;
    settings.Profiles.push_back(custom);
    ok(SettingsStore::SaveToPath(tempFile, settings, NULL), "could not save the custom profile\n");
    settings = SettingsStore::LoadFromPath(tempFile, none, NULL);
    const Profile *saved = settings.FindProfile(L"PowerShell");
    ok(saved && saved->Hidden && saved->CommandLine == custom.CommandLine,
       "the custom PowerShell profile did not survive reload\n");
    DeleteFileW(tempFile);
}

static void RemoveProfile(Settings &settings, const wchar_t *name)
{
    for (size_t i = 0; i < settings.Profiles.size(); i++)
    {
        if (!_wcsicmp(settings.Profiles[i].Name.c_str(), name))
        {
            settings.Profiles.erase(settings.Profiles.begin() + i);
            return;
        }
    }
    ok(false, "there is no %ls profile to remove\n", name);
}

static void TestLastSavedProfile(void)
{
    const std::wstring path = Base + L"\\last.json";
    DetectedPrograms found, none;
    Settings settings;

    found.PowerShell = Base + L"\\Native\\7\\pwsh.exe";
    found.Ubuntu = true;
    settings.DefaultProfile = L"Work";
    settings.Profiles.push_back(Named(L"Work", L"work.exe"));
    ok(SettingsStore::SaveToPath(path, settings, NULL), "could not save the Work profile\n");

    settings = SettingsStore::LoadFromPath(path, found, NULL);
    RemoveProfile(settings, L"Ubuntu");
    RemoveProfile(settings, L"Work");
    settings.DefaultProfile = L"PowerShell";
    ok(SettingsStore::SaveToPath(path, settings, NULL), "could not save the removed profiles\n");
    for (int i = 0; i < 2; i++)
    {
        settings = SettingsStore::LoadFromPath(path, found, NULL);
        ok(settings.Profiles.size() == 1, "load %d: %u profiles\n", i, (unsigned)settings.Profiles.size());
        ok(settings.FindProfile(L"PowerShell") != NULL, "load %d: PowerShell is missing\n", i);
        ok(settings.DefaultProfile == L"PowerShell", "load %d: the default is %ls\n", i, settings.DefaultProfile.c_str());
        ok(SettingsStore::SaveToPath(path, settings, NULL), "load %d: could not save again\n", i);
    }

    settings = SettingsStore::LoadFromPath(path, none, NULL);
    ok(settings.Profiles.size() == 1 && settings.Profiles[0].Name == L"Command Prompt",
       "%u profiles remain without an installed program\n", (unsigned)settings.Profiles.size());
    DeleteFileW(path.c_str());
}

static void TestMissingFile(void)
{
    const std::wstring path = Base + L"\\missing.json";
    const FILETIME before = SettingsStore::LastWrite();
    DetectedPrograms none;
    Settings settings = SettingsStore::LoadFromPath(path, none, NULL);
    const FILETIME after = SettingsStore::LastWrite();

    ok(settings.Profiles.size() == 1, "%u default profiles\n", (unsigned)settings.Profiles.size());
    ok(GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES, "the requested file was not created\n");
    ok(CompareFileTime(&before, &after) == 0, "loading another file wrote the user's settings\n");
    DeleteFileW(path.c_str());
}

static void TestSchemes(void)
{
    Settings settings = SettingsStore::Defaults();
    Profile campbell, blue;

    campbell.ColorScheme = L"Campbell";
    blue.ColorScheme = L"campbell powershell";
    ok(settings.SchemeFor(campbell).Name == L"Campbell", "no Campbell scheme\n");
    ok(settings.SchemeFor(blue).Name == L"Campbell Powershell", "no Campbell Powershell scheme\n");
    ok(settings.SchemeFor(campbell).Background == RGB(0x0C, 0x0C, 0x0C), "Campbell background %06lx\n",
       settings.SchemeFor(campbell).Background);
    ok(settings.SchemeFor(blue).Background == RGB(0x01, 0x24, 0x56), "Campbell Powershell background %06lx\n",
       settings.SchemeFor(blue).Background);
    ok(settings.Profiles.front().Name == settings.DefaultProfile, "the first default profile is %ls\n",
       settings.Profiles.front().Name.c_str());
    ok(settings.GeneratedProfiles.size() == settings.Profiles.size() - 1, "%u generated for %u profiles\n",
       (unsigned)settings.GeneratedProfiles.size(), (unsigned)settings.Profiles.size());
    ok(settings.SchemeFor(campbell).Table[1] == RGB(0xC5, 0x0F, 0x1F) &&
       settings.SchemeFor(campbell).Table[12] == RGB(0x3B, 0x78, 0xFF), "Campbell palette differs\n");
}

START_TEST(Profiles)
{
    wchar_t temp[MAX_PATH];

    if (!GetTempPathW(MAX_PATH, temp))
    {
        skip("no temporary folder\n");
        return;
    }
    Base = std::wstring(temp) + L"terminal-profiles-" + std::to_wstring(GetCurrentProcessId());
    RemoveTree(Base);
    ok(MakeDirectory(Base), "cannot create %ls\n", Base.c_str());
    TestFindPowerShell();
    TestRoots();
    TestMerge();
    TestPersistence();
    TestLastSavedProfile();
    TestMissingFile();
    TestSchemes();
    RemoveTree(Base);
}
