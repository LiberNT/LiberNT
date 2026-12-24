/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the character fills and stream operators Visual C++ 6 programs import from msvcp60
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>

static HMODULE s_Module;

static void *GetExport(const char *Name)
{
    void *Address = (void *)GetProcAddress(s_Module, Name);

    ok(Address != NULL, "%s is not exported\n", Name);
    return Address;
}

static void TestFill(void)
{
    char *(__cdecl *Narrow)(char *, size_t, const char *);
    WCHAR *(__cdecl *Wide)(WCHAR *, size_t, const WCHAR *);
    char Text[] = "abcdef", x = 'x';
    WCHAR WideText[] = L"abcdef", Star = 0x2605;

#ifdef _WIN64
    Narrow = GetExport("?assign@?$char_traits@D@std@@SAPEADPEAD_KAEBD@Z");
    Wide = GetExport("?assign@?$char_traits@G@std@@SAPEAGPEAG_KAEBG@Z");
#else
    Narrow = GetExport("?assign@?$char_traits@D@std@@SAPADPADIABD@Z");
    Wide = GetExport("?assign@?$char_traits@G@std@@SAPAGPAGIABG@Z");
#endif
    if (Narrow)
    {
        _SEH2_TRY
        {
            ok(Narrow(Text + 1, 3, &x) == Text + 1, "The fill did not return its destination\n");
            ok_str(Text, "axxxef");
            ok(Narrow(Text, 0, &x) == Text, "The empty fill did not return its destination\n");
            ok_str(Text, "axxxef");
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            ok(FALSE, "The narrow fill raised 0x%lx\n", _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }
    if (Wide)
    {
        _SEH2_TRY
        {
            ok(Wide(WideText + 1, 3, &Star) == WideText + 1, "The fill did not return its destination\n");
            ok_wstr(WideText, L"a\x2605\x2605\x2605" L"ef");
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            ok(FALSE, "The wide fill raised 0x%lx\n", _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }
}

#ifdef _M_IX86
#define TRAITS_D "DU?$char_traits@D@std@@"
#define ISTREAM_D "AAV?$basic_istream@" TRAITS_D "@0@AAV10@"
#define OSTREAM_D "AAV?$basic_ostream@" TRAITS_D "@0@AAV10@"

typedef struct _STRING60
{
    ULONG Allocator;
    char *Text;
    ULONG Length;
    ULONG Room;
} STRING60;

static void TestOutput(void)
{
    static const struct { const char *Name; BOOL Character; } Tests[] =
    {
        { "??$?6" TRAITS_D "@std@@YA" OSTREAM_D "C@Z", TRUE },
        { "??$?6" TRAITS_D "@std@@YA" OSTREAM_D "D@Z", TRUE },
        { "??$?6" TRAITS_D "@std@@YA" OSTREAM_D "E@Z", TRUE },
        { "??$?6" TRAITS_D "@std@@YA" OSTREAM_D "PBC@Z", FALSE },
        { "??$?6" TRAITS_D "@std@@YA" OSTREAM_D "PBD@Z", FALSE },
        { "??$?6" TRAITS_D "@std@@YA" OSTREAM_D "PBE@Z", FALSE },
        { "??6std@@YA" OSTREAM_D "PBD@Z", FALSE },
    };
    void *(__thiscall *Construct)(void *, int, int);
    STRING60 *(__thiscall *GetText)(const void *, STRING60 *);
    void *(__cdecl *Print)(void *, ULONG_PTR);
    UINT i;

    Construct = GetExport("??0?$basic_ostringstream@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@QAE@H@Z");
    GetText = GetExport("?str@?$basic_ostringstream@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@QBE?AV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@2@XZ");
    if (!Construct || !GetText) return;

    for (i = 0; i < _countof(Tests); i++)
    {
        __declspec(align(8)) BYTE Stream[512] = { 0 };
        STRING60 Text = { 0 };

        Print = GetExport(Tests[i].Name);
        if (!Print) continue;
        Construct(Stream, 2, 1);
        _SEH2_TRY
        {
            ok(Print(Stream, Tests[i].Character ? 'w' : (ULONG_PTR)"warp core") == Stream, "%s lost its stream\n", Tests[i].Name);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            ok(FALSE, "%s raised 0x%lx\n", Tests[i].Name, _SEH2_GetExceptionCode());
        }
        _SEH2_END;
        GetText(Stream, &Text);
        ok(Text.Text != NULL && !strcmp(Text.Text, Tests[i].Character ? "w" : "warp core"),
           "%s wrote '%s'\n", Tests[i].Name, Text.Text ? Text.Text : "(null)");
    }
}

static void TestInput(void)
{
    static const char *Names[] =
    {
        "??$?5" TRAITS_D "@std@@YA" ISTREAM_D "PAC@Z",
        "??$?5" TRAITS_D "@std@@YA" ISTREAM_D "PAD@Z",
        "??$?5" TRAITS_D "@std@@YA" ISTREAM_D "PAE@Z",
        "??5std@@YA" ISTREAM_D "PAC@Z",
        "??5std@@YA" ISTREAM_D "PAD@Z",
        "??5std@@YA" ISTREAM_D "PAE@Z",
    };
    void *(__thiscall *Construct)(void *, const STRING60 *, int, int);
    STRING60 *(__thiscall *ConstructString)(STRING60 *, const char *, const void *);
    void *(__cdecl *Read)(void *, char *);
    UINT i;

    Construct = GetExport("??0?$basic_istringstream@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@QAE@ABV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@1@H@Z");
    ConstructString = GetExport("??0?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@QAE@PBDABV?$allocator@D@1@@Z");
    if (!Construct || !ConstructString) return;

    for (i = 0; i < _countof(Names); i++)
    {
        __declspec(align(8)) BYTE Stream[512] = { 0 };
        char Word[16] = "";
        BYTE Allocator = 0;
        STRING60 Text;

        Read = GetExport(Names[i]);
        if (!Read) continue;
        ConstructString(&Text, "warp core", &Allocator);
        Construct(Stream, &Text, 1, 1);
        _SEH2_TRY
        {
            ok(Read(Stream, Word) == Stream, "%s lost its stream\n", Names[i]);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            ok(FALSE, "%s raised 0x%lx\n", Names[i], _SEH2_GetExceptionCode());
        }
        _SEH2_END;
        ok(!strcmp(Word, "warp"), "%s read '%s'\n", Names[i], Word);
    }
}

static void TestWideInput(void)
{
    static const char *Names[] =
    {
        "??$?5GU?$char_traits@G@std@@@std@@YAAAV?$basic_istream@GU?$char_traits@G@std@@@0@AAV10@PAG@Z",
        "??5std@@YAAAV?$basic_istream@GU?$char_traits@G@std@@@0@AAV10@PAG@Z",
    };
    void *(__thiscall *Construct)(void *, const STRING60 *, int, int);
    STRING60 *(__thiscall *ConstructString)(STRING60 *, const WCHAR *, const void *);
    void *(__cdecl *Read)(void *, WCHAR *);
    UINT i;

    Construct = GetExport("??0?$basic_istringstream@GU?$char_traits@G@std@@V?$allocator@G@2@@std@@QAE@ABV?$basic_string@GU?$char_traits@G@std@@V?$allocator@G@2@@1@H@Z");
    ConstructString = GetExport("??0?$basic_string@GU?$char_traits@G@std@@V?$allocator@G@2@@std@@QAE@PBGABV?$allocator@G@1@@Z");
    if (!Construct || !ConstructString) return;

    for (i = 0; i < _countof(Names); i++)
    {
        __declspec(align(8)) BYTE Stream[512] = { 0 };
        WCHAR Word[16] = L"";
        BYTE Allocator = 0;
        STRING60 Text;

        Read = GetExport(Names[i]);
        if (!Read) continue;
        ConstructString(&Text, L"warp core", &Allocator);
        Construct(Stream, &Text, 1, 1);
        ok(Read(Stream, Word) == Stream, "%s lost its stream\n", Names[i]);
        ok_wstr(Word, L"warp");
    }
}

static void TestExceptionMask(void)
{
    void *(__thiscall *Construct)(void *, int, int);
    void (__thiscall *Set)(void *, short);
    int (__thiscall *Get)(const void *);
    __declspec(align(8)) BYTE Stream[512] = { 0 };
    void *Base;

    Construct = GetExport("??0?$basic_ostringstream@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@QAE@H@Z");
    Set = GetExport("?exceptions@ios_base@std@@QAEXF@Z");
    Get = GetExport("?exceptions@ios_base@std@@QBEHXZ");
    if (!Construct || !Set || !Get) return;

    Construct(Stream, 2, 1);
    Base = Stream + (*(int **)Stream)[1];
    ok_int(Get(Base), 0);
    _SEH2_TRY
    {
        Set(Base, 4);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        ok(FALSE, "Setting the mask raised 0x%lx\n", _SEH2_GetExceptionCode());
    }
    _SEH2_END;
    ok_int(Get(Base), 4);
}
#endif

START_TEST(OldNames)
{
    s_Module = LoadLibraryW(L"msvcp60.dll");
    ok(s_Module != NULL, "msvcp60.dll does not load, error %lu\n", GetLastError());
    if (!s_Module)
        return;
    TestFill();
#ifdef _M_IX86
    TestOutput();
    TestInput();
    TestWideInput();
    TestExceptionMask();
#endif
}
