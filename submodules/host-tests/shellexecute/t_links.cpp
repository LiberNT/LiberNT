/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Links whose caller wants the process of the program behind them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shellexecuteworld.h"

#define LINK L"C:\\links\\a.lnk"
#define OTHER_LINK L"C:\\links\\b.lnk"

struct LINK_TEXTS
{
    PCWSTR Target, Arguments, Directory;
    INT Show;
    WORD Hotkey;
};

/* The stream takes targets that a file does not get */
static void SaveLink(const LINK_TEXTS &Texts, PCWSTR File = LINK, DWORD Flags = 0)
{
    CComPtr<IStream> Stream;
    HOST_LINK Link;

    HOST_CHECK(Link.Link->SetPath(Texts.Target) == S_OK);
    if (Flags)
        HOST_CHECK(Link.Data->SetFlags(Flags) == S_OK);
    if (Texts.Arguments)
        HOST_CHECK(Link.Link->SetArguments(Texts.Arguments) == S_OK);
    if (Texts.Directory)
        Link.Link->SetWorkingDirectory(Texts.Directory);
    if (Texts.Show)
        Link.Link->SetShowCmd(Texts.Show);
    if (Texts.Hotkey)
        Link.Link->SetHotkey(Texts.Hotkey);
    HOST_CHECK(SHCreateStreamOnFileW(File, STGM_CREATE | STGM_WRITE, &Stream) == S_OK);
    HOST_CHECK(Link.Stream->Save(Stream, TRUE) == S_OK);
}

static void ResetClasses()
{
    HostResetWorld();
    HostSet(L"HKCR\\.lnk", L"", L"lnkfile");
    HostSet(L"HKCR\\lnkfile\\shellex\\ContextMenuHandlers\\{00021401-0000-0000-C000-000000000046}", L"", L"");
    HostSet(L"HKCR\\.exe", L"", L"exefile");
    HostSetVerb(L"exefile", L"open", L"\"%1\" %*");
}

/* The arguments of the link come first, then those of the caller */
static void TestArguments()
{
    static const struct { PCWSTR Link, Caller, Line; } Cases[] =
    {
        { NULL, NULL, L"" },
        { L"one", NULL, L"one" },
        { NULL, L"two", L" two" },
        { L"one", L"two  \"three\"", L"one two  \"three\"" },
        { L"@one", NULL, L"@one" },
        { L"@C:\\Windows\\System32\\shell32.dll,-1", L"two", L"@C:\\Windows\\System32\\shell32.dll,-1 two" },
        { L"%Data%", L"%Data%", L"C:\\data C:\\data" },
        { L"%None%", L"50%", L"%None% 50%" },
        { L"%Da", L"ta%", L"%Da ta%" },
    };
    static const int Lengths[] = { 1023, 1024, 1039, 1040, 1041, 5000, 30000 };

    ResetClasses();
    for (UINT i = 0; i < _countof(Cases); i++)
    {
        HOST_REQUEST Request(LINK, SEE_MASK_NOCLOSEPROCESS);

        SaveLink({ PROBE, Cases[i].Link });
        Request.lpParameters = Cases[i].Caller;
        Request.Run();
        HOST_CHECK(Request.hProcess == (HANDLE)0x100);
        CHECK_LINE(L"\"" PROBE L"\" " + CStringW(Cases[i].Line));
        CHECK_TEXT(HostStart.Title, LINK);
        HOST_CHECK(HostStart.StartFlags & STARTF_TITLEISLINKNAME);
    }
    for (UINT i = 0; i < _countof(Lengths); i++)
    {
        const CStringW Long = Repeat(L'l', Lengths[i]);
        HOST_REQUEST Request(LINK, SEE_MASK_NOCLOSEPROCESS);

        SaveLink({ PROBE, Long });
        Request.lpVerb = L"open";
        Request.Run();
        CHECK_LINE(L"\"" PROBE L"\" " + Long);
    }
}

/* The directory and the window of the link, unless they are of no use or the caller asks for something special */
static void TestSettings()
{
    static const struct { PCWSTR Link, Caller, Used; INT LinkShow, CallerShow, Show; } Cases[] =
    {
        { NULL, NULL, L"C:\\current", 0, SW_SHOWNORMAL, SW_SHOWNORMAL },
        { L"C:\\data", NULL, L"C:\\data", SW_SHOWMAXIMIZED, SW_SHOWNORMAL, SW_SHOWMAXIMIZED },
        { L"%Data%", L"C:\\programs", L"C:\\data", SW_SHOWMINNOACTIVE, SW_SHOWNORMAL, SW_SHOWMINNOACTIVE },
        { L"C:\\none", L"C:\\programs", L"C:\\programs", SW_SHOWMAXIMIZED, SW_HIDE, SW_HIDE },
        { NULL, L"C:\\programs", L"C:\\programs", SW_SHOWMAXIMIZED, SW_SHOWMINNOACTIVE, SW_SHOWMINNOACTIVE },
    };

    ResetClasses();
    for (UINT i = 0; i < _countof(Cases); i++)
    {
        HOST_REQUEST Request(LINK, SEE_MASK_NOCLOSEPROCESS);

        SaveLink({ PROBE, NULL, Cases[i].Link, Cases[i].LinkShow });
        Request.lpDirectory = Cases[i].Caller;
        Request.nShow = Cases[i].CallerShow;
        Request.Run();
        CHECK_TEXT(HostStart.Directory, Cases[i].Used);
        HOST_CHECK_MSG(HostStart.Show == Cases[i].Show, "case %u: shown as %u instead of %u", i, HostStart.Show, Cases[i].Show);
    }

    SaveLink({ PROBE, NULL, NULL, 0, 0x641 });
    HOST_REQUEST Request(LINK, SEE_MASK_NOCLOSEPROCESS | SEE_MASK_HMONITOR);
    Request.hMonitor = (HANDLE)0x600;
    Request.Run();
    HOST_CHECK((HostStart.StartFlags & STARTF_USEHOTKEY) && HostStart.Input == UlongToHandle(0x641));
    HOST_CHECK(HostStart.Output == (HANDLE)0x600);
}

/* A start that fails is not tried a second time */
static void TestFailures()
{
    ResetClasses();
    SaveLink({ PROBE });

    HOST_REQUEST Request(LINK, SEE_MASK_NOCLOSEPROCESS);
    HostResetStart();
    HostStartError = ERROR_SHARING_VIOLATION;
    HOST_CHECK(!ShellExecuteExW(&Request));
    HOST_CHECK(GetLastError() == ERROR_SHARING_VIOLATION && Request.hInstApp == (HINSTANCE)SE_ERR_SHARE);
    HOST_CHECK(HostStart.Count == 1 && !HostExecutes && !Request.hProcess);
}

/* Without a wish for the process, or for another verb, the menu of the link does the work */
static void TestMenu()
{
    ResetClasses();
    SaveLink({ PROBE, L"one" });

    HOST_REQUEST Request(LINK);
    Request.Run();
    HOST_CHECK(HostExecutes == 1 && !HostStart.Count);
    HOST_CHECK(!wcscmp(HostFile, PROBE) && !wcscmp(HostArguments, L"one"));
}

/* A link to itself, two that lead to each other, and one to the link of a program: none of them starts anything */
static void TestLinkToLink()
{
    static const struct { PCWSTR First, Second; } Cases[] =
    {
        { LINK, PROBE }, { OTHER_LINK, LINK }, { OTHER_LINK, PROBE },
    };
    static const ULONG Masks[] = { 0, SEE_MASK_NOCLOSEPROCESS };

    for (UINT i = 0; i < _countof(Cases) * _countof(Masks); i++)
    {
        HOST_REQUEST Request(LINK, Masks[i % _countof(Masks)]);

        ResetClasses();
        SaveLink({ Cases[i / _countof(Masks)].First });
        SaveLink({ Cases[i / _countof(Masks)].Second }, OTHER_LINK);
        Request.Run(ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);
        HOST_CHECK_MSG(!HostStart.Count && !HostExecutes && !Request.hProcess, "case %u started something", i);
    }
}

/* A file that knows its target only by a relative path or by a path with variables */
static void WriteLink(PCWSTR File, PCWSTR Relative, PCWSTR Variables, DWORD Flags)
{
    CComPtr<HostStream> Stream;

    Stream.Attach(new HostStream);
    HostPutHeader(Stream, Flags | SLDF_UNICODE | (Relative ? SLDF_HAS_RELPATH : SLDF_HAS_EXP_SZ));
    if (Relative)
        HostPutString(Stream, Relative);
    else
        HostPutPathBlock(Stream, EXP_SZ_LINK_SIG, Variables);
    HostPutFile(File, Stream);
}

/* The target that is only found on the way is no other link either */
static void TestFoundLink()
{
    static const struct { PCWSTR Relative, Variables; DWORD Flags; } Cases[] =
    {
        { L".\\a.lnk" }, { L".\\b.lnk" }, { NULL, L"%Links%\\a.lnk" }, { NULL, L"%Links%\\b.lnk" },
        { NULL, L"%Links%\\a.lnk", SLDF_PREFER_ENVIRONMENT_PATH },
    };
    static const ULONG Masks[] = { 0, SEE_MASK_NOCLOSEPROCESS };

    for (UINT i = 0; i < _countof(Cases) * _countof(Masks); i++)
    {
        const auto &Case = Cases[i / _countof(Masks)];
        HOST_REQUEST Request(LINK, Masks[i % _countof(Masks)]);

        ResetClasses();
        SaveLink({ PROBE }, OTHER_LINK);
        WriteLink(LINK, Case.Relative, Case.Variables, Case.Flags);
        Request.Run(ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);
        HOST_CHECK_MSG(!HostStart.Count && !HostExecutes && !Request.hProcess, "case %u started something", i);
    }
}

int main(int Arguments, char **Values)
{
    static const HOST_TEST Tests[] =
    {
        { "arguments", TestArguments }, { "settings", TestSettings }, { "failures", TestFailures }, { "menu", TestMenu },
        { "link_to_link", TestLinkToLink }, { "found_link", TestFoundLink },
    };

    return HostRunTests(Tests, Arguments, Values);
}
