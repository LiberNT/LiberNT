/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Requests with a class, and the class that a file or folder has: verbs, long names and errors
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shellexecuteworld.h"

#define DOCUMENT L"C:\\data\\a.txt"
#define SHOWS_FILE PROBE L" \"%1\""

static void RunClass(PCWSTR Class, PCWSTR Verb, DWORD Error, UINT Instance)
{
    HOST_REQUEST Request(DOCUMENT, SEE_MASK_CLASSNAME);

    Request.lpClass = Class;
    Request.lpVerb = Verb;
    Request.Run(Error, Instance);
    HOST_CHECK_MSG(HostStart.Count == !Error, "class %s, verb %s: %u starts", (PCSTR)CStringA(Class).Left(80),
                   (PCSTR)CStringA(Verb).Left(80), HostStart.Count);
}

static void TestVerbs()
{
    HostResetWorld();
    HostSetVerb(L"lntfile", L"open", SHOWS_FILE);
    HostSetVerb(L"lntfile", L"other", PROBE L" other");
    HostSet(L"HKCR\\lntfile\\shell\\bare", L"", L"Only a name");
    HostSetVerb(L"lntfile", L"empty", L"");
    HostSetVerb(L"lntfile", L"moved", L"%Data%\\gone.exe", REG_EXPAND_SZ);
    HostSet(L"HKCR\\lntnoshell", L"", L"No verbs");
    HostSet(L"HKCR\\.lnta", L"", L"lntfile");

    RunClass(L"lntfile", NULL, ERROR_SUCCESS, 42);
    CHECK_LINE(L"\"" PROBE L"\" \"" DOCUMENT L"\"");
    RunClass(L"lntfile", L"", ERROR_SUCCESS, 42);
    RunClass(L"lntfile", L"OPEN", ERROR_SUCCESS, 42);
    RunClass(L"lntfile", L"other", ERROR_SUCCESS, 42);
    CHECK_LINE(L"\"" PROBE L"\" other");
    RunClass(L".lnta", L"other", ERROR_SUCCESS, 42);
    RunClass(L"lntfile", L"none", ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);
    RunClass(L"lntfile", L"bare", ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);
    RunClass(L"lntfile", L"empty", ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);
    RunClass(L"lntfile", L"moved", (DWORD)CO_E_APPNOTFOUND, SE_ERR_ACCESSDENIED);
    RunClass(L"lntnoshell", NULL, ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);
    RunClass(L"lntunknown", NULL, ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);
}

static void TestNoName()
{
    HostResetWorld();
    RunClass(L"", NULL, ERROR_INVALID_PARAMETER, SE_ERR_ACCESSDENIED);
    RunClass(NULL, NULL, ERROR_INVALID_PARAMETER, SE_ERR_ACCESSDENIED);
}

/* The key of the caller stays open, whatever happens */
static void TestKeys()
{
    HOST_REQUEST Request(DOCUMENT, SEE_MASK_CLASSKEY);

    HostResetWorld();
    HostSetVerb(L"lntfile", L"open", SHOWS_FILE);
    RegOpenKeyExW(HKEY_CLASSES_ROOT, L"lntfile", 0, KEY_READ, &Request.hkeyClass);
    Request.Run();
    CHECK_LINE(L"\"" PROBE L"\" \"" DOCUMENT L"\"");
    Request.lpVerb = L"none";
    Request.Run(ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);
    HOST_CHECK(!HostStart.Count);
    HOST_CHECK(HostOpenKeys == 1);
    RegCloseKey(Request.hkeyClass);
}

static void TestLengths()
{
    static const int Lengths[] = { 100, 254, 255, 256, 1022, 1023, 1024, 1025, 2047, 2048, 3000, 30000 };

    for (UINT i = 0; i < _countof(Lengths); i++)
    {
        const CStringW Name = Repeat(L'q', Lengths[i]);
        CStringW Command(PROBE L" ");

        HostResetWorld();
        HostSetVerb(Name, L"open", SHOWS_FILE);
        if (Lengths[i] <= 255)
            RunClass(Name, NULL, ERROR_SUCCESS, 42);
        else
            RunClass(Name, NULL, ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);

        Command += Repeat(L'c', Lengths[i] - Command.GetLength());
        HostSetVerb(L"lntfile", L"open", Command);
        RunClass(L"lntfile", NULL, ERROR_SUCCESS, 42);
        CHECK_LINE(L"\"" PROBE L"\"" + Command.Mid(_countof(PROBE) - 1));

        HostSetVerb(L"lntfile", Repeat(L'v', min(Lengths[i], 255)), SHOWS_FILE);
        RunClass(L"lntfile", Repeat(L'v', Lengths[i]), Lengths[i] <= 255 ? ERROR_SUCCESS : ERROR_NO_ASSOCIATION,
                 Lengths[i] <= 255 ? 42 : SE_ERR_NOASSOC);
    }

    /* A process takes a line of 32766 characters */
    for (int Extra = -1; Extra <= 1; Extra++)
    {
        const int Room = 32766 - (_countof(L"\"" PROBE L"\" ") - 1);

        HostResetWorld();
        HostSetVerb(L"lntfile", L"open", PROBE L" " + Repeat(L'c', Room + Extra));
        RunClass(L"lntfile", NULL, Extra <= 0 ? ERROR_SUCCESS : ERROR_FILENAME_EXCED_RANGE, Extra <= 0 ? 42 : SE_ERR_ACCESSDENIED);
    }
}

/* The file of a class must be a full name, because nobody looks for it */
static void TestFiles()
{
    static const struct { PCWSTR File, Shown; DWORD Error; UINT Instance; } Cases[] =
    {
        { DOCUMENT, DOCUMENT, 0, 42 },
        { L"\"" DOCUMENT L"\"", DOCUMENT, 0, 42 },
        { L"file:///C:/data/a.txt", DOCUMENT, 0, 42 },
        { L"http://example.org/a b", L"http://example.org/a b", 0, 42 },
        { L"lntscheme:page", L"lntscheme:page", 0, 42 },
        { L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}", L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}", 0, 42 },
        { L"", L"C:\\current", 0, 42 },
        { L"a.txt", NULL, ERROR_FILE_NOT_FOUND, SE_ERR_FNF },
        { L"word", NULL, ERROR_FILE_NOT_FOUND, SE_ERR_FNF },
        { L"C:\\data\\none.txt", NULL, ERROR_FILE_NOT_FOUND, SE_ERR_FNF },
    };

    HostResetWorld();
    HostSetVerb(L"lntfile", L"open", PROBE L" <%1>");
    for (UINT i = 0; i < _countof(Cases); i++)
    {
        HOST_REQUEST Request(Cases[i].File, SEE_MASK_CLASSNAME);

        Request.lpClass = L"lntfile";
        Request.Run(Cases[i].Error, Cases[i].Instance);
        HOST_CHECK(HostStart.Count == !Cases[i].Error);
        if (!Cases[i].Error)
            CHECK_TEXT(HostStart.CommandLine, L"\"" PROBE L"\" <" + CStringW(Cases[i].Shown) + L">");
    }
}

/* The title of a link in the same field takes the place of a class name, the title of a window does not */
static void TestTitles()
{
    HOST_REQUEST Request(PROBE, SEE_MASK_CLASSNAME | SEE_MASK_HASLINKNAME);

    HostResetWorld();
    HostSetVerb(L"lntfile", L"open", PROBE L" class");
    HostSetVerb(L"exefile", L"open", L"\"%1\" %*");
    HostSet(L"HKCR\\.exe", L"", L"exefile");
    Request.lpClass = L"lntfile";
    Request.Run();
    CHECK_LINE(L"\"" PROBE L"\" ");
    CHECK_TEXT(HostStart.Title, L"lntfile");
    HOST_CHECK(HostStart.StartFlags & STARTF_TITLEISLINKNAME);
    Request.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_CLASSNAME | SEE_MASK_HASTITLE;
    Request.Run();
    CHECK_LINE(L"\"" PROBE L"\" class");
}

/* Every class that can have the verb of a file, in the order in which they are asked */
static void TestOrder()
{
    static const PCWSTR FileClasses[] = { L"lntfile", L"SystemFileAssociations\\.lnta", L"SystemFileAssociations\\text", L"*",
                                          L"AllFilesystemObjects" };
    static const PCWSTR FolderClasses[] = { L"Directory", L"Folder", L"AllFilesystemObjects" };
    static const PCWSTR DriveClasses[] = { L"Drive", L"Folder" };
    static const struct { PCWSTR File; const PCWSTR *Classes; UINT Count; } Lists[] =
    {
        { L"C:\\data\\a.lnta", FileClasses, _countof(FileClasses) },
        { L"C:\\data", FolderClasses, _countof(FolderClasses) },
        { L"C:\\", DriveClasses, _countof(DriveClasses) },
    };

    for (UINT i = 0; i < _countof(Lists); i++)
    {
        for (UINT First = 0; First <= Lists[i].Count; First++)
        {
            HOST_REQUEST Request(Lists[i].File);

            HostResetWorld();
            HostAdd(L"C:\\data\\a.lnta");
            HostSet(L"HKCR\\.lnta", L"", L"lntfile");
            HostSet(L"HKCR\\.lnta", L"PerceivedType", L"text");
            HostSet(L"HKCR\\lntfile", L"", L"A type");
            HostSetVerb(L"Unknown", L"check", PROBE L" unknown");
            HostSetVerb(L".lnta", L"check", PROBE L" extension");
            for (UINT k = First; k < Lists[i].Count; k++)
                HostSetVerb(Lists[i].Classes[k], L"check", PROBE L" " + CStringW(Lists[i].Classes[k]));
            Request.lpVerb = L"check";
            if (First == Lists[i].Count)
            {
                Request.Run(ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);
                HOST_CHECK(!HostStart.Count);
                continue;
            }
            Request.Run();
            CHECK_LINE(L"\"" PROBE L"\" " + CStringW(Lists[i].Classes[First]));
        }
    }

    /* A file of no type. The kind of a known extension counts even so */
    static const PCWSTR Nameless[] = { L"Unknown", L"*", L"AllFilesystemObjects" };
    static const PCWSTR Untyped[] = { L"Unknown", L"SystemFileAssociations\\.lntz", L"*", L"AllFilesystemObjects" };
    static const PCWSTR Picture[] = { L"Unknown", L"SystemFileAssociations\\.jpg", L"SystemFileAssociations\\image", L"*", L"AllFilesystemObjects" };
    static const struct { PCWSTR File; const PCWSTR *Classes; UINT Count; BOOL HasKind; } Unregistered[] =
    {
        { L"C:\\data\\plain", Nameless, _countof(Nameless), FALSE },
        { L"C:\\data\\a.lntz", Untyped, _countof(Untyped), FALSE },
        { L"C:\\data\\a.jpg", Picture, _countof(Picture), TRUE },
    };
    static const PCWSTR Verbs[] = { L"check", L"open", L"OPEN" };

    for (UINT i = 0; i < _countof(Unregistered); i++)
    {
        for (UINT Verb = 0; Verb < _countof(Verbs); Verb++)
        {
            for (UINT First = 0; First <= Unregistered[i].Count; First++)
            {
                HOST_REQUEST Request(Unregistered[i].File);

                HostResetWorld();
                HostAdd(Unregistered[i].File);
                for (UINT k = First; k < Unregistered[i].Count; k++)
                    HostSetVerb(Unregistered[i].Classes[k], Verbs[Verb], PROBE L" " + CStringW(Unregistered[i].Classes[k]));
                Request.lpVerb = Verbs[Verb];
                /* Without a kind the user has to choose a program, whatever the shared classes say */
                if (First == Unregistered[i].Count || (Verb && !Unregistered[i].HasKind))
                {
                    Request.Run(ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);
                }
                else
                {
                    Request.Run();
                    CHECK_LINE(L"\"" PROBE L"\" " + CStringW(Unregistered[i].Classes[First]));
                }
                Request.lpVerb = NULL;
                Request.Run(ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);
            }
        }
    }
}

/* The kind of a file has verbs only if the system can show such files itself */
static void TestKinds()
{
    static const struct { PCWSTR File, Extension, Registered, Kind; BOOL Used; } Cases[] =
    {
        { L"C:\\data\\a.lnta", L"HKCR\\.lnta", L"text", L"text", TRUE },
        { L"C:\\data\\a.lnta", L"HKCR\\.lnta", L"TEXT", L"text", TRUE },
        { L"C:\\data\\a.lnta", L"HKCR\\.lnta", L"image", L"image", FALSE },
        { L"C:\\data\\a.lnta", L"HKCR\\.lnta", L"lntkind", L"lntkind", FALSE },
        { L"C:\\data\\a.jpg", L"HKCR\\.jpg", NULL, L"image", TRUE },
        { L"C:\\data\\a.exe", L"HKCR\\.exe", NULL, L"application", FALSE },
    };

    for (UINT i = 0; i < _countof(Cases); i++)
    {
        HOST_REQUEST Request(Cases[i].File);

        HostResetWorld();
        HostAdd(Cases[i].File);
        HostSet(Cases[i].Extension, L"", L"lntfile");
        HostSet(L"HKCR\\lntfile", L"", L"A type");
        if (Cases[i].Registered)
            HostSet(Cases[i].Extension, L"PerceivedType", Cases[i].Registered);
        HostSetVerb(L"SystemFileAssociations\\" + CStringW(Cases[i].Kind), L"check", PROBE L" kind");
        Request.lpVerb = L"check";
        if (Cases[i].Used)
        {
            Request.Run();
            CHECK_LINE(L"\"" PROBE L"\" kind");
        }
        else
        {
            Request.Run(ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);
        }
    }
}

int main(int Arguments, char **Values)
{
    static const HOST_TEST Tests[] =
    {
        { "verbs", TestVerbs }, { "names", TestNoName }, { "keys", TestKeys }, { "lengths", TestLengths }, { "files", TestFiles },
        { "titles", TestTitles }, { "order", TestOrder }, { "kinds", TestKinds },
    };

    return HostRunTests(Tests, Arguments, Values);
}
