/*
 * PROJECT:     LiberNT Web Browser
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Minimal web browser on the LiberNT web view, installed as iexplore.exe
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stdarg.h>
#include <stdlib.h>
#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <wingdi.h>
#include <winuser.h>
#include <winhttp.h>
#include <objbase.h>
#include <gdiplus.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <strsafe.h>

#include <libernt/lntweb.h>

#include "bookmarks.h"
#include "browser.h"
#include "console.h"
#include "downloads.h"
#include "glyph.h"
#include "plainview.h"
#include "recent.h"
#include "resource.h"
#include "startpage.h"

#define WB_CLASS_NAME L"LiberNTWebBrowser"
#define WB_PROGRESS_CLASS_NAME L"LiberNTWebBrowserProgress"
#define WB_USER_AGENT_TEXT "Mozilla/5.0 (Windows NT 10.0; Win64; x64) LiberNT-WebBrowser/1.0"
#define WB_WIDEN_(Text) L##Text
#define WB_WIDEN(Text) WB_WIDEN_(Text)
#define WB_USER_AGENT WB_WIDEN(WB_USER_AGENT_TEXT)
#define WB_URL_LENGTH 4096
#define WB_TEXT_LENGTH 512
#define WB_TITLE_LENGTH 1024
#define WB_MAX_BODY (16 * 1024 * 1024)
#define WB_READ_CHUNK (64 * 1024)
#define WB_HISTORY 64
#define WM_WB_PAGE (WM_APP + 1)
#define WB_ID_BACK 101
#define WB_ID_FORWARD 102
#define WB_ID_RELOAD 103
#define WB_ID_ADDRESS 104
#define WB_ID_VIEW 105
#define WB_ID_STATUS 106
#define WB_ID_MENU 107
#define WB_ID_PROGRESS 108
#define WB_ID_ENGINE 109
#define WB_ID_DOWNLOADS 110
#define WB_ID_CONSOLE 111
#define WB_ID_STAR 112
#define WB_ID_BOOKMARKS 113
#define WB_SETTINGS_KEY L"Software\\LiberNT\\Web Browser"
#define WB_ENGINE_VALUE L"SearchEngine"
#define WB_BAR_HEIGHT 48
#define WB_BAR_ITEM 34
#define WB_BAR_ICON 16
#define WB_BAR_ARROW 12
#define WB_ENGINE_WIDTH 40
#define WB_ENGINE_HEIGHT 26
#define WB_COLOR_ICON RGB(33, 33, 33)
#define WB_COLOR_ICON_DISABLED RGB(170, 170, 170)
#define WB_COLOR_HOT RGB(222, 222, 222)
#define WB_COLOR_PRESSED RGB(204, 204, 204)
#define WB_COLOR_FOCUS RGB(140, 140, 140)
#define WB_TIMER_PROGRESS 1
#define WB_TIMER_ANIMATE 2

typedef struct _WB_REQUEST
{
    LONG Sequence;
    BOOL Push;
    PWSTR Url;
    PWSTR Method;
    char *Body;
    DWORD BodyLength;
    PWSTR Headers;
    BOOL Source;
    BOOL Save;
    PWSTR Name;
} WB_REQUEST;

typedef struct _WB_RESPONSE
{
    LONG Sequence;
    BOOL Push;
    DWORD Error;
    DWORD Status;
    WCHAR Url[WB_URL_LENGTH];
    WCHAR ContentType[WB_TEXT_LENGTH];
    WCHAR Disposition[WB_TEXT_LENGTH];
    char *Body;
    SIZE_T Length;
    BOOL WantHeaders;
    LNTWEB_RECEIVE_ROUTINE Receive;
    PVOID Receiver;
    DWORD Disabled;
    char *Headers;
    BOOL Download;
    BOOL Source;
    BOOL Save;
    WCHAR Name[MAX_PATH];
    DOWNLOAD *File;
} WB_RESPONSE;

static HINSTANCE Instance;
static HWND MainWindow;
static HWND AddressBox;
static HWND BackButton;
static HWND ForwardButton;
static HWND ReloadButton;
static HWND MenuButton;
static HWND DownloadsButton;
static HWND ConsoleWindow;
static HWND StarButton;
static HWND BookmarksBar;
static int BookmarksShown;
static HWND EngineButton;
static HWND Progress;
static HWND StatusBar;
static HWND WebWindow;
static HFONT UiFont;
static HWND HotButton;
static RECT AddressFrame;
static HICON BarIcons[8][2];
static HICON EngineIcons[2];
static HICON ArrowIcon;
static HWND ToolTips;
static BOOL EngineMenuOpen;
static BROWSER_SEARCH SearchEngine;
static PFN_LNTWEB_LOAD WebLoad;
static HINTERNET Session;
static LONG NavigationSequence;
static PWSTR History[WB_HISTORY];
static int HistoryCount;
static int HistoryIndex = -1;
static WCHAR CurrentUrl[WB_URL_LENGTH];
static WCHAR CurrentTitle[WB_TITLE_LENGTH];
static WCHAR StatusBase[WB_TEXT_LENGTH + MAX_PATH];
static char *CurrentSource;
static SIZE_T CurrentSourceLength;
static BOOL CurrentSourceHtml;
static BOOL Loading;
static CRITICAL_SECTION RequestLock;
static HINTERNET ActiveRequest;
static volatile LONG64 ProgressRead;
static volatile LONG64 ProgressTotal;
static LONG ProgressPhase;
static int Dpi = 96;

static int
Scale(int Value)
{
    return MulDiv(Value, Dpi, 96);
}

static PWSTR
Utf8ToWide(const char *Text)
{
    int Length = MultiByteToWideChar(CP_UTF8, 0, Text, -1, NULL, 0);
    PWSTR Wide = Length > 0 ? malloc(Length * sizeof(WCHAR)) : NULL;

    if (Wide && !MultiByteToWideChar(CP_UTF8, 0, Text, -1, Wide, Length))
    {
        free(Wide);
        Wide = NULL;
    }
    return Wide;
}

static char *
WideToUtf8(PCWSTR Text)
{
    int Length = WideCharToMultiByte(CP_UTF8, 0, Text, -1, NULL, 0, NULL, NULL);
    char *Utf8 = Length > 0 ? malloc(Length) : NULL;

    if (Utf8 && !WideCharToMultiByte(CP_UTF8, 0, Text, -1, Utf8, Length, NULL, NULL))
    {
        free(Utf8);
        Utf8 = NULL;
    }
    return Utf8;
}

static char *
ToUtf8(const char *Body, SIZE_T Length, UINT CodePage, SIZE_T *OutLength)
{
    char *Result;
    PWSTR Wide;
    int WideLength, Utf8Length;

    if (Length > MAXINT)
        return NULL;
    if (!CodePage || !Length)
    {
        Result = malloc(Length + 1);
        if (Result)
        {
            memcpy(Result, Body, Length);
            Result[Length] = 0;
            *OutLength = Length;
        }
        return Result;
    }
    WideLength = MultiByteToWideChar(CodePage, 0, Body, (int)Length, NULL, 0);
    Wide = WideLength > 0 ? malloc(WideLength * sizeof(WCHAR)) : NULL;
    if (!Wide)
        return ToUtf8(Body, Length, 0, OutLength);
    MultiByteToWideChar(CodePage, 0, Body, (int)Length, Wide, WideLength);
    Utf8Length = WideCharToMultiByte(CP_UTF8, 0, Wide, WideLength, NULL, 0, NULL, NULL);
    Result = Utf8Length > 0 ? malloc((size_t)Utf8Length + 1) : NULL;
    if (Result)
    {
        WideCharToMultiByte(CP_UTF8, 0, Wide, WideLength, Result, Utf8Length, NULL, NULL);
        Result[Utf8Length] = 0;
        *OutLength = (SIZE_T)Utf8Length;
    }
    free(Wide);
    return Result;
}

static void
LoadText(UINT Id, PWSTR Buffer, int Size)
{
    if (!LoadStringW(Instance, Id, Buffer, Size))
        Buffer[0] = 0;
}

static void
SetStatus(UINT Id, PCWSTR Argument)
{
    WCHAR Format[WB_TEXT_LENGTH], Text[WB_TEXT_LENGTH + MAX_PATH];

    LoadText(Id, Format, ARRAYSIZE(Format));
    StringCchPrintfW(Text, ARRAYSIZE(Text), Format, Argument ? Argument : L"");
    StringCchCopyW(StatusBase, ARRAYSIZE(StatusBase), Text);
    SendMessageW(StatusBar, SB_SETTEXTW, 0, (LPARAM)StatusBase);
}

static BOOL
StartsWithNoCase(PCWSTR Text, PCWSTR Prefix)
{
    return !_wcsnicmp(Text, Prefix, wcslen(Prefix));
}

static BOOL
QueryText(HINTERNET Request, DWORD Level, PWSTR Buffer, DWORD Characters)
{
    DWORD Size = Characters * sizeof(WCHAR);

    if (WinHttpQueryHeaders(Request, Level, WINHTTP_HEADER_NAME_BY_INDEX, Buffer, &Size, WINHTTP_NO_HEADER_INDEX))
        return TRUE;
    Buffer[0] = 0;
    return FALSE;
}

static BOOL
ShouldDownload(const WB_RESPONSE *Response)
{
    char ContentType[WB_TEXT_LENGTH];

    if (Response->Status < 200 || Response->Status >= 300)
        return FALSE;
    if (Response->Save || !_wcsnicmp(Response->Disposition, L"attachment", 10))
        return TRUE;
    if (!WideCharToMultiByte(CP_UTF8, 0, Response->ContentType, -1, ContentType, sizeof(ContentType), NULL, NULL))
        ContentType[0] = 0;
    return BrowserContentKind(ContentType) == BrowserContentDownload;
}

static void
ReportProgress(LONG Progress, SIZE_T Length)
{
    if (Progress && Progress == NavigationSequence)
        InterlockedExchange64(&ProgressRead, (LONG64)Length);
}

static DWORD
ReadToMemory(HINTERNET Request, WB_RESPONSE *Response, LONG Progress)
{
    for (;;)
    {
        DWORD Available = 0, Read = 0;
        char *Grown;

        if (!WinHttpQueryDataAvailable(Request, &Available))
            return GetLastError();
        if (!Available)
            return NO_ERROR;
        if (Available > WB_READ_CHUNK)
            Available = WB_READ_CHUNK;
        if (Response->Length + Available > WB_MAX_BODY)
            return NO_ERROR;
        Grown = realloc(Response->Body, Response->Length + Available + 1);
        if (!Grown)
            return ERROR_NOT_ENOUGH_MEMORY;
        Response->Body = Grown;
        if (!WinHttpReadData(Request, Response->Body + Response->Length, Available, &Read))
            return GetLastError();
        if (!Read)
            return NO_ERROR;
        Response->Length += Read;
        Response->Body[Response->Length] = 0;
        ReportProgress(Progress, Response->Length);
    }
}

static DWORD
ReadToReceiver(HINTERNET Request, WB_RESPONSE *Response)
{
    DWORD Available, Error = NO_ERROR, Read;
    char *Buffer;

    if (!Response->Receive(Response->Receiver, Response->Status, Response->Headers ? Response->Headers : "", NULL, 0))
        return ERROR_CANCELLED;
    Buffer = malloc(WB_READ_CHUNK);
    if (!Buffer)
        return ERROR_NOT_ENOUGH_MEMORY;
    for (;;)
    {
        Available = Read = 0;
        if (!WinHttpQueryDataAvailable(Request, &Available) ||
            (Available && !WinHttpReadData(Request, Buffer, min(Available, WB_READ_CHUNK), &Read)))
        {
            Error = GetLastError();
            break;
        }
        if (!Read)
            break;
        if (Response->Length + Read > WB_MAX_BODY)
        {
            Error = ERROR_FILE_TOO_LARGE;
            break;
        }
        Response->Length += Read;
        if (!Response->Receive(Response->Receiver, Response->Status, NULL, Buffer, Read))
        {
            Error = ERROR_CANCELLED;
            break;
        }
    }
    free(Buffer);
    return Error;
}

static DWORD
ReadLocalFile(PCWSTR Path, WB_RESPONSE *Response)
{
    HANDLE File;
    LARGE_INTEGER Size;
    DWORD Error = NO_ERROR, Read = 0;

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return GetLastError();
    if (!GetFileSizeEx(File, &Size))
        Error = GetLastError();
    else if (Size.QuadPart > WB_MAX_BODY)
        Error = ERROR_FILE_TOO_LARGE;
    else
    {
        Response->Body = malloc((SIZE_T)Size.QuadPart + 1);
        if (!Response->Body)
            Error = ERROR_NOT_ENOUGH_MEMORY;
        else if (!ReadFile(File, Response->Body, (DWORD)Size.QuadPart, &Read, NULL))
            Error = GetLastError();
    }
    CloseHandle(File);
    if (Error != NO_ERROR)
    {
        free(Response->Body);
        Response->Body = NULL;
        return Error;
    }
    Response->Body[Read] = 0;
    Response->Length = Read;
    return NO_ERROR;
}

static DWORD
FileFetch(PCWSTR Url, PCWSTR Method, LONG Progress, WB_RESPONSE *Response)
{
    char *Utf8Url = WideToUtf8(Url), *Path = malloc(WB_URL_LENGTH);
    PWSTR WidePath = NULL;
    DWORD Error = ERROR_WINHTTP_INVALID_URL;

    if (_wcsicmp(Method, L"GET") != 0)
        Error = ERROR_INVALID_PARAMETER;
    else if (!Utf8Url || !Path)
        Error = ERROR_NOT_ENOUGH_MEMORY;
    else if (BrowserFilePath(Utf8Url, Path, WB_URL_LENGTH))
    {
        WidePath = Utf8ToWide(Path);
        Error = WidePath ? ReadLocalFile(WidePath, Response) : ERROR_NOT_ENOUGH_MEMORY;
    }
    if (Error == NO_ERROR)
    {
        /* TODO: open local files the page view cannot show with their associated program */
        Response->Status = 200;
        if (!MultiByteToWideChar(CP_UTF8, 0, BrowserFileType(Path), -1, Response->ContentType,
                                 ARRAYSIZE(Response->ContentType)))
        {
            Response->ContentType[0] = 0;
        }
        StringCchCopyW(Response->Url, ARRAYSIZE(Response->Url), Url);
        if (Progress && Progress == NavigationSequence)
            InterlockedExchange64(&ProgressTotal, (LONG64)Response->Length);
        ReportProgress(Progress, Response->Length);
    }
    free(WidePath);
    free(Path);
    free(Utf8Url);
    return Error;
}

static void
DownloadName(const WB_RESPONSE *Response, PWSTR Result, size_t Size)
{
    char Disposition[WB_TEXT_LENGTH], ContentType[WB_TEXT_LENGTH], *Url = WideToUtf8(Response->Url), Name[MAX_PATH];
    PWSTR WideName;

    if (!WideCharToMultiByte(CP_UTF8, 0, Response->Disposition, -1, Disposition, sizeof(Disposition), NULL, NULL))
        Disposition[0] = 0;
    if (Response->Name[0] && !StrStrIW(Response->Disposition, L"filename"))
    {
        char *Suggested = WideToUtf8(Response->Name);
        BrowserSuggestedName(Suggested, Url, Name, sizeof(Name));
        free(Suggested);
    }
    else
    {
        BrowserFileName(Disposition, Url, Name, sizeof(Name));
    }
    free(Url);
    if (!WideCharToMultiByte(CP_UTF8, 0, Response->ContentType, -1, ContentType, sizeof(ContentType), NULL, NULL))
        ContentType[0] = 0;
    if (BrowserContentKind(ContentType) == BrowserContentHtml && !strchr(Name, '.'))
        StringCchCatA(Name, sizeof(Name), ".html");
    WideName = Utf8ToWide(Name);
    StringCchCopyW(Result, Size, WideName ? WideName : L"download");
    free(WideName);
}

/* Takes the request over from the page: the page goes on, and Stop or another address no longer end the download */
static DWORD
StartDownload(HINTERNET *Request, LONG Sequence, WB_RESPONSE *Response)
{
    DOWNLOAD *Download = calloc(1, sizeof(*Download));
    WCHAR Total[32];
    DWORD Size = sizeof(Total);
    BOOL Active;

    if (!Download)
        return ERROR_NOT_ENOUGH_MEMORY;
    Download->Sequence = Sequence;
    Download->Ask = Response->Save;
    DownloadName(Response, Download->Name, ARRAYSIZE(Download->Name));
    if (WinHttpQueryHeaders(*Request, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, Total, &Size,
                            WINHTTP_NO_HEADER_INDEX))
    {
        Download->Total = _wcstoui64(Total, NULL, 10);
    }
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &Download->Thread, SYNCHRONIZE, FALSE, 0);
    EnterCriticalSection(&RequestLock);
    Active = ActiveRequest == *Request;
    if (Active)
        ActiveRequest = NULL;
    LeaveCriticalSection(&RequestLock);
    Download->Request = Active ? *Request : NULL;
    *Request = NULL;
    if (!Active || !PostMessageW(MainWindow, WM_WB_DOWNLOAD, 0, (LPARAM)Download))
    {
        if (Download->Request)
            WinHttpCloseHandle(Download->Request);
        if (Download->Thread)
            CloseHandle(Download->Thread);
        free(Download);
        return ERROR_WINHTTP_OPERATION_CANCELLED;
    }
    Response->File = Download;
    DownloadReceive(Download);
    PostMessageW(MainWindow, WM_WB_DOWNLOADED, 0, (LPARAM)Download);
    return NO_ERROR;
}

static DWORD
HttpFetch(PCWSTR Url, PCWSTR Method, const char *Body, DWORD BodyLength, PCWSTR Headers, BOOL AllowDownload,
          LONG Progress, WB_RESPONSE *Response)
{
    URL_COMPONENTSW Parts;
    WCHAR Host[256];
    PWSTR Path;
    HINTERNET Connect = NULL, Request = NULL;
    DWORD Error = NO_ERROR, Size, Option, PathLength;
    PWSTR Hash;

    if (!_wcsnicmp(Url, L"file:", 5))
        return FileFetch(Url, Method, Progress, Response);
    ZeroMemory(&Parts, sizeof(Parts));
    Parts.dwStructSize = sizeof(Parts);
    Parts.dwHostNameLength = (DWORD)-1;
    Parts.dwUrlPathLength = (DWORD)-1;
    Parts.dwExtraInfoLength = (DWORD)-1;
    if (!WinHttpCrackUrl(Url, 0, 0, &Parts) || !Parts.dwHostNameLength || Parts.dwHostNameLength >= ARRAYSIZE(Host) ||
        (Parts.nScheme != INTERNET_SCHEME_HTTP && Parts.nScheme != INTERNET_SCHEME_HTTPS))
    {
        return ERROR_WINHTTP_INVALID_URL;
    }
    CopyMemory(Host, Parts.lpszHostName, Parts.dwHostNameLength * sizeof(WCHAR));
    Host[Parts.dwHostNameLength] = 0;
    PathLength = Parts.dwUrlPathLength + Parts.dwExtraInfoLength;
    Path = malloc((PathLength + 2) * sizeof(WCHAR));
    if (!Path)
        return ERROR_NOT_ENOUGH_MEMORY;
    Path[0] = L'/';
    Path[1] = 0;
    if (PathLength)
    {
        PCWSTR Source = Parts.dwUrlPathLength ? Parts.lpszUrlPath : Parts.lpszExtraInfo;
        BOOL Rooted = Source[0] == L'/';
        CopyMemory(Path + (Rooted ? 0 : 1), Source, PathLength * sizeof(WCHAR));
        Path[PathLength + (Rooted ? 0 : 1)] = 0;
        Hash = wcschr(Path, L'#');
        if (Hash)
            *Hash = 0;
    }

    Connect = WinHttpConnect(Session, Host, Parts.nPort, 0);
    if (Connect)
    {
        Request = WinHttpOpenRequest(Connect, Method, Path, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                     Parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
    }
    free(Path);
    if (!Request)
    {
        Error = GetLastError();
        goto Cleanup;
    }
    if (Progress)
    {
        EnterCriticalSection(&RequestLock);
        if (Progress == NavigationSequence)
            ActiveRequest = Request;
        LeaveCriticalSection(&RequestLock);
    }
    Option = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(Request, WINHTTP_OPTION_REDIRECT_POLICY, &Option, sizeof(Option));
    Option = WINHTTP_DECOMPRESSION_FLAG_ALL;
    WinHttpSetOption(Request, WINHTTP_OPTION_DECOMPRESSION, &Option, sizeof(Option));
    if (Response->Disabled &&
        !WinHttpSetOption(Request, WINHTTP_OPTION_DISABLE_FEATURE, &Response->Disabled, sizeof(Response->Disabled)))
    {
        Error = GetLastError();
        goto Cleanup;
    }
    if (!WinHttpSendRequest(Request, Headers && Headers[0] ? Headers : WINHTTP_NO_ADDITIONAL_HEADERS,
                            Headers && Headers[0] ? (DWORD)-1 : 0, (LPVOID)Body, BodyLength, BodyLength, 0) ||
        !WinHttpReceiveResponse(Request, NULL))
    {
        Error = GetLastError();
        goto Cleanup;
    }

    Size = sizeof(Response->Status);
    if (!WinHttpQueryHeaders(Request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                             &Response->Status, &Size, WINHTTP_NO_HEADER_INDEX))
    {
        Response->Status = 0;
    }
    QueryText(Request, WINHTTP_QUERY_CONTENT_TYPE, Response->ContentType, ARRAYSIZE(Response->ContentType));
    Size = sizeof(Response->Disposition);
    if (!WinHttpQueryHeaders(Request, WINHTTP_QUERY_CUSTOM, L"Content-Disposition", Response->Disposition, &Size,
                             WINHTTP_NO_HEADER_INDEX))
    {
        Response->Disposition[0] = 0;
    }
    Size = sizeof(Response->Url);
    if (!WinHttpQueryOption(Request, WINHTTP_OPTION_URL, Response->Url, &Size))
        StringCchCopyW(Response->Url, ARRAYSIZE(Response->Url), Url);
    if (Progress && Progress == NavigationSequence)
    {
        DWORD Total = 0;
        Size = sizeof(Total);
        if (WinHttpQueryHeaders(Request, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &Total, &Size, WINHTTP_NO_HEADER_INDEX))
        {
            InterlockedExchange64(&ProgressTotal, Total);
        }
    }
    if (Response->WantHeaders)
    {
        PWSTR Raw;
        Size = 0;
        WinHttpQueryHeaders(Request, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX, NULL, &Size,
                            WINHTTP_NO_HEADER_INDEX);
        Raw = Size ? malloc(Size + sizeof(WCHAR)) : NULL;
        if (Raw && WinHttpQueryHeaders(Request, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX, Raw, &Size,
                                       WINHTTP_NO_HEADER_INDEX))
        {
            Raw[Size / sizeof(WCHAR)] = 0;
            Response->Headers = WideToUtf8(Raw);
        }
        free(Raw);
    }
    if (AllowDownload && ShouldDownload(Response))
    {
        Response->Download = TRUE;
        Error = StartDownload(&Request, Progress, Response);
        goto Cleanup;
    }
    Error = Response->Receive ? ReadToReceiver(Request, Response) : ReadToMemory(Request, Response, Progress);

Cleanup:
    if (Request && Progress)
    {
        EnterCriticalSection(&RequestLock);
        if (ActiveRequest == Request)
            ActiveRequest = NULL;
        else
            Request = NULL;
        LeaveCriticalSection(&RequestLock);
    }
    if (Request)
        WinHttpCloseHandle(Request);
    if (Connect)
        WinHttpCloseHandle(Connect);
    return Error;
}

static void
FreeResponse(WB_RESPONSE *Response)
{
    if (!Response)
        return;
    free(Response->Body);
    free(Response->Headers);
    free(Response);
}

static DWORD WINAPI
NavigateThread(LPVOID Context)
{
    WB_REQUEST *Request = Context;
    WB_RESPONSE *Response = calloc(1, sizeof(*Response));

    if (Response)
    {
        Response->Sequence = Request->Sequence;
        Response->Push = Request->Push;
        Response->Source = Request->Source;
        Response->Save = Request->Save;
        if (Request->Name)
            StringCchCopyW(Response->Name, ARRAYSIZE(Response->Name), Request->Name);
        StringCchCopyW(Response->Url, ARRAYSIZE(Response->Url), Request->Url);
        Response->Error = HttpFetch(Request->Url, Request->Method, Request->Body, Request->BodyLength, Request->Headers,
                                    !Request->Source, Request->Sequence, Response);
        if (Response->File || !PostMessageW(MainWindow, WM_WB_PAGE, 0, (LPARAM)Response))
            FreeResponse(Response);
    }
    free(Request->Url);
    free(Request->Method);
    free(Request->Body);
    free(Request->Headers);
    free(Request->Name);
    free(Request);
    return 0;
}

static void
AbortActive(void)
{
    EnterCriticalSection(&RequestLock);
    if (ActiveRequest)
    {
        WinHttpCloseHandle(ActiveRequest);
        ActiveRequest = NULL;
    }
    LeaveCriticalSection(&RequestLock);
}

static void
SetLoading(BOOL Value)
{
    WCHAR Text[64];

    Loading = Value;
    LoadText(Value ? IDS_STOP : IDS_RELOAD, Text, ARRAYSIZE(Text));
    SetWindowTextW(ReloadButton, Text);
    InvalidateRect(ReloadButton, NULL, FALSE);
    ProgressPhase = 0;
    ShowWindow(Progress, Value ? SW_SHOWNA : SW_HIDE);
    if (Value)
    {
        SetTimer(MainWindow, WB_TIMER_PROGRESS, 300, NULL);
        SetTimer(MainWindow, WB_TIMER_ANIMATE, 30, NULL);
    }
    else
    {
        KillTimer(MainWindow, WB_TIMER_PROGRESS);
        KillTimer(MainWindow, WB_TIMER_ANIMATE);
    }
}

static LRESULT CALLBACK
ProgressProc(HWND Hwnd, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_PAINT)
    {
        PAINTSTRUCT Paint;
        HDC Dc = BeginPaint(Hwnd, &Paint);
        LONG64 Received = ProgressRead, Expected = ProgressTotal;
        RECT Client, Part;

        GetClientRect(Hwnd, &Client);
        FillRect(Dc, &Client, GetSysColorBrush(COLOR_BTNFACE));
        Part = Client;
        if (Expected > 0)
        {
            Part.right = (LONG)(Client.right * min(Received, Expected) / Expected);
        }
        else
        {
            LONG Width = max(Client.right / 4, 1), Span = Client.right + Width;
            Part.left = ProgressPhase % Span - Width;
            Part.right = Part.left + Width;
        }
        SetDCBrushColor(Dc, WB_COLOR_FOCUS);
        FillRect(Dc, &Part, GetStockObject(DC_BRUSH));
        EndPaint(Hwnd, &Paint);
        return 0;
    }
    if (Message == WM_ERASEBKGND)
        return TRUE;
    return DefWindowProcW(Hwnd, Message, WParam, LParam);
}

static void
ShowProgress(void)
{
    WCHAR Read[32], Total[32], Format[WB_TEXT_LENGTH], Text[WB_TEXT_LENGTH];
    LONG64 Received = ProgressRead, Expected = ProgressTotal;

    if (!Loading || !Received)
        return;
    StrFormatByteSizeW(Received, Read, ARRAYSIZE(Read));
    if (Expected > 0)
    {
        StrFormatByteSizeW(Expected, Total, ARRAYSIZE(Total));
        LoadText(IDS_RECEIVED_OF, Format, ARRAYSIZE(Format));
        StringCchPrintfW(Text, ARRAYSIZE(Text), Format, Read, Total);
    }
    else
    {
        LoadText(IDS_RECEIVED, Format, ARRAYSIZE(Format));
        StringCchPrintfW(Text, ARRAYSIZE(Text), Format, Read);
    }
    StringCchCopyW(StatusBase, ARRAYSIZE(StatusBase), Text);
    SendMessageW(StatusBar, SB_SETTEXTW, 0, (LPARAM)StatusBase);
}

static void
SetSecurity(PCWSTR Url)
{
    WCHAR Text[64] = L"";

    if (StartsWithNoCase(Url, L"view-source:"))
        Url += 12;
    if (StartsWithNoCase(Url, L"https://"))
        LoadText(IDS_SECURE, Text, ARRAYSIZE(Text));
    else if (StartsWithNoCase(Url, L"http://"))
        LoadText(IDS_NOT_SECURE, Text, ARRAYSIZE(Text));
    SendMessageW(StatusBar, SB_SETTEXTW, 1, (LPARAM)Text);
}

static void
ShowAddress(PCWSTR Url)
{
    if (!SendMessageW(AddressBox, EM_GETMODIFY, 0, 0))
        SetWindowTextW(AddressBox, _wcsicmp(Url, L"about:blank") ? Url : L"");
}

static void
Stop(void)
{
    if (!Loading)
        return;
    InterlockedIncrement(&NavigationSequence);
    AbortActive();
    SetLoading(FALSE);
    SetWindowTextW(AddressBox, _wcsicmp(CurrentUrl, L"about:blank") ? CurrentUrl : L"");
    SetStatus(IDS_STOPPED, NULL);
}

static void
UpdateButtons(void)
{
    HWND Focus = GetFocus();

    EnableWindow(BackButton, HistoryIndex > 0);
    EnableWindow(ForwardButton, HistoryIndex >= 0 && HistoryIndex < HistoryCount - 1);
    if (Focus && !IsWindowEnabled(Focus) && (Focus == BackButton || Focus == ForwardButton))
        SetFocus(WebWindow);
}

static void
PushHistory(PCWSTR Url)
{
    PWSTR Copy = _wcsdup(Url);

    if (!Copy)
        return;
    while (HistoryCount > HistoryIndex + 1)
        free(History[--HistoryCount]);
    if (HistoryCount == WB_HISTORY)
    {
        free(History[0]);
        MoveMemory(History, History + 1, (WB_HISTORY - 1) * sizeof(History[0]));
        HistoryCount--;
    }
    History[HistoryCount++] = Copy;
    HistoryIndex = HistoryCount - 1;
}

static BOOL
CanBookmark(void)
{
    return CurrentUrl[0] && _wcsicmp(CurrentUrl, L"about:blank") && !StartsWithNoCase(CurrentUrl, L"view-source:");
}

static void
UpdateStar(void)
{
    WCHAR Text[WB_TEXT_LENGTH];

    LoadText(BookmarksContain(CurrentUrl) ? IDS_EDIT_BOOKMARK : IDS_ADD_BOOKMARK, Text, ARRAYSIZE(Text));
    SetWindowTextW(StarButton, Text);
    EnableWindow(StarButton, CanBookmark());
    InvalidateRect(StarButton, NULL, FALSE);
}

static void
SetPageTitle(const char *Title)
{
    WCHAR Application[WB_TEXT_LENGTH], Format[WB_TEXT_LENGTH], Text[WB_TITLE_LENGTH + WB_TEXT_LENGTH];
    PWSTR Wide = Title && Title[0] ? Utf8ToWide(Title) : NULL;

    LoadText(IDS_APP_TITLE, Application, ARRAYSIZE(Application));
    LoadText(IDS_TITLE_FORMAT, Format, ARRAYSIZE(Format));
    if (Wide)
        StringCchPrintfW(Text, ARRAYSIZE(Text), Format, Wide);
    else
        StringCchCopyW(Text, ARRAYSIZE(Text), Application);
    SetWindowTextW(MainWindow, Text);
    StringCchCopyW(CurrentTitle, ARRAYSIZE(CurrentTitle), Wide ? Wide : L"");
    UpdateStar();
    free(Wide);
}

static void
ShowPage(const char *Html, SIZE_T Length, PCWSTR Url)
{
    char *Utf8Url = WideToUtf8(Url);

    ConsoleClear();
    if (Utf8Url && WebLoad)
        WebLoad(WebWindow, Html, Length, Utf8Url);
    free(Utf8Url);
}

static void
ShowMessage(UINT HeadingId, PCWSTR Detail, PCWSTR Url)
{
    WCHAR Heading[WB_TEXT_LENGTH];
    char *Utf8Heading, *Utf8Detail, *Page;
    size_t PageLength = 0;

    LoadText(HeadingId, Heading, ARRAYSIZE(Heading));
    Utf8Heading = WideToUtf8(Heading);
    Utf8Detail = WideToUtf8(Detail ? Detail : L"");
    Page = Utf8Heading && Utf8Detail ? BrowserMessagePage(Utf8Heading, Utf8Detail, &PageLength) : NULL;
    if (Page)
        ShowPage(Page, PageLength, Url);
    SetPageTitle(Utf8Heading);
    free(Page);
    free(Utf8Heading);
    free(Utf8Detail);
}

static void
ShowResponse(WB_RESPONSE *Response)
{
    char ContentType[WB_TEXT_LENGTH], Charset[64], Title[WB_TITLE_LENGTH], *Utf8Url;
    char *Page = NULL, *Text = NULL;
    size_t PageLength = 0;
    SIZE_T TextLength = 0;
    WCHAR Shown[WB_URL_LENGTH];

    SetLoading(FALSE);
    if (Response->Save)
    {
        ShowAddress(CurrentUrl);
        SetStatus(IDS_SAVE_FAILED, NULL);
        return;
    }
    if (Response->Error != NO_ERROR)
    {
        ShowMessage(Response->Error == ERROR_WINHTTP_SECURE_FAILURE ? IDS_CERTIFICATE : IDS_LOAD_FAILED, Response->Url,
                    Response->Url);
        SetStatus(IDS_DONE, NULL);
        return;
    }

    if (!WideCharToMultiByte(CP_UTF8, 0, Response->ContentType, -1, ContentType, sizeof(ContentType), NULL, NULL))
        ContentType[0] = 0;
    BrowserCharset(ContentType, Response->Body, Response->Length, Charset, sizeof(Charset));
    Title[0] = 0;
    free(CurrentSource);
    CurrentSource = NULL;
    CurrentSourceLength = 0;
    CurrentSourceHtml = BrowserContentKind(ContentType) == BrowserContentHtml;
    if (Response->Body && (CurrentSource = malloc(Response->Length + 1)))
    {
        memcpy(CurrentSource, Response->Body, Response->Length);
        CurrentSource[Response->Length] = 0;
        CurrentSourceLength = Response->Length;
    }
    if (Response->Source)
    {
        StringCchPrintfW(Shown, ARRAYSIZE(Shown), L"view-source:%s", Response->Url);
        Text = ToUtf8(Response->Body ? Response->Body : "", Response->Length, BrowserCodePage(Charset), &TextLength);
        Page = Text ? BrowserTextPage(Text, TextLength, &PageLength) : NULL;
        if (Page)
            ShowPage(Page, PageLength, Response->Url);
        Utf8Url = WideToUtf8(Shown);
        if (Utf8Url)
            StringCchCopyA(Title, sizeof(Title), Utf8Url);
        free(Utf8Url);
    }
    else
    {
        StringCchCopyW(Shown, ARRAYSIZE(Shown), Response->Url);
    }
    if (!Response->Source)
    switch (BrowserContentKind(ContentType))
    {
        case BrowserContentHtml:
            Text = ToUtf8(Response->Body ? Response->Body : "", Response->Length, BrowserCodePage(Charset), &TextLength);
            if (Text)
            {
                BrowserTitle(Text, TextLength, Title, sizeof(Title));
                Utf8Url = WideToUtf8(Response->Url);
                Page = BrowserSearchPage(Text, TextLength, Utf8Url, &PageLength);
                if (Utf8Url && Response->Status < 400)
                    RecentAdd(Utf8Url, Title, Text, TextLength);
                free(Utf8Url);
                if (Page)
                    ShowPage(Page, PageLength, Response->Url);
                else
                    ShowPage(Text, TextLength, Response->Url);
            }
            break;

        case BrowserContentText:
            Text = ToUtf8(Response->Body ? Response->Body : "", Response->Length, BrowserCodePage(Charset), &TextLength);
            Page = Text ? BrowserTextPage(Text, TextLength, &PageLength) : NULL;
            if (Page)
                ShowPage(Page, PageLength, Response->Url);
            break;

        case BrowserContentImage:
            Utf8Url = WideToUtf8(Response->Url);
            Page = Utf8Url ? BrowserImagePage(Utf8Url, &PageLength) : NULL;
            if (Page)
                ShowPage(Page, PageLength, Response->Url);
            free(Utf8Url);
            break;

        case BrowserContentDownload:
            ShowMessage(IDS_LOAD_FAILED, Response->Url, Response->Url);
            break;
    }
    free(Page);
    free(Text);

    StringCchCopyW(CurrentUrl, ARRAYSIZE(CurrentUrl), Shown);
    SetSecurity(CurrentUrl);
    ShowAddress(CurrentUrl);
    if (Response->Push)
        PushHistory(CurrentUrl);
    else if (HistoryIndex >= 0 && HistoryIndex < HistoryCount && wcscmp(History[HistoryIndex], CurrentUrl))
    {
        PWSTR Copy = _wcsdup(CurrentUrl);
        if (Copy)
        {
            free(History[HistoryIndex]);
            History[HistoryIndex] = Copy;
        }
    }
    UpdateButtons();
    if (Title[0])
    {
        SetPageTitle(Title);
    }
    else
    {
        char *Utf8 = WideToUtf8(CurrentUrl);
        SetPageTitle(Utf8);
        free(Utf8);
    }
    SetStatus(IDS_DONE, NULL);
}

static char *
LoadString8(UINT Id, PCWSTR Argument)
{
    WCHAR Format[WB_TEXT_LENGTH], Text[WB_TEXT_LENGTH];

    LoadText(Id, Format, ARRAYSIZE(Format));
    StringCchPrintfW(Text, ARRAYSIZE(Text), Format, Argument);
    return WideToUtf8(Text);
}

static char *
LogoUrl(UINT Id)
{
    HRSRC Resource = FindResourceW(Instance, MAKEINTRESOURCEW(Id), (PCWSTR)RT_RCDATA);
    HGLOBAL Loaded = Resource ? LoadResource(Instance, Resource) : NULL;
    const BYTE *Data = Loaded ? LockResource(Loaded) : NULL;
    size_t Length = 0;
    unsigned char *Icon = Data ? StartIcon(Data, SizeofResource(Instance, Resource), &Length) : NULL;
    char *Url = Icon ? StartDataUrl(Icon, Length) : NULL;

    free(Icon);
    return Url;
}

static BOOL
OnStartPage(void)
{
    return !_wcsicmp(CurrentUrl, L"about:blank");
}

static void
ShowStart(void)
{
    BOOL DuckDuckGo = SearchEngine == BrowserSearchDuckDuckGo;
    char *Logo = LogoUrl(DuckDuckGo ? IDR_DUCKDUCKGO : IDR_GOOGLE), *Icon = LogoUrl(IDR_DISMISS);
    char *Hint, *Heading, *Remove, *Page = NULL;
    WCHAR Engine[WB_TEXT_LENGTH];
    SIZE_T Length = 0;

    LoadText(DuckDuckGo ? IDS_DUCKDUCKGO : IDS_GOOGLE, Engine, ARRAYSIZE(Engine));
    Hint = LoadString8(IDS_START_HINT, Engine);
    Heading = LoadString8(IDS_START_HEADING, NULL);
    Remove = LoadString8(IDS_REMOVE_RECENT, NULL);
    if (Icon && Hint && Heading && Remove)
    {
        const START_TEXTS Texts = { Logo, Hint, Heading, Icon, Remove };
        Page = RecentPage(&Texts, &Length);
    }
    if (Page)
        ShowPage(Page, Length, L"about:blank");
    else
        ShowPage("<!DOCTYPE html><html><body></body></html>", 41, L"about:blank");
    free(Page);
    free(Remove);
    free(Heading);
    free(Hint);
    free(Icon);
    free(Logo);
}

static BOOL
StartRequest(WB_REQUEST *Request)
{
    URL_COMPONENTSW Parts = { sizeof(Parts) };
    WCHAR Host[256] = L"";
    HANDLE Thread;

    InterlockedExchange64(&ProgressRead, 0);
    InterlockedExchange64(&ProgressTotal, 0);
    Parts.lpszHostName = Host;
    Parts.dwHostNameLength = ARRAYSIZE(Host);
    WinHttpCrackUrl(Request->Url, 0, 0, &Parts);
    SetStatus(IDS_LOADING, Host[0] ? Host : Request->Url);
    SetLoading(TRUE);
    Thread = CreateThread(NULL, 0, NavigateThread, Request, 0, NULL);
    if (!Thread)
        return FALSE;
    CloseHandle(Thread);
    return TRUE;
}

static void
SaveTarget(PCWSTR Url, PCWSTR Name)
{
    WB_REQUEST *Request;

    if (!StartsWithNoCase(Url, L"http://") && !StartsWithNoCase(Url, L"https://"))
        return;
    Request = calloc(1, sizeof(*Request));
    if (!Request)
        return;
    Request->Save = TRUE;
    Request->Sequence = InterlockedIncrement(&NavigationSequence);
    AbortActive();
    Request->Url = _wcsdup(Url);
    Request->Method = _wcsdup(L"GET");
    Request->Name = Name ? _wcsdup(Name) : NULL;
    if (Request->Url && Request->Method && StartRequest(Request))
        return;
    SetLoading(FALSE);
    SetStatus(IDS_SAVE_FAILED, NULL);
    free(Request->Url);
    free(Request->Method);
    free(Request->Name);
    free(Request);
}

static void
Navigate(PCWSTR Url, const char *Body, SIZE_T BodyLength, PCWSTR ContentType, BOOL Push)
{
    WB_REQUEST *Request;

    if (GetFocus() != AddressBox)
        SendMessageW(AddressBox, EM_SETMODIFY, FALSE, 0);
    if (!_wcsicmp(Url, L"about:blank"))
    {
        InterlockedIncrement(&NavigationSequence);
        AbortActive();
        SetLoading(FALSE);
        SetSecurity(L"");
        ShowStart();
        StringCchCopyW(CurrentUrl, ARRAYSIZE(CurrentUrl), L"about:blank");
        ShowAddress(CurrentUrl);
        if (Push)
            PushHistory(CurrentUrl);
        UpdateButtons();
        SetPageTitle(NULL);
        SetStatus(IDS_DONE, NULL);
        return;
    }
    if (BodyLength > MAXDWORD)
        return;
    Request = calloc(1, sizeof(*Request));
    if (!Request)
        return;
    Request->Source = StartsWithNoCase(Url, L"view-source:");
    if (Request->Source)
        Body = NULL;
    Request->Sequence = InterlockedIncrement(&NavigationSequence);
    AbortActive();
    Request->Push = Push;
    Request->Url = _wcsdup(Url + (Request->Source ? 12 : 0));
    Request->Method = _wcsdup(Body ? L"POST" : L"GET");
    if (Body)
    {
        Request->Body = malloc(BodyLength + 1);
        if (Request->Body)
        {
            memcpy(Request->Body, Body, BodyLength);
            Request->BodyLength = (DWORD)BodyLength;
        }
    }
    if (Body && ContentType && ContentType[0])
    {
        size_t Length = wcslen(ContentType) + 20;
        Request->Headers = malloc(Length * sizeof(WCHAR));
        if (Request->Headers)
            StringCchPrintfW(Request->Headers, Length, L"Content-Type: %s\r\n", ContentType);
    }
    if (!Request->Url || !Request->Method || (Body && !Request->Body))
        goto Failed;

    ShowAddress(Url);
    if (StartRequest(Request))
        return;

Failed:
    SetLoading(FALSE);
    free(Request->Url);
    free(Request->Method);
    free(Request->Body);
    free(Request->Headers);
    free(Request);
}

static void
NavigateUtf8(const char *Url, BOOL Push)
{
    PWSTR Wide = Utf8ToWide(Url);

    if (Wide)
        Navigate(Wide, NULL, 0, NULL, Push);
    free(Wide);
}

static void
GoTo(const char *Input)
{
    char Url[WB_URL_LENGTH];

    if (BrowserSearchUrl(SearchEngine, Input, Url, sizeof(Url)) || BrowserNormalizeUrl(Input, Url, sizeof(Url)))
    {
        NavigateUtf8(Url, TRUE);
        SetFocus(WebWindow);
    }
    else
    {
        PWSTR Text = Utf8ToWide(Input);

        ShowMessage(IDS_UNSUPPORTED, Text ? Text : L"", L"about:blank");
        free(Text);
    }
}

static void
GoToAddress(void)
{
    int Length = GetWindowTextLengthW(AddressBox);
    PWSTR Text = malloc(((size_t)Length + 1) * sizeof(WCHAR));
    char *Utf8;

    if (!Text)
        return;
    GetWindowTextW(AddressBox, Text, Length + 1);
    SendMessageW(AddressBox, EM_SETMODIFY, FALSE, 0);
    Utf8 = WideToUtf8(Text);
    if (Utf8)
        GoTo(Utf8);
    free(Utf8);
    free(Text);
}

static void
GoHistory(int Delta)
{
    int Target = HistoryIndex + Delta;

    if (Target < 0 || Target >= HistoryCount)
        return;
    HistoryIndex = Target;
    UpdateButtons();
    Navigate(History[HistoryIndex], NULL, 0, NULL, FALSE);
}

static void
Reload(void)
{
    if (CurrentUrl[0])
        Navigate(CurrentUrl, NULL, 0, NULL, FALSE);
}

static BOOL
FetchSiteIcon(PCWSTR Url, PSTR *Data, SIZE_T *Length)
{
    WB_RESPONSE *Response = calloc(1, sizeof(*Response));
    BOOL Fetched = FALSE;

    if (Response && HttpFetch(Url, L"GET", NULL, 0, NULL, FALSE, 0, Response) == NO_ERROR && Response->Status == 200 && Response->Body)
    {
        *Data = Response->Body;
        *Length = Response->Length;
        Response->Body = NULL;
        Fetched = TRUE;
    }
    FreeResponse(Response);
    return Fetched;
}

static void
PostConsole(ULONG Level, PCWSTR Text)
{
    PWSTR Copy = _wcsdup(Text);

    if (Copy && !PostMessageW(MainWindow, WM_WB_CONSOLE, Level, (LPARAM)Copy))
        free(Copy);
}

static void
ReportLoad(PCWSTR Url, DWORD Error, const WB_RESPONSE *Response)
{
    WCHAR Format[WB_TEXT_LENGTH], Text[WB_URL_LENGTH + WB_TEXT_LENGTH];

    if (Error == ERROR_CANCELLED || (Error == NO_ERROR && Response->Status < 400))
        return;
    LoadText(Error == NO_ERROR ? IDS_NOT_LOADED_STATUS : IDS_NOT_LOADED, Format, ARRAYSIZE(Format));
    StringCchPrintfW(Text, ARRAYSIZE(Text), Format, Url, Error == NO_ERROR ? Response->Status : Error);
    PostConsole(LNTWEB_CONSOLE_ERROR, Text);
}

/* Runs on the thread of the scripts */
static VOID CALLBACK
HostConsole(PVOID Context, ULONG Level, PCSTR Text)
{
    PWSTR Wide = Utf8ToWide(Text);

    UNREFERENCED_PARAMETER(Context);

    if (Wide)
        PostConsole(Level, Wide);
    free(Wide);
}

static BOOL CALLBACK
HostFetch(PVOID Context, PCSTR Url, PSTR *Data, SIZE_T *Length)
{
    WB_RESPONSE *Response = calloc(1, sizeof(*Response));
    PWSTR Wide = Utf8ToWide(Url);
    BOOL Fetched = FALSE;
    DWORD Error = ERROR_NOT_ENOUGH_MEMORY;

    UNREFERENCED_PARAMETER(Context);

    if (Response && Wide)
    {
        Error = HttpFetch(Wide, L"GET", NULL, 0, NULL, FALSE, 0, Response);
        ReportLoad(Wide, Error, Response);
    }
    if (Error == NO_ERROR && Response->Status >= 200 && Response->Status < 300 && Response->Body)
    {
        *Data = Response->Body;
        *Length = Response->Length;
        Response->Body = NULL;
        Fetched = TRUE;
    }
    FreeResponse(Response);
    free(Wide);
    return Fetched;
}

static BOOL
RunRequest(PCSTR Method, PCSTR Url, PCSTR Headers, PCSTR Body, SIZE_T BodyLength, WB_RESPONSE *Response)
{
    PWSTR WideUrl = Utf8ToWide(Url), WideMethod = Utf8ToWide(Method);
    PWSTR WideHeaders = Headers && Headers[0] ? Utf8ToWide(Headers) : NULL;
    DWORD Error = ERROR_INVALID_PARAMETER;

    if (WideUrl && WideMethod && WideMethod[0] && (!Headers || !Headers[0] || WideHeaders) && BodyLength <= WB_MAX_BODY)
    {
        Response->WantHeaders = TRUE;
        Error = HttpFetch(WideUrl, WideMethod, Body, (DWORD)BodyLength, WideHeaders, FALSE, 0, Response);
        ReportLoad(WideUrl, Error, Response);
    }
    free(WideUrl);
    free(WideMethod);
    free(WideHeaders);
    return Error == NO_ERROR;
}

static BOOL CALLBACK
HostRequest(PVOID Context, PCSTR Method, PCSTR Url, PCSTR Headers, PCSTR Body, SIZE_T BodyLength, ULONG *Status,
            PSTR *ResponseHeaders, PSTR *Data, SIZE_T *Length)
{
    WB_RESPONSE *Response = calloc(1, sizeof(*Response));
    BOOL Done;

    UNREFERENCED_PARAMETER(Context);

    Done = Response && RunRequest(Method, Url, Headers, Body, BodyLength, Response);
    if (Done)
    {
        *Status = Response->Status;
        *ResponseHeaders = Response->Headers;
        *Data = Response->Body;
        *Length = Response->Length;
        Response->Headers = NULL;
        Response->Body = NULL;
    }
    FreeResponse(Response);
    return Done;
}

static BOOL CALLBACK
HostStream(PVOID Context, PCSTR Method, PCSTR Url, PCSTR Headers, PCSTR Body, SIZE_T BodyLength, ULONG Flags,
           LNTWEB_RECEIVE_ROUTINE Receive, PVOID Receiver)
{
    WB_RESPONSE *Response = calloc(1, sizeof(*Response));
    BOOL Done;

    UNREFERENCED_PARAMETER(Context);

    if (Response)
    {
        Response->Receive = Receive;
        Response->Receiver = Receiver;
        Response->Disabled = WINHTTP_DISABLE_REDIRECTS;
        if (Flags & LNTWEB_REQUEST_NO_COOKIES)
            Response->Disabled |= WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    }
    Done = Response && RunRequest(Method, Url, Headers, Body, BodyLength, Response);
    FreeResponse(Response);
    return Done;
}

static VOID CALLBACK
HostFree(PVOID Context, PSTR Data)
{
    UNREFERENCED_PARAMETER(Context);
    free(Data);
}

static VOID CALLBACK
HostNavigate(PVOID Context, PCSTR Url, PCSTR Body, SIZE_T BodyLength, PCSTR ContentType)
{
    PWSTR WideUrl = Utf8ToWide(Url), WideType = ContentType ? Utf8ToWide(ContentType) : NULL;

    char Query[WB_URL_LENGTH];

    UNREFERENCED_PARAMETER(Context);

    if (OnStartPage() && !strncmp(Url, START_ADDRESS, sizeof(START_ADDRESS) - 1))
    {
        if (StartRemoval(Url, Query, sizeof(Query)))
        {
            RecentRemove(Query);
            ShowStart();
        }
        else if (StartQuery(Url, Query, sizeof(Query)))
        {
            GoTo(Query);
        }
    }
    else if (WideUrl)
        Navigate(WideUrl, Body, BodyLength, WideType, TRUE);
    free(WideUrl);
    free(WideType);
}

static VOID CALLBACK
HostHover(PVOID Context, PCSTR Url)
{
    PWSTR Wide = Url && strncmp(Url, START_ADDRESS, sizeof(START_ADDRESS) - 1) ? Utf8ToWide(Url) : NULL;

    UNREFERENCED_PARAMETER(Context);

    SendMessageW(StatusBar, SB_SETTEXTW, 0, (LPARAM)(Wide ? Wide : StatusBase));
    free(Wide);
}

static VOID CALLBACK
HostSave(PVOID Context, PCSTR Url, PCSTR Name)
{
    PWSTR WideUrl = Utf8ToWide(Url), WideName = Name && Name[0] ? Utf8ToWide(Name) : NULL;

    UNREFERENCED_PARAMETER(Context);

    if (WideUrl)
        SaveTarget(WideUrl, WideName);
    free(WideUrl);
    free(WideName);
}

static VOID CALLBACK
HostMenu(PVOID Context, PCSTR Link, PCSTR Image)
{
    PWSTR WideLink = Link ? Utf8ToWide(Link) : NULL, WideImage = Image ? Utf8ToWide(Image) : NULL;
    HMENU Menu = CreatePopupMenu();
    WCHAR Text[WB_TEXT_LENGTH];
    POINT Point;
    UINT Command = 0;

    UNREFERENCED_PARAMETER(Context);

    if (Menu && GetCursorPos(&Point))
    {
        if (WideLink)
        {
            LoadText(IDS_SAVE_LINK, Text, ARRAYSIZE(Text));
            AppendMenuW(Menu, MF_STRING, IDM_SAVE_LINK, Text);
        }
        if (WideLink && OnStartPage() && strncmp(Link, START_ADDRESS, sizeof(START_ADDRESS) - 1))
        {
            LoadText(IDS_REMOVE_RECENT, Text, ARRAYSIZE(Text));
            AppendMenuW(Menu, MF_STRING, IDM_REMOVE_RECENT, Text);
        }
        if (WideImage)
        {
            LoadText(IDS_SAVE_PICTURE, Text, ARRAYSIZE(Text));
            AppendMenuW(Menu, MF_STRING, IDM_SAVE_PICTURE, Text);
        }
        if (GetMenuItemCount(Menu) > 0)
            Command = TrackPopupMenuEx(Menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, Point.x, Point.y, MainWindow,
                                       NULL);
    }
    if (Menu)
        DestroyMenu(Menu);
    if (Command == IDM_REMOVE_RECENT)
    {
        RecentRemove(Link);
        ShowStart();
    }
    else if (Command)
        SaveTarget(Command == IDM_SAVE_LINK ? WideLink : WideImage, NULL);
    free(WideLink);
    free(WideImage);
}

static void
SavePage(void)
{
    WCHAR Filter[WB_TEXT_LENGTH * 2], Target[MAX_PATH] = L"", Part[WB_TEXT_LENGTH];
    char Name[MAX_PATH], *Url;
    PWSTR WideName;
    OPENFILENAMEW Dialog;
    size_t Length = 0;
    HANDLE File;
    DWORD Written = 0;
    BOOL Saved = FALSE;

    if (!CurrentSource)
        return;
    Url = WideToUtf8(StartsWithNoCase(CurrentUrl, L"view-source:") ? CurrentUrl + 12 : CurrentUrl);
    BrowserFileName(NULL, Url, Name, sizeof(Name));
    free(Url);
    if (CurrentSourceHtml && !strchr(Name, '.'))
        StringCchCatA(Name, sizeof(Name), ".html");
    WideName = Utf8ToWide(Name);
    if (WideName)
        StringCchCopyW(Target, ARRAYSIZE(Target), WideName);
    free(WideName);

    ZeroMemory(Filter, sizeof(Filter));
    LoadText(IDS_WEB_PAGES, Part, ARRAYSIZE(Part));
    StringCchCopyW(Filter, ARRAYSIZE(Filter), Part);
    Length = wcslen(Filter) + 1;
    StringCchCopyW(Filter + Length, ARRAYSIZE(Filter) - Length, L"*.html;*.htm");
    Length += wcslen(Filter + Length) + 1;
    LoadText(IDS_ALL_FILES, Part, ARRAYSIZE(Part));
    StringCchCopyW(Filter + Length, ARRAYSIZE(Filter) - Length, Part);
    Length += wcslen(Filter + Length) + 1;
    StringCchCopyW(Filter + Length, ARRAYSIZE(Filter) - Length, L"*.*");

    ZeroMemory(&Dialog, sizeof(Dialog));
    Dialog.lStructSize = sizeof(Dialog);
    Dialog.hwndOwner = MainWindow;
    Dialog.lpstrFilter = Filter;
    Dialog.nFilterIndex = CurrentSourceHtml ? 1 : 2;
    Dialog.lpstrFile = Target;
    Dialog.nMaxFile = ARRAYSIZE(Target);
    Dialog.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&Dialog))
        return;
    File = CreateFileW(Target, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File != INVALID_HANDLE_VALUE)
    {
        Saved = CurrentSourceLength <= MAXDWORD &&
                WriteFile(File, CurrentSource, (DWORD)CurrentSourceLength, &Written, NULL) &&
                Written == CurrentSourceLength;
        CloseHandle(File);
        if (!Saved)
            DeleteFileW(Target);
    }
    if (Saved)
        SetStatus(IDS_SAVED, Target);
    else
        SetStatus(IDS_SAVE_FAILED, NULL);
}

static void
CopyAddress(void)
{
    size_t Size = (wcslen(CurrentUrl) + 1) * sizeof(WCHAR);
    HGLOBAL Memory;
    PWSTR Copy;

    if (!CurrentUrl[0] || !OpenClipboard(MainWindow))
        return;
    EmptyClipboard();
    Memory = GlobalAlloc(GMEM_MOVEABLE, Size);
    Copy = Memory ? GlobalLock(Memory) : NULL;
    if (Copy)
    {
        CopyMemory(Copy, CurrentUrl, Size);
        GlobalUnlock(Memory);
        if (!SetClipboardData(CF_UNICODETEXT, Memory))
            GlobalFree(Memory);
    }
    else if (Memory)
    {
        GlobalFree(Memory);
    }
    CloseClipboard();
}

static void
NewWindow(void)
{
    WCHAR Path[MAX_PATH];

    if (GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path)))
        ShellExecuteW(MainWindow, NULL, Path, NULL, NULL, SW_SHOWNORMAL);
}

static void
ViewSource(void)
{
    WCHAR Url[WB_URL_LENGTH];

    if (!CurrentUrl[0] || !_wcsicmp(CurrentUrl, L"about:blank") || StartsWithNoCase(CurrentUrl, L"view-source:"))
        return;
    StringCchPrintfW(Url, ARRAYSIZE(Url), L"view-source:%s", CurrentUrl);
    Navigate(Url, NULL, 0, NULL, TRUE);
}

static void
ShowAbout(void)
{
    WCHAR Title[WB_TEXT_LENGTH], Text[WB_TEXT_LENGTH * 2];

    LoadText(IDS_APP_TITLE, Title, ARRAYSIZE(Title));
    LoadText(IDS_ABOUT_TEXT, Text, ARRAYSIZE(Text));
    MessageBoxW(MainWindow, Text, Title, MB_ICONINFORMATION);
}

static void
ShowMenu(void)
{
    static const UINT Items[] = { IDM_NEW_WINDOW, IDS_NEW_WINDOW, IDM_SAVE, IDS_SAVE_PAGE, IDM_SOURCE, IDS_VIEW_SOURCE,
                                  IDM_BOOKMARK, IDS_MENU_BOOKMARK, IDM_BOOKMARKS, IDS_MENU_BOOKMARKS,
                                  IDM_COPY, IDS_COPY_ADDRESS, IDM_DOWNLOADS, IDS_MENU_DOWNLOADS, IDM_CONSOLE, IDS_MENU_CONSOLE, 0, 0, IDM_ABOUT, IDS_ABOUT };
    HMENU Menu = CreatePopupMenu(), Bookmarks = CreatePopupMenu();
    WCHAR Text[WB_TEXT_LENGTH];
    RECT Button;
    BOOL Page = CurrentUrl[0] && _wcsicmp(CurrentUrl, L"about:blank");

    if (!Menu || !Bookmarks)
    {
        if (Menu)
            DestroyMenu(Menu);
        if (Bookmarks)
            DestroyMenu(Bookmarks);
        return;
    }
    BookmarksFillMenu(Bookmarks);
    for (size_t Index = 0; Index < ARRAYSIZE(Items); Index += 2)
    {
        UINT Flags = MF_STRING;
        if (!Items[Index])
        {
            AppendMenuW(Menu, MF_SEPARATOR, 0, NULL);
            continue;
        }
        if ((Items[Index] == IDM_SAVE && !CurrentSource) ||
            (Items[Index] == IDM_SOURCE && (!Page || StartsWithNoCase(CurrentUrl, L"view-source:"))) ||
            (Items[Index] == IDM_COPY && !Page) || (Items[Index] == IDM_BOOKMARK && !CanBookmark()))
        {
            Flags |= MF_GRAYED;
        }
        LoadText(Items[Index + 1], Text, ARRAYSIZE(Text));
        if (Items[Index] == IDM_BOOKMARKS)
            AppendMenuW(Menu, Flags | MF_POPUP, (UINT_PTR)Bookmarks, Text);
        else
            AppendMenuW(Menu, Flags, Items[Index], Text);
    }
    GetWindowRect(MenuButton, &Button);
    TrackPopupMenuEx(Menu, TPM_RIGHTALIGN | TPM_TOPALIGN | TPM_LEFTBUTTON, Button.right, Button.bottom, MainWindow, NULL);
    DestroyMenu(Menu);
}

static void
Bookmark(void)
{
    RECT Button;

    if (!CanBookmark())
        return;
    if (!BookmarksContain(CurrentUrl))
    {
        if (BookmarksAdd(CurrentTitle, CurrentUrl))
            SetStatus(IDS_BOOKMARK_ADDED, NULL);
        return;
    }
    GetWindowRect(StarButton, &Button);
    BookmarksEdit(CurrentUrl, &Button);
}

static void
OpenBookmark(PCWSTR Url)
{
    /* Url goes away when the bookmarks are read again */
    PWSTR Copy = _wcsdup(Url);

    if (Copy)
        Navigate(Copy, NULL, 0, NULL, TRUE);
    free(Copy);
    SetFocus(WebWindow);
}

static void
HoverBookmark(PCWSTR Url)
{
    SendMessageW(StatusBar, SB_SETTEXTW, 0, (LPARAM)(Url ? Url : StatusBase));
}

static HICON
LoadLogo(UINT Id, int Size)
{
    HRSRC Resource = FindResourceW(Instance, MAKEINTRESOURCEW(Id), (PCWSTR)RT_RCDATA);
    HGLOBAL Loaded = Resource ? LoadResource(Instance, Resource) : NULL;
    const BYTE *Data = Loaded ? LockResource(Loaded) : NULL;
    DWORD Length = Data ? SizeofResource(Instance, Resource) : 0, Bytes = 0, Offset = 0;
    int Best = 0;

    if (Length < 6)
        return NULL;
    for (DWORD Index = 0; Index < *(const WORD *)(Data + 4) && 6 + (Index + 1) * 16 <= Length; Index++)
    {
        const BYTE *Entry = Data + 6 + Index * 16;
        int Width = Entry[0] ? Entry[0] : 256;

        if (!Best || (Best < Size ? Width > Best : Width >= Size && Width < Best))
        {
            Best = Width;
            Bytes = *(const UNALIGNED DWORD *)(Entry + 8);
            Offset = *(const UNALIGNED DWORD *)(Entry + 12);
        }
    }
    if (!Bytes || Offset > Length || Bytes > Length - Offset)
        return NULL;
    return CreateIconFromResourceEx((PBYTE)Data + Offset, Bytes, TRUE, 0x00030000, Size, Size, LR_DEFAULTCOLOR);
}

static HBITMAP
IconBitmap(HICON Icon, int Size)
{
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), Size, -Size, 1, 32, BI_RGB } };
    HDC Dc = CreateCompatibleDC(NULL);
    PVOID Bits;
    HBITMAP Bitmap = Dc && Icon ? CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, &Bits, NULL, 0) : NULL;

    if (Bitmap)
    {
        HGDIOBJ Old = SelectObject(Dc, Bitmap);
        DrawIconEx(Dc, 0, 0, Icon, Size, Size, 0, NULL, DI_NORMAL);
        SelectObject(Dc, Old);
    }
    if (Dc)
        DeleteDC(Dc);
    return Bitmap;
}

static void
ShowEngine(void)
{
    WCHAR Format[WB_TEXT_LENGTH], Name[WB_TEXT_LENGTH], Text[WB_TEXT_LENGTH];

    LoadText(IDS_SEARCH_ENGINE, Format, ARRAYSIZE(Format));
    LoadText(SearchEngine == BrowserSearchDuckDuckGo ? IDS_DUCKDUCKGO : IDS_GOOGLE, Name, ARRAYSIZE(Name));
    StringCchPrintfW(Text, ARRAYSIZE(Text), Format, Name);
    SetWindowTextW(EngineButton, Text);
    InvalidateRect(EngineButton, NULL, FALSE);
}

static void
LoadEngine(void)
{
    DWORD Type, Value, Size = sizeof(Value);

    if (SHGetValueW(HKEY_CURRENT_USER, WB_SETTINGS_KEY, WB_ENGINE_VALUE, &Type, &Value, &Size) == ERROR_SUCCESS &&
        Type == REG_DWORD && Value == BrowserSearchDuckDuckGo)
    {
        SearchEngine = BrowserSearchDuckDuckGo;
    }
    ShowEngine();
}

static void
ChooseEngine(void)
{
    static const UINT Items[] = { IDM_GOOGLE, IDS_GOOGLE, IDM_DUCKDUCKGO, IDS_DUCKDUCKGO };
    HBITMAP Logos[ARRAYSIZE(EngineIcons)];
    HMENU Menu = CreatePopupMenu();
    WCHAR Text[WB_TEXT_LENGTH];
    RECT Button;
    UINT Command;
    DWORD Value;

    if (!Menu)
        return;
    SetFocus(AddressBox);
    for (size_t Index = 0; Index < ARRAYSIZE(Logos); Index++)
    {
        MENUITEMINFOW Item = { sizeof(Item), MIIM_BITMAP };

        LoadText(Items[Index * 2 + 1], Text, ARRAYSIZE(Text));
        AppendMenuW(Menu, MF_STRING, Items[Index * 2], Text);
        Logos[Index] = IconBitmap(EngineIcons[Index], Scale(WB_BAR_ICON));
        Item.hbmpItem = Logos[Index];
        if (Logos[Index])
            SetMenuItemInfoW(Menu, Items[Index * 2], FALSE, &Item);
    }
    CheckMenuRadioItem(Menu, IDM_GOOGLE, IDM_DUCKDUCKGO,
                       SearchEngine == BrowserSearchDuckDuckGo ? IDM_DUCKDUCKGO : IDM_GOOGLE, MF_BYCOMMAND);
    GetWindowRect(EngineButton, &Button);
    EngineMenuOpen = TRUE;
    SendMessageW(ToolTips, TTM_ACTIVATE, FALSE, 0);
    Command = TrackPopupMenuEx(Menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_LEFTBUTTON, Button.left, Button.bottom, MainWindow,
                               NULL);
    SendMessageW(ToolTips, TTM_ACTIVATE, TRUE, 0);
    EngineMenuOpen = FALSE;
    DestroyMenu(Menu);
    for (size_t Index = 0; Index < ARRAYSIZE(Logos); Index++)
    {
        if (Logos[Index])
            DeleteObject(Logos[Index]);
    }
    if (!Command)
        return;
    SearchEngine = Command == IDM_DUCKDUCKGO ? BrowserSearchDuckDuckGo : BrowserSearchGoogle;
    Value = SearchEngine;
    SHSetValueW(HKEY_CURRENT_USER, WB_SETTINGS_KEY, WB_ENGINE_VALUE, REG_DWORD, &Value, sizeof(Value));
    ShowEngine();
    if (OnStartPage())
        ShowStart();
}

static void
FillRound(GpGraphics *Graphics, int X, int Y, int Width, int Height, ARGB Color)
{
    GpPath *Path = NULL;
    GpSolidFill *Brush = NULL;
    REAL Size = (REAL)min(Width, Height);

    if (GdipCreatePath(FillModeAlternate, &Path) == Ok && GdipCreateSolidFill(Color, &Brush) == Ok)
    {
        GdipAddPathArc(Path, (REAL)X, (REAL)Y, Size, Size, 90.0f, 180.0f);
        GdipAddPathArc(Path, (REAL)(X + Width) - Size, (REAL)Y, Size, Size, 270.0f, 180.0f);
        GdipClosePathFigure(Path);
        GdipFillPath(Graphics, (GpBrush *)Brush, Path);
    }
    if (Brush)
        GdipDeleteBrush((GpBrush *)Brush);
    if (Path)
        GdipDeletePath(Path);
}

static ARGB
Opaque(COLORREF Color)
{
    return 0xFF000000 | (GetRValue(Color) << 16) | (GetGValue(Color) << 8) | GetBValue(Color);
}

static GpGraphics *
OpenGraphics(HDC Dc)
{
    GpGraphics *Graphics = NULL;

    if (GdipCreateFromHDC(Dc, &Graphics) != Ok)
        return NULL;
    GdipSetSmoothingMode(Graphics, SmoothingModeAntiAlias);
    GdipSetPixelOffsetMode(Graphics, PixelOffsetModeHalf);
    return Graphics;
}

static void
DrawBar(HDC Dc)
{
    int Left = AddressFrame.left, Top = AddressFrame.top;
    int Width = AddressFrame.right - Left, Height = AddressFrame.bottom - Top;
    int Line = Scale(1);
    GpGraphics *Graphics;
    RECT Bar;

    GetClientRect(MainWindow, &Bar);
    Bar.bottom = Scale(WB_BAR_HEIGHT);
    FillRect(Dc, &Bar, GetSysColorBrush(COLOR_BTNFACE));
    if (Width <= Height || !(Graphics = OpenGraphics(Dc)))
        return;
    FillRound(Graphics, Left - Line, Top - Line, Width + 2 * Line, Height + 2 * Line, Opaque(WB_COLOR_PRESSED));
    FillRound(Graphics, Left, Top, Width, Height, Opaque(GetSysColor(COLOR_WINDOW)));
    GdipDeleteGraphics(Graphics);
}

static void
DrawEngine(const DRAWITEMSTRUCT *Item)
{
    int Width = Item->rcItem.right, Height = Item->rcItem.bottom, Size = Scale(WB_BAR_ICON), Arrow = Scale(WB_BAR_ARROW);
    int Edge = Scale(4);
    GpGraphics *Graphics;

    FillRect(Item->hDC, &Item->rcItem, GetSysColorBrush(COLOR_WINDOW));
    if ((Item->itemState & (ODS_FOCUS | ODS_NOFOCUSRECT)) == ODS_FOCUS && (Graphics = OpenGraphics(Item->hDC)))
    {
        int Inset = Scale(2);
        FillRound(Graphics, 0, 0, Width, Height, Opaque(WB_COLOR_FOCUS));
        FillRound(Graphics, Inset, Inset, Width - 2 * Inset, Height - 2 * Inset, Opaque(GetSysColor(COLOR_WINDOW)));
        GdipDeleteGraphics(Graphics);
    }
    if (EngineIcons[SearchEngine])
        DrawIconEx(Item->hDC, Edge, (Height - Size) / 2, EngineIcons[SearchEngine], Size, Size, 0, NULL, DI_NORMAL);
    if (ArrowIcon)
        DrawIconEx(Item->hDC, Width - Edge - Arrow, (Height - Arrow) / 2, ArrowIcon, Arrow, Arrow, 0, NULL, DI_NORMAL);
}

static void
DrawStar(const DRAWITEMSTRUCT *Item)
{
    int Width = Item->rcItem.right, Height = Item->rcItem.bottom, Size = Scale(WB_BAR_ICON);
    BOOL Disabled = (Item->itemState & ODS_DISABLED) != 0, Focus = (Item->itemState & (ODS_FOCUS | ODS_NOFOCUSRECT)) == ODS_FOCUS;
    HICON Icon = BarIcons[!Disabled && BookmarksContain(CurrentUrl) ? 7 : 6][Disabled];
    GpGraphics *Graphics;

    FillRect(Item->hDC, &Item->rcItem, GetSysColorBrush(COLOR_WINDOW));
    if (!Disabled && (Focus || HotButton == Item->hwndItem) && (Graphics = OpenGraphics(Item->hDC)))
    {
        FillRound(Graphics, 0, 0, Width, Height,
                  Opaque(Focus ? WB_COLOR_FOCUS : Item->itemState & ODS_SELECTED ? WB_COLOR_PRESSED : WB_COLOR_HOT));
        if (Focus)
        {
            int Inset = Scale(2);
            FillRound(Graphics, Inset, Inset, Width - 2 * Inset, Height - 2 * Inset, Opaque(GetSysColor(COLOR_WINDOW)));
        }
        GdipDeleteGraphics(Graphics);
    }
    if (Icon)
        DrawIconEx(Item->hDC, (Width - Size) / 2, (Height - Size) / 2, Icon, Size, Size, 0, NULL, DI_NORMAL);
}

static void
DrawDownloadRing(GpGraphics *Graphics, int Width, int Height)
{
    REAL Line = (REAL)Scale(2), Edge = (REAL)Scale(4);
    GpPen *Pen = NULL;
    int Percent;

    if (!DownloadsProgress(&Percent))
        return;
    if (GdipCreatePen1(Opaque(WB_COLOR_PRESSED), Line, UnitPixel, &Pen) != Ok)
        return;
    GdipDrawEllipse(Graphics, Pen, Edge, Edge, Width - 2 * Edge, Height - 2 * Edge);
    GdipSetPenColor(Pen, Opaque(WB_COLOR_ICON));
    if (Percent < 0)
        GdipDrawArc(Graphics, Pen, Edge, Edge, Width - 2 * Edge, Height - 2 * Edge, (REAL)(GetTickCount64() / 4 % 360), 90);
    else
        GdipDrawArc(Graphics, Pen, Edge, Edge, Width - 2 * Edge, Height - 2 * Edge, -90, Percent * 3.6f);
    GdipDeletePen(Pen);
}

static void
DrawButton(const DRAWITEMSTRUCT *Item)
{
    int Width = Item->rcItem.right, Height = Item->rcItem.bottom, Size = Scale(WB_BAR_ICON), Icon = 0;
    BOOL Disabled = (Item->itemState & ODS_DISABLED) != 0, Pressed = (Item->itemState & ODS_SELECTED) != 0;
    GpGraphics *Graphics;

    switch (Item->CtlID)
    {
        case WB_ID_BACK: Icon = 0; break;
        case WB_ID_FORWARD: Icon = 1; break;
        case WB_ID_RELOAD: Icon = Loading ? 3 : 2; break;
        case WB_ID_MENU: Icon = 4; break;
        case WB_ID_DOWNLOADS: Icon = 5; break;
    }
    FillRect(Item->hDC, &Item->rcItem, GetSysColorBrush(COLOR_BTNFACE));
    Graphics = OpenGraphics(Item->hDC);
    if (Graphics)
    {
        int Inset = Scale(2);
        if ((Item->itemState & (ODS_FOCUS | ODS_NOFOCUSRECT)) == ODS_FOCUS)
        {
            FillRound(Graphics, 0, 0, Width, Height, Opaque(WB_COLOR_FOCUS));
            FillRound(Graphics, Inset, Inset, Width - 2 * Inset, Height - 2 * Inset, Opaque(GetSysColor(COLOR_BTNFACE)));
        }
        if (!Disabled && (Pressed || HotButton == Item->hwndItem))
        {
            FillRound(Graphics, Inset, Inset, Width - 2 * Inset, Height - 2 * Inset,
                      Opaque(Pressed ? WB_COLOR_PRESSED : WB_COLOR_HOT));
        }
        if (Item->CtlID == WB_ID_DOWNLOADS)
            DrawDownloadRing(Graphics, Width, Height);
        GdipDeleteGraphics(Graphics);
    }
    if (BarIcons[Icon][Disabled])
    {
        DrawIconEx(Item->hDC, (Width - Size) / 2, (Height - Size) / 2, BarIcons[Icon][Disabled], Size, Size, 0, NULL,
                   DI_NORMAL);
    }
}

static LRESULT CALLBACK
ButtonProc(HWND Hwnd, UINT Message, WPARAM WParam, LPARAM LParam, UINT_PTR Id, DWORD_PTR Data)
{
    UNREFERENCED_PARAMETER(Id);
    UNREFERENCED_PARAMETER(Data);

    if (Message == WM_MOUSEMOVE && HotButton != Hwnd)
    {
        TRACKMOUSEEVENT Track = { sizeof(Track), TME_LEAVE, Hwnd, 0 };
        HotButton = Hwnd;
        TrackMouseEvent(&Track);
        InvalidateRect(Hwnd, NULL, FALSE);
    }
    else if (Message == WM_MOUSELEAVE && HotButton == Hwnd)
    {
        HotButton = NULL;
        InvalidateRect(Hwnd, NULL, FALSE);
    }
    return DefSubclassProc(Hwnd, Message, WParam, LParam);
}

static void
InstallBar(void)
{
    static const PCWSTR Names[] = { L"arrow_left_16_regular", L"arrow_right_16_regular", L"arrow_clockwise_16_regular",
                                    L"dismiss_16_regular", L"navigation_16_regular", L"arrow_download_16_regular",
                                    L"star_16_regular", L"star_16_filled" };
    HWND Buttons[] = { BackButton, ForwardButton, ReloadButton, MenuButton, EngineButton, DownloadsButton, StarButton };

    ToolTips = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, NULL, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP, 0, 0, 0, 0,
                               MainWindow, NULL, Instance, NULL);
    for (size_t Index = 0; Index < ARRAYSIZE(Names); Index++)
    {
        BarIcons[Index][FALSE] = GlyphCreate(Names[Index], Scale(WB_BAR_ICON), WB_COLOR_ICON);
        BarIcons[Index][TRUE] = GlyphCreate(Names[Index], Scale(WB_BAR_ICON), WB_COLOR_ICON_DISABLED);
    }
    EngineIcons[BrowserSearchGoogle] = LoadLogo(IDR_GOOGLE, Scale(WB_BAR_ICON));
    EngineIcons[BrowserSearchDuckDuckGo] = LoadLogo(IDR_DUCKDUCKGO, Scale(WB_BAR_ICON));
    ArrowIcon = GlyphCreate(L"chevron_down_12_regular", Scale(WB_BAR_ARROW), WB_COLOR_FOCUS);
    for (size_t Index = 0; Index < ARRAYSIZE(Buttons); Index++)
    {
        TTTOOLINFOW Tool = { sizeof(Tool), TTF_IDISHWND | TTF_SUBCLASS, MainWindow, (UINT_PTR)Buttons[Index] };
        Tool.lpszText = LPSTR_TEXTCALLBACKW;
        SetWindowSubclass(Buttons[Index], ButtonProc, 1, 0);
        if (ToolTips)
            SendMessageW(ToolTips, TTM_ADDTOOLW, 0, (LPARAM)&Tool);
    }
}

static LRESULT CALLBACK
AddressProc(HWND Hwnd, UINT Message, WPARAM WParam, LPARAM LParam, UINT_PTR Id, DWORD_PTR Data)
{
    UNREFERENCED_PARAMETER(Id);
    UNREFERENCED_PARAMETER(Data);

    if (Message == WM_KEYDOWN && WParam == VK_RETURN)
    {
        GoToAddress();
        return 0;
    }
    if (Message == WM_KEYDOWN && WParam == VK_ESCAPE && !Loading)
    {
        SetWindowTextW(Hwnd, _wcsicmp(CurrentUrl, L"about:blank") ? CurrentUrl : L"");
        SendMessageW(Hwnd, EM_SETSEL, 0, -1);
        return 0;
    }
    if (Message == WM_CHAR && WParam == L'\r')
        return 0;
    if (Message == WM_GETDLGCODE)
        return DefSubclassProc(Hwnd, Message, WParam, LParam) | DLGC_WANTALLKEYS;
    return DefSubclassProc(Hwnd, Message, WParam, LParam);
}

static HWND
CreateChild(PCWSTR Class, UINT TextId, DWORD Style, DWORD ExStyle, int Id)
{
    WCHAR Text[WB_TEXT_LENGTH] = L"";
    HWND Child;

    if (TextId)
        LoadText(TextId, Text, ARRAYSIZE(Text));
    Child = CreateWindowExW(ExStyle, Class, Text, WS_CHILD | WS_VISIBLE | Style, 0, 0, 0, 0, MainWindow,
                            (HMENU)(INT_PTR)Id, Instance, NULL);
    if (Child)
        SendMessageW(Child, WM_SETFONT, (WPARAM)UiFont, FALSE);
    return Child;
}

static void
Layout(void)
{
    RECT Client;
    int Bar = Scale(WB_BAR_HEIGHT), Button = Scale(WB_BAR_ITEM), Gap = Scale(6), Status = Scale(22), X = Scale(8);
    int Console, Favorites, Star = Scale(WB_ENGINE_HEIGHT), Top = (Bar - Button) / 2, Line = Button / 2, Side = Button / 2, Icon = Scale(8 + WB_ENGINE_WIDTH + 4);
    TEXTMETRICW Metrics;
    HDC Dc;

    RECT StatusRect = { 0 };
    int Parts[2];

    GetClientRect(MainWindow, &Client);
    SendMessageW(StatusBar, WM_SIZE, 0, 0);
    if (GetWindowRect(StatusBar, &StatusRect))
        Status = StatusRect.bottom - StatusRect.top;
    Parts[0] = max(Client.right - Scale(150), 0);
    Parts[1] = -1;
    SendMessageW(StatusBar, SB_SETPARTS, 2, (LPARAM)Parts);
    Dc = GetDC(AddressBox);
    if (Dc)
    {
        HGDIOBJ Old = SelectObject(Dc, UiFont ? UiFont : GetStockObject(DEFAULT_GUI_FONT));
        if (GetTextMetricsW(Dc, &Metrics))
            Line = min(Metrics.tmHeight, Button);
        SelectObject(Dc, Old);
        ReleaseDC(AddressBox, Dc);
    }
    MoveWindow(BackButton, X, Top, Button, Button, TRUE);
    X += Button + Gap;
    MoveWindow(ForwardButton, X, Top, Button, Button, TRUE);
    X += Button + Gap;
    MoveWindow(ReloadButton, X, Top, Button, Button, TRUE);
    X += Button + 2 * Gap;
    SetRect(&AddressFrame, X, Top, max(Client.right - Scale(8) - 2 * Button - 3 * Gap, X), Top + Button);
    MoveWindow(EngineButton, X + Scale(8), Top + (Button - Scale(WB_ENGINE_HEIGHT)) / 2, Scale(WB_ENGINE_WIDTH),
               Scale(WB_ENGINE_HEIGHT), TRUE);
    MoveWindow(AddressBox, X + Icon, Top + (Button - Line) / 2, max(AddressFrame.right - X - Icon - Side - Star, 0), Line, TRUE);
    MoveWindow(StarButton, max(AddressFrame.right - Scale(4) - Star, X), Top + (Button - Star) / 2, Star, Star, TRUE);
    MoveWindow(DownloadsButton, max(Client.right - Scale(8) - 2 * Button - Gap, X), Top, Button, Button, TRUE);
    MoveWindow(MenuButton, max(Client.right - Scale(8) - Button, X), Top, Button, Button, TRUE);
    Client.bottom = Bar;
    InvalidateRect(MainWindow, &Client, FALSE);
    GetClientRect(MainWindow, &Client);
    MoveWindow(Progress, 0, Bar - Scale(3), Client.right, Scale(3), TRUE);
    BookmarksShown = BookmarksHeight();
    Favorites = min(BookmarksShown, max(Client.bottom - Bar - Status, 0));
    MoveWindow(BookmarksBar, 0, Bar, Client.right, Favorites, TRUE);
    Bar += Favorites;
    Console = min(ConsoleHeight(), max(Client.bottom - Bar - Status, 0));
    if (WebWindow)
        MoveWindow(WebWindow, 0, Bar, Client.right, max(Client.bottom - Bar - Status - Console, 0), TRUE);
    MoveWindow(ConsoleWindow, 0, Client.bottom - Status - Console, Client.right, Console, TRUE);
}

static void
BookmarksChanged(void)
{
    UpdateStar();
    if (BookmarksShown != BookmarksHeight())
        Layout();
}

static LRESULT CALLBACK
MainProc(HWND Hwnd, UINT Message, WPARAM WParam, LPARAM LParam)
{
    switch (Message)
    {
        case WM_CREATE:
        {
            static const LNTWEB_HOST Host = { sizeof(LNTWEB_HOST), NULL,        HostFetch,          HostFree,
                                              HostNavigate,        HostRequest, WB_USER_AGENT_TEXT, HostHover,
                                              HostSave,            HostMenu,            HostConsole,        HostStream };
            static const BOOKMARKS_HOST Bookmarks = { OpenBookmark, HoverBookmark, BookmarksChanged };
            HMODULE Web = LoadLibraryW(L"lntweb.dll");
            PFN_LNTWEB_CREATE CreateView = Web ? (PFN_LNTWEB_CREATE)GetProcAddress(Web, "LntWebCreate") : NULL;

            MainWindow = Hwnd;
            WebLoad = Web ? (PFN_LNTWEB_LOAD)GetProcAddress(Web, "LntWebLoad") : NULL;
            BackButton = CreateChild(WC_BUTTONW, IDS_BACK, WS_TABSTOP | BS_OWNERDRAW | WS_DISABLED, 0, WB_ID_BACK);
            ForwardButton = CreateChild(WC_BUTTONW, IDS_FORWARD, WS_TABSTOP | BS_OWNERDRAW | WS_DISABLED, 0,
                                        WB_ID_FORWARD);
            ReloadButton = CreateChild(WC_BUTTONW, IDS_RELOAD, WS_TABSTOP | BS_OWNERDRAW, 0, WB_ID_RELOAD);
            EngineButton = CreateChild(WC_BUTTONW, 0, WS_TABSTOP | BS_OWNERDRAW, 0, WB_ID_ENGINE);
            AddressBox = CreateChild(WC_EDITW, 0, WS_TABSTOP | ES_AUTOHSCROLL, 0, WB_ID_ADDRESS);
            StarButton = CreateChild(WC_BUTTONW, IDS_ADD_BOOKMARK, WS_TABSTOP | BS_OWNERDRAW | WS_DISABLED, 0, WB_ID_STAR);
            BookmarksBar = BookmarksCreate(Instance, Hwnd, WB_ID_BOOKMARKS, UiFont, Dpi, &Bookmarks);
            DownloadsButton = CreateChild(WC_BUTTONW, IDS_DOWNLOADS, WS_TABSTOP | BS_OWNERDRAW, 0, WB_ID_DOWNLOADS);
            MenuButton = CreateChild(WC_BUTTONW, IDS_MENU, WS_TABSTOP | BS_OWNERDRAW, 0, WB_ID_MENU);
            Progress = CreateChild(WB_PROGRESS_CLASS_NAME, 0, 0, 0, WB_ID_PROGRESS);
            ConsoleWindow = ConsoleCreate(Instance, Hwnd, WB_ID_CONSOLE, UiFont, Dpi);
            StatusBar = CreateChild(STATUSCLASSNAMEW, 0, SBARS_SIZEGRIP, 0, WB_ID_STATUS);
            if (Progress)
                ShowWindow(Progress, SW_HIDE);
            if (AddressBox)
                SetWindowSubclass(AddressBox, AddressProc, 1, 0);
            WebWindow = CreateView && WebLoad ? CreateView(Hwnd, WB_ID_VIEW, &Host) : NULL;
            if (!WebWindow)
            {
                WebLoad = PlainViewLoad;
                WebWindow = PlainViewCreate(Hwnd, WB_ID_VIEW, &Host);
            }
            if (!WebWindow || !BackButton || !ForwardButton || !ReloadButton || !AddressBox || !MenuButton ||
                !EngineButton || !DownloadsButton || !Progress || !StatusBar || !ConsoleWindow ||
                !StarButton || !BookmarksBar ||
                !DownloadsStartup(Instance, Hwnd, DownloadsButton, UiFont, Dpi))
            {
                return -1;
            }
            RecentStartup(FetchSiteIcon);
            InstallBar();
            LoadEngine();
            Layout();
            return 0;
        }

        case WM_ACTIVATE:
            if (LOWORD(WParam) != WA_INACTIVE && BookmarksBar)
                BookmarksRefresh();
            break;

        case WM_SIZE:
            Layout();
            DownloadsPlace();
            return 0;

        case WM_MOVE:
            DownloadsPlace();
            return 0;

        case WM_CLOSE:
            if (DownloadsRunning())
            {
                WCHAR Text[WB_TEXT_LENGTH], Title[WB_TEXT_LENGTH];
                LoadText(IDS_CLOSE_RUNNING, Text, ARRAYSIZE(Text));
                LoadText(IDS_APP_TITLE, Title, ARRAYSIZE(Title));
                if (MessageBoxW(Hwnd, Text, Title, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
                    return 0;
            }
            break;

        case WM_WB_DOWNLOAD:
        {
            DOWNLOAD *Download = (DOWNLOAD *)LParam;
            if (Download->Sequence == NavigationSequence)
            {
                SetLoading(FALSE);
                ShowAddress(CurrentUrl);
                SetStatus(IDS_DONE, NULL);
            }
            DownloadStarted(Download);
            return 0;
        }

        case WM_WB_CONSOLE:
            ConsoleAdd((ULONG)WParam, (PCWSTR)LParam);
            free((PWSTR)LParam);
            return 0;

        case WM_WB_DOWNLOADED:
            DownloadArrived((DOWNLOAD *)LParam);
            return 0;

        case WM_PAINT:
        {
            PAINTSTRUCT Paint;
            HDC Dc = BeginPaint(Hwnd, &Paint);
            if (Dc)
                DrawBar(Dc);
            EndPaint(Hwnd, &Paint);
            return 0;
        }

        case WM_DRAWITEM:
            if (WParam == WB_ID_ENGINE)
                DrawEngine((const DRAWITEMSTRUCT *)LParam);
            else if (WParam == WB_ID_STAR)
                DrawStar((const DRAWITEMSTRUCT *)LParam);
            else
                DrawButton((const DRAWITEMSTRUCT *)LParam);
            return TRUE;

        case WM_LBUTTONDOWN:
        {
            POINT Point = { (short)LOWORD(LParam), (short)HIWORD(LParam) };
            if (PtInRect(&AddressFrame, Point))
                SetFocus(AddressBox);
            return 0;
        }

        case WM_NOTIFY:
        {
            NMTTDISPINFOW *Info = (NMTTDISPINFOW *)LParam;
            if (Info->hdr.code != TTN_GETDISPINFOW)
                break;
            Info->szText[0] = 0;
            if (!EngineMenuOpen)
                GetWindowTextW((HWND)Info->hdr.idFrom, Info->szText, ARRAYSIZE(Info->szText));
            return 0;
        }

        case WM_SETFOCUS:
            if (WebWindow)
                SetFocus(WebWindow);
            return 0;

        case WM_COMMAND:
            if (HIWORD(WParam) == 0 && !LParam && BookmarksCommand(LOWORD(WParam)))
                return 0;
            switch (LOWORD(WParam))
            {
                case WB_ID_STAR:
                case IDM_BOOKMARK: Bookmark(); return 0;
                case IDM_SHOW_BOOKMARKS: BookmarksToggleBar(); return 0;
                case WB_ID_BACK: GoHistory(-1); return 0;
                case WB_ID_FORWARD: GoHistory(1); return 0;
                case WB_ID_RELOAD:
                    if (Loading)
                        Stop();
                    else
                        Reload();
                    return 0;
                case WB_ID_MENU: ShowMenu(); return 0;
                case WB_ID_DOWNLOADS: DownloadsToggle(FALSE); return 0;
                case IDM_CONSOLE: ConsoleToggle(); return 0;
                case IDM_DOWNLOADS: DownloadsToggle(TRUE); return 0;
                case WB_ID_ENGINE: ChooseEngine(); return 0;
                case IDM_NEW_WINDOW: NewWindow(); return 0;
                case IDM_SAVE: SavePage(); return 0;
                case IDM_SOURCE: ViewSource(); return 0;
                case IDM_COPY: CopyAddress(); return 0;
                case IDM_ABOUT: ShowAbout(); return 0;
            }
            break;

        case WM_TIMER:
            if (WParam == WB_TIMER_PROGRESS)
            {
                ShowProgress();
            }
            else if (WParam == WB_TIMER_ANIMATE)
            {
                ProgressPhase += Scale(10);
                InvalidateRect(Progress, NULL, FALSE);
            }
            return 0;

        case WM_WB_PAGE:
        {
            WB_RESPONSE *Response = (WB_RESPONSE *)LParam;
            if (Response->Sequence == NavigationSequence)
                ShowResponse(Response);
            FreeResponse(Response);
            return 0;
        }

        case WM_DESTROY:
            DownloadsShutdown();
            BookmarksDestroy();
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(Hwnd, Message, WParam, LParam);
}

static BOOL
HandleShortcut(const MSG *Message)
{
    BOOL Control = GetKeyState(VK_CONTROL) < 0;

    if (ConsoleFilter(Message) || DownloadsFilter(Message))
        return TRUE;
    if (Message->message == WM_KEYDOWN && Control && Message->wParam == 'J')
    {
        DownloadsToggle(TRUE);
        return TRUE;
    }
    if (Message->message == WM_KEYDOWN && Control && Message->wParam == 'D')
    {
        PostMessageW(MainWindow, WM_COMMAND, IDM_BOOKMARK, 0);
        return TRUE;
    }
    if (Message->message == WM_KEYDOWN && Control && GetKeyState(VK_SHIFT) < 0 && Message->wParam == 'B')
    {
        BookmarksToggleBar();
        return TRUE;
    }
    if (Message->message == WM_KEYDOWN && Message->wParam == VK_F5)
    {
        Reload();
        return TRUE;
    }
    if (Message->message == WM_KEYDOWN && Message->wParam == VK_ESCAPE && Loading)
    {
        Stop();
        return TRUE;
    }
    if (Message->message == WM_KEYDOWN && Control && (Message->wParam == 'N' || Message->wParam == 'S' ||
                                                      Message->wParam == 'U'))
    {
        PostMessageW(MainWindow, WM_COMMAND,
                     Message->wParam == 'N' ? IDM_NEW_WINDOW : Message->wParam == 'S' ? IDM_SAVE : IDM_SOURCE, 0);
        return TRUE;
    }
    if (Message->message == WM_SYSKEYDOWN && (Message->wParam == VK_LEFT || Message->wParam == VK_RIGHT))
    {
        GoHistory(Message->wParam == VK_LEFT ? -1 : 1);
        return TRUE;
    }
    if (Message->message == WM_SYSKEYDOWN && Message->wParam == VK_DOWN && Message->hwnd == AddressBox)
    {
        ChooseEngine();
        return TRUE;
    }
    if ((Message->message == WM_KEYDOWN && (Message->wParam == VK_F6 || (Control && Message->wParam == 'L'))) ||
        (Message->message == WM_SYSKEYDOWN && Message->wParam == 'D'))
    {
        SetFocus(AddressBox);
        SendMessageW(AddressBox, EM_SETSEL, 0, -1);
        return TRUE;
    }
    return FALSE;
}

int WINAPI
wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPWSTR lpCmdLine, int nShowCmd)
{
    INITCOMMONCONTROLSEX Controls = { sizeof(Controls), ICC_STANDARD_CLASSES | ICC_BAR_CLASSES };
    WNDCLASSEXW ProgressClass = { sizeof(ProgressClass) };
    NONCLIENTMETRICSW Metrics = { sizeof(Metrics) };
    WNDCLASSEXW Class = { sizeof(Class) };
    WCHAR Title[WB_TEXT_LENGTH];
    RECT Work = { 0, 0, 1024, 720 };
    int Width, Height;
    PWSTR Url = NULL;
    char *Tail, Address[WB_URL_LENGTH], Normalized[WB_URL_LENGTH];
    HDC Screen;
    MSG Message;

    UNREFERENCED_PARAMETER(hPrevInstance);

    Instance = hInstance;
    InitializeCriticalSection(&RequestLock);
    InitCommonControlsEx(&Controls);
    GlyphStartup();
    Screen = GetDC(NULL);
    if (Screen)
    {
        Dpi = GetDeviceCaps(Screen, LOGPIXELSY);
        ReleaseDC(NULL, Screen);
    }
    if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0))
        UiFont = CreateFontIndirectW(&Metrics.lfMessageFont);

    Session = WinHttpOpen(WB_USER_AGENT, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                          WINHTTP_NO_PROXY_BYPASS, 0);
    if (Session)
        WinHttpSetTimeouts(Session, 0, 30000, 30000, 60000);

    Class.lpfnWndProc = MainProc;
    Class.hInstance = hInstance;
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.hIcon = LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
    Class.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    Class.lpszClassName = WB_CLASS_NAME;
    ProgressClass.lpfnWndProc = ProgressProc;
    ProgressClass.hInstance = hInstance;
    ProgressClass.hCursor = Class.hCursor;
    ProgressClass.lpszClassName = WB_PROGRESS_CLASS_NAME;
    LoadText(IDS_APP_TITLE, Title, ARRAYSIZE(Title));
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &Work, 0);
    Width = min(Scale(1024), (int)(Work.right - Work.left));
    Height = min(Scale(720), (int)(Work.bottom - Work.top));
    if (!Session || !RegisterClassExW(&Class) || !RegisterClassExW(&ProgressClass) ||
        !CreateWindowExW(0, WB_CLASS_NAME, Title, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                         Work.left + (Work.right - Work.left - Width) / 2, Work.top + (Work.bottom - Work.top - Height) / 2,
                         Width, Height, NULL, NULL, hInstance, NULL))
    {
        WCHAR Text[WB_TEXT_LENGTH];
        LoadText(IDS_START_FAILED, Text, ARRAYSIZE(Text));
        MessageBoxW(NULL, Text, Title, MB_ICONERROR);
        return 1;
    }

    Tail = WideToUtf8(lpCmdLine ? lpCmdLine : L"");
    if (Tail && BrowserCommandLineAddress(Tail, Address, sizeof(Address)))
        Url = Utf8ToWide(Address);
    free(Tail);
    ShowWindow(MainWindow, nShowCmd);
    UpdateWindow(MainWindow);
    if (Url && BrowserNormalizeUrl(Address, Normalized, sizeof(Normalized)))
    {
        NavigateUtf8(Normalized, TRUE);
    }
    else
    {
        Navigate(L"about:blank", NULL, 0, NULL, TRUE);
        if (Url)
            ShowMessage(IDS_UNSUPPORTED, Url, L"about:blank");
        SetFocus(AddressBox);
    }
    free(Url);

    while (GetMessageW(&Message, NULL, 0, 0) > 0)
    {
        if (HandleShortcut(&Message) || IsDialogMessageW(MainWindow, &Message))
            continue;
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
    WinHttpCloseHandle(Session);
    if (UiFont)
        DeleteObject(UiFont);
    GlyphShutdown();
    return (int)Message.wParam;
}
