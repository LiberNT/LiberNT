/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for the restricted error information of a thread
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <objbase.h>
#include <oleauto.h>
#include <roapi.h>
#include <restrictederrorinfo.h>

static HRESULT (WINAPI *pRoCaptureErrorContext)(HRESULT);
static void (WINAPI *pRoClearError)(void);
static HRESULT (WINAPI *pGetRestrictedErrorInfo)(IRestrictedErrorInfo **);
static HRESULT (WINAPI *pSetRestrictedErrorInfo)(IRestrictedErrorInfo *);
static BOOL (WINAPI *pRoOriginateErrorW)(HRESULT, UINT, PCWSTR);
static BOOL (WINAPI *pRoTransformErrorW)(HRESULT, HRESULT, UINT, PCWSTR);
static HRESULT (WINAPI *pRoGetErrorReportingFlags)(UINT32 *);
static HRESULT (WINAPI *pRoSetErrorReportingFlags)(UINT32);
static HRESULT (WINAPI *pRoGetMatchingRestrictedErrorInfo)(HRESULT, IRestrictedErrorInfo **);
static HRESULT (WINAPI *pGetErrorInfo)(ULONG, IErrorInfo **);
static HRESULT (WINAPI *pSetErrorInfo)(ULONG, IErrorInfo *);
static HRESULT (WINAPI *pCreateErrorInfo)(ICreateErrorInfo **);

static BOOL SameText(BSTR Text, LPCWSTR Wanted)
{
    const UINT Length = Wanted ? lstrlenW(Wanted) : 0;

    if (!Text || !Wanted)
        return !Text && !Wanted;
    return !wcsncmp(Text, Wanted, Length) && (!Text[Length] || Text[Length] == '\r' || Text[Length] == '\n');
}

static void SystemMessage(HRESULT Code, WCHAR *Text, DWORD Size)
{
    DWORD Length = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, Code, 0, Text, Size, NULL);

    while (Length && (Text[Length - 1] == '\r' || Text[Length - 1] == '\n'))
        Length--;
    Text[Length] = 0;
}

#define CheckNone(Name) CheckNone_(__LINE__, Name)
static void CheckNone_(int Line, const char *Name)
{
    IRestrictedErrorInfo *Information = (IRestrictedErrorInfo *)1;
    HRESULT Result = pGetRestrictedErrorInfo(&Information);

    ok_(__FILE__, Line)(Result == S_FALSE && !Information, "%s: 0x%08lx, %p\n", Name, Result, Information);
}

/* A restricted text of NULL stands for the message of the error */
#define CheckError(Name, Code, Restricted) CheckError_(__LINE__, Name, Code, Restricted)
static void CheckError_(int Line, const char *Name, HRESULT Code, LPCWSTR Restricted)
{
    IRestrictedErrorInfo *Information = (IRestrictedErrorInfo *)1;
    BSTR Description = NULL, Text = NULL, Capability = NULL, Reference = NULL;
    HRESULT Error = 0x77, Result = pGetRestrictedErrorInfo(&Information);
    WCHAR Message[512];
    IUnknown *Other;

    ok_(__FILE__, Line)(Result == S_OK && Information, "%s: 0x%08lx, %p\n", Name, Result, Information);
    if (Result != S_OK || !Information)
        return;

    SystemMessage(Code, Message, _countof(Message));
    Result = IRestrictedErrorInfo_GetErrorDetails(Information, &Description, &Error, &Text, &Capability);
    ok_(__FILE__, Line)(Result == S_OK, "%s: details 0x%08lx\n", Name, Result);
    ok_(__FILE__, Line)(Error == Code, "%s: error 0x%08lx\n", Name, Error);
    if (*Message)
        ok_(__FILE__, Line)(SameText(Description, Message), "%s: description %s\n", Name, wine_dbgstr_w(Description));
    else
        ok_(__FILE__, Line)(Description && *Description, "%s: description %s\n", Name, wine_dbgstr_w(Description));
    ok_(__FILE__, Line)(SameText(Text, Restricted ? Restricted : Message), "%s: restricted text %s\n", Name, wine_dbgstr_w(Text));
    ok_(__FILE__, Line)(!Capability, "%s: capability %s\n", Name, wine_dbgstr_w(Capability));
    Result = IRestrictedErrorInfo_GetReference(Information, &Reference);
    ok_(__FILE__, Line)(Result == S_OK && !Reference, "%s: reference 0x%08lx %s\n", Name, Result, wine_dbgstr_w(Reference));

    Other = NULL;
    ok_(__FILE__, Line)(IRestrictedErrorInfo_QueryInterface(Information, &IID_IErrorInfo, (void **)&Other) == S_OK && Other,
                        "%s: no IErrorInfo\n", Name);
    if (Other)
        IUnknown_Release(Other);
    SysFreeString(Description);
    SysFreeString(Text);
    IRestrictedErrorInfo_Release(Information);
}

static void SetOleError(void)
{
    ICreateErrorInfo *Creator;
    IErrorInfo *Information;

    ok_hex(pCreateErrorInfo(&Creator), S_OK);
    ICreateErrorInfo_SetDescription(Creator, (LPOLESTR)L"ole text");
    ICreateErrorInfo_QueryInterface(Creator, &IID_IErrorInfo, (void **)&Information);
    ok_hex(pSetErrorInfo(0, Information), S_OK);
    IErrorInfo_Release(Information);
    ICreateErrorInfo_Release(Creator);
}

static void CheckOleError(const char *Name, LPCWSTR Wanted, BOOL Restricted)
{
    IErrorInfo *Information = (IErrorInfo *)1;
    HRESULT Result = pGetErrorInfo(0, &Information);
    BSTR Description = NULL;
    IUnknown *Other = NULL;

    if (!Wanted)
    {
        ok(Result == S_FALSE && !Information, "%s: 0x%08lx, %p\n", Name, Result, Information);
        return;
    }
    ok(Result == S_OK && Information, "%s: 0x%08lx, %p\n", Name, Result, Information);
    if (Result != S_OK || !Information)
        return;
    ok_hex(IErrorInfo_GetDescription(Information, &Description), S_OK);
    ok(SameText(Description, Wanted), "%s: description %s\n", Name, wine_dbgstr_w(Description));
    Result = IErrorInfo_QueryInterface(Information, &IID_IRestrictedErrorInfo, (void **)&Other);
    ok(Result == (Restricted ? S_OK : E_NOINTERFACE), "%s: IRestrictedErrorInfo 0x%08lx\n", Name, Result);
    if (Other)
        IUnknown_Release(Other);
    SysFreeString(Description);
    IErrorInfo_Release(Information);
}

static void TestCapture(void)
{
    WCHAR Message[512];

    pRoClearError();
    CheckNone("cleared");
    ok_hex(pRoCaptureErrorContext(E_FAIL), S_OK);
    CheckError("captured", E_FAIL, NULL);
    CheckNone("taken");
    ok_hex(pRoCaptureErrorContext(S_OK), E_INVALIDARG);
    ok_hex(pRoCaptureErrorContext(S_FALSE), E_INVALIDARG);
    CheckNone("success captured");

    ok(pRoOriginateErrorW(E_ACCESSDENIED, 0, L"my text") == TRUE, "nothing originated\n");
    CheckError("originated", E_ACCESSDENIED, L"my text");
    CheckNone("originated and taken");
    ok(pRoOriginateErrorW(E_ACCESSDENIED, 2, L"my text") == TRUE, "nothing originated\n");
    SystemMessage(E_ACCESSDENIED, Message, _countof(Message));
    CheckOleError("through oleaut32", Message, TRUE);
    CheckNone("taken through oleaut32");

    pRoOriginateErrorW(E_INVALIDARG, 0, L"text2");
    ok_hex(pRoCaptureErrorContext(E_INVALIDARG), S_OK);
    CheckError("captured the same error", E_INVALIDARG, L"text2");
    pRoOriginateErrorW(E_INVALIDARG, 0, L"text3");
    ok_hex(pRoCaptureErrorContext(E_FAIL), S_OK);
    CheckError("captured another error", E_FAIL, NULL);

    pRoOriginateErrorW(E_INVALIDARG, 0, L"text4");
    pRoClearError();
    CheckNone("cleared an origin");
    CheckOleError("cleared an origin", NULL, FALSE);
    pRoClearError();
    CheckNone("cleared twice");

    ok(pRoOriginateErrorW(E_OUTOFMEMORY, 0, NULL) == TRUE, "nothing originated\n");
    CheckError("no text", E_OUTOFMEMORY, NULL);
    ok(pRoOriginateErrorW(S_OK, 0, L"ok") == FALSE, "S_OK originated\n");
    CheckNone("S_OK");
    ok(pRoOriginateErrorW(E_FAIL, 0, L"") == TRUE, "nothing originated\n");
    CheckError("empty text", E_FAIL, NULL);
    ok(pRoOriginateErrorW((HRESULT)0x8bad0001, 0, L"custom") == TRUE, "nothing originated\n");
    CheckError("unknown error", (HRESULT)0x8bad0001, L"custom");
}

static void TestOleErrors(void)
{
    SetOleError();
    CheckOleError("ole error", L"ole text", FALSE);
    SetOleError();
    CheckNone("an ole error is not restricted");
    SetOleError();
    ok_hex(pRoCaptureErrorContext(E_FAIL), S_OK);
    CheckNone("captured over an ole error");
    SetOleError();
    pRoClearError();
    CheckOleError("cleared an ole error", NULL, FALSE);
}

static void TestSet(void)
{
    IRestrictedErrorInfo *Kept = NULL, *Match;

    pRoOriginateErrorW(E_FAIL, 0, L"keep");
    ok_hex(pGetRestrictedErrorInfo(&Kept), S_OK);
    if (!Kept)
        return;
    pRoClearError();
    ok_hex(pSetRestrictedErrorInfo(Kept), S_OK);
    CheckError("set back", E_FAIL, L"keep");
    ok_hex(pSetRestrictedErrorInfo(Kept), S_OK);
    ok_hex(pSetRestrictedErrorInfo(NULL), S_OK);
    CheckNone("set to nothing");
    ok_hex(pSetRestrictedErrorInfo(Kept), S_OK);
    ok_hex(pRoCaptureErrorContext(E_FAIL), S_OK);
    CheckError("captured over a set error", E_FAIL, L"keep");

    Match = NULL;
    ok_hex(pSetRestrictedErrorInfo(Kept), S_OK);
    ok_hex(pRoGetMatchingRestrictedErrorInfo(E_FAIL, &Match), S_OK);
    ok(Match != NULL, "no match for the error\n");
    if (Match)
        IRestrictedErrorInfo_Release(Match);
    Match = NULL;
    ok_hex(pRoGetMatchingRestrictedErrorInfo(E_ABORT, &Match), S_OK);
    ok(Match != NULL, "no new information for another error\n");
    if (Match)
        IRestrictedErrorInfo_Release(Match);
    pRoClearError();
    IRestrictedErrorInfo_Release(Kept);
}

static void TestTransform(void)
{
    pRoOriginateErrorW(E_FAIL, 0, L"first");
    ok(pRoTransformErrorW(E_FAIL, E_ABORT, 0, L"second") == TRUE, "nothing transformed\n");
    CheckError("transformed", E_ABORT, L"second");
    ok(pRoTransformErrorW(E_FAIL, E_FAIL, 0, L"second") == FALSE, "transformed to itself\n");
    CheckNone("transformed to itself");
}

static void TestFlags(void)
{
    static const struct
    {
        UINT32 Flags;
        BOOL Stored;
    } Tests[] = { { 0, FALSE }, { 1, FALSE }, { 2, FALSE }, { 3, FALSE }, { 4, TRUE }, { 8, FALSE } };
    UINT32 Old = 77;
    UINT i;

    ok_hex(pRoGetErrorReportingFlags(&Old), S_OK);
    ok_int(Old, 4);
    for (i = 0; i < _countof(Tests); i++)
    {
        ok_hex(pRoSetErrorReportingFlags(Tests[i].Flags), S_OK);
        ok(pRoOriginateErrorW(E_FAIL, 0, L"flag") == TRUE, "flags %u: nothing originated\n", Tests[i].Flags);
        winetest_push_context("flags %u", Tests[i].Flags);
        if (Tests[i].Stored)
            CheckError("with flags", E_FAIL, L"flag");
        else
            CheckNone("with flags");
        winetest_pop_context();
        pRoClearError();
    }
    ok_hex(pRoSetErrorReportingFlags(Old), S_OK);
}

static DWORD WINAPI OtherThread(LPVOID Parameter)
{
    CheckNone("another thread");
    ok_hex(pRoCaptureErrorContext(E_ABORT), S_OK);
    CheckError("another thread", E_ABORT, NULL);
    return 0;
}

static void TestThreads(void)
{
    HANDLE Thread;

    pRoOriginateErrorW(E_FAIL, 0, L"mine");
    Thread = CreateThread(NULL, 0, OtherThread, NULL, 0, NULL);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    CheckError("after another thread", E_FAIL, L"mine");
}

START_TEST(RestrictedErrorInfo)
{
    HMODULE Combase = LoadLibraryW(L"combase.dll"), Automation = LoadLibraryW(L"oleaut32.dll");
    BOOL Missing = FALSE;
    int Pass;

#define LOAD(Module, Name) \
    p##Name = (void *)GetProcAddress(Module, #Name); \
    ok(p##Name != NULL, #Name " is missing\n"); \
    Missing = Missing || !p##Name;

    LOAD(Combase, RoCaptureErrorContext)
    LOAD(Combase, RoClearError)
    LOAD(Combase, GetRestrictedErrorInfo)
    LOAD(Combase, SetRestrictedErrorInfo)
    LOAD(Combase, RoOriginateErrorW)
    LOAD(Combase, RoTransformErrorW)
    LOAD(Combase, RoGetErrorReportingFlags)
    LOAD(Combase, RoSetErrorReportingFlags)
    LOAD(Combase, RoGetMatchingRestrictedErrorInfo)
    LOAD(Automation, GetErrorInfo)
    LOAD(Automation, SetErrorInfo)
    LOAD(Automation, CreateErrorInfo)
    if (Missing)
        return;

    for (Pass = 0; Pass < 2; Pass++)
    {
        winetest_push_context("%s", Pass ? "initialized" : "not initialized");
        if (Pass)
            ok_hex(CoInitializeEx(NULL, COINIT_MULTITHREADED), S_OK);
        TestCapture();
        TestOleErrors();
        TestSet();
        TestTransform();
        TestFlags();
        TestThreads();
        winetest_pop_context();
    }
    CoUninitialize();
}
