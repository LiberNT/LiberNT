/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An address in a help file is navigated to whole or not at all
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/hhctrl.ocx/help.c"
#include <hostcheck.h>

#define DIRECTORY L"C:\\help\\"

static WCHAR Navigated[8192];
static ULONG Navigations;
static DWORD LastError;

VOID WINAPI SetLastError(DWORD Error)
{
    LastError = Error;
}

DWORD WINAPI GetLastError(VOID)
{
    return LastError;
}

/* A buffer that is too small gets something that is not the path */
DWORD WINAPI GetFullPathNameW(LPCWSTR Name, DWORD Size, LPWSTR Target, LPWSTR *FilePart)
{
    DWORD Length = (DWORD)(wcslen(DIRECTORY) + wcslen(Name));

    (void)FilePart;
    if (*Name == 0)
    {
        SetLastError(ERROR_INVALID_NAME);
        return 0;
    }
    if (Length >= Size)
    {
        wcscpy(Target, L"C:\\unrelated.chm");
        return Length + 1;
    }
    wcscat(wcscpy(Target, DIRECTORY), Name);
    return Length;
}

int WINAPIV wsprintfW(LPWSTR Target, LPCWSTR Format, ...)
{
    va_list Arguments;
    int Length;

    va_start(Arguments, Format);
    Length = _vsnwprintf(Target, 1024, Format, Arguments);
    va_end(Arguments);
    return Length;
}

BSTR WINAPI SysAllocString(const OLECHAR *Text)
{
    size_t Size = (wcslen(Text) + 1) * sizeof(*Text);

    return memcpy(malloc(Size), Text, Size);
}

HRESULT WINAPI VariantClear(VARIANTARG *Variant)
{
    free(V_BSTR(Variant));
    return S_OK;
}

static HRESULT WINAPI Navigate2(IWebBrowser2 *Browser, VARIANT *Url, VARIANT *Flags, VARIANT *Frame, VARIANT *Data, VARIANT *Headers)
{
    (void)Browser; (void)Flags; (void)Frame; (void)Data; (void)Headers;
    HOST_CHECK(V_VT(Url) == VT_BSTR);
    wcscpy(Navigated, V_BSTR(Url));
    Navigations++;
    return S_OK;
}

static BOOL Navigate(ULONG FullPathLength, LPWSTR Name, LPCWSTR Topic)
{
    static IWebBrowser2Vtbl Methods = { .Navigate2 = Navigate2 };
    static IWebBrowser2 Browser = { &Methods };
    static WebBrowserContainer Container = { .web_browser = &Browser };
    static HHInfo Viewer = { .web_browser = &Container };
    ULONG Index, Length = FullPathLength - (ULONG)wcslen(DIRECTORY);

    for (Index = 0; Index < Length; Index++)
        Name[Index] = L'h';
    wcscpy(Name + Length - 4, L".chm");
    Navigations = 0;
    Navigated[0] = 0;
    return NavigateToChm(&Viewer, Name, Topic);
}

static VOID CheckReached(ULONG FullPathLength, LPCWSTR Topic, LPCWSTR End)
{
    WCHAR Name[2048], Expected[8192];

    HOST_CHECK_MSG(Navigate(FullPathLength, Name, Topic), "%u characters", FullPathLength);
    HOST_CHECK_MSG(Navigations == 1, "%u characters: %u navigations", FullPathLength, Navigations);
    wcscat(wcscat(wcscpy(Expected, L"mk:@MSITStore:" DIRECTORY), Name), End);
    HOST_CHECK_MSG(!wcscmp(Navigated, Expected), "%u characters: another address", FullPathLength);
}

static VOID CheckRefused(ULONG FullPathLength)
{
    WCHAR Name[2048];

    HOST_CHECK_MSG(!Navigate(FullPathLength, Name, L"topic.htm"), "%u characters: result is success", FullPathLength);
    HOST_CHECK_MSG(Navigations == 0, "%u characters: another file was navigated to", FullPathLength);
}

static VOID CheckLongTopic(ULONG Length)
{
    WCHAR Topic[4096], End[4096];
    ULONG Index;

    for (Index = 0; Index < Length; Index++)
        Topic[Index] = L't';
    Topic[Length] = 0;
    CheckReached(20, Topic, wcscat(wcscpy(End, L"::/"), Topic));
}

int main(void)
{
    WCHAR Name[2048];

    CheckReached(20, L"topic.htm", L"::/topic.htm");
    CheckReached(20, L"/topic.htm", L"::/topic.htm");
    CheckReached(MAX_PATH - 1, L"topic.htm", L"::/topic.htm");
    CheckReached(20, L"", L"::/");
    CheckLongTopic(900);
    CheckLongTopic(1100);
    CheckLongTopic(3000);
    HOST_CHECK(!Navigate(20, Name, NULL));
    HOST_CHECK_MSG(Navigations == 0, "a missing topic was navigated to");
    CheckRefused(MAX_PATH);
    CheckRefused(MAX_PATH + 1);
    CheckRefused(1000);
    return HOST_CHECK_DONE();
}
