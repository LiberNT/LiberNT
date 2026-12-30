/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check which addresses a document with safety options can load
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <winsock2.h>
#include "xslt_test.h"
#include "script_site.h"

static const CLSID *RequestClasses[] = { &CLSID_XMLHTTP30, &CLSID_XMLHTTP60 };
static const DWORD Options[] = { 1, 2, 3, 8, 9, 11 };
static char FileUrl[MAX_PATH + 16];
static WORD Port;
static LONG Hits;

static DWORD WINAPI
ServerThread(PVOID Context)
{
    char Request[4096], Reply[1024], Header[256], Body[512];
    SOCKET Socket;
    int Size, Received;

    while ((Socket = accept((SOCKET)Context, NULL, NULL)) != INVALID_SOCKET)
    {
        Size = 0;
        while ((Received = recv(Socket, Request + Size, sizeof(Request) - 1 - Size, 0)) > 0)
        {
            Size += Received;
            Request[Size] = 0;
            if (strncmp(Request, "GET ", min(Size, 4)) || strstr(Request, "\r\n\r\n"))
                break;
        }
        Request[Size] = 0;
        InterlockedIncrement(&Hits);
        if (Size < 4 || strncmp(Request, "GET ", 4))
        {
            closesocket(Socket);
            continue;
        }

        strcpy(Body, "<d>data</d>");
        strcpy(Header, "200 OK\r\nContent-Type: text/xml\r\n");
        if (strstr(Request, "/same"))
            strcpy(Header, "302 Found\r\nLocation: /data.xml\r\n");
        else if (strstr(Request, "/other"))
            sprintf(Header, "302 Found\r\nLocation: http://localhost:%u/data.xml\r\n", Port);
        else if (strstr(Request, "/entity"))
            sprintf(Body, "<!DOCTYPE d [<!ENTITY e SYSTEM '%s'>]><d>text&e;</d>", FileUrl);
        else if (strstr(Request, "/style"))
            strcpy(Body, "<xsl:stylesheet version='1.0' xmlns:xsl='http://www.w3.org/1999/XSL/Transform'>"
                   "<xsl:template match='r'>external</xsl:template></xsl:stylesheet>");
        Size = sprintf(Reply, "HTTP/1.1 %sConnection: close\r\nCache-Control: no-store\r\nContent-Length: %u\r\n\r\n%s",
                       Header, (UINT)strlen(Body), Body);
        send(Socket, Reply, Size, 0);
        shutdown(Socket, SD_SEND);
        do
        {
            Received = recv(Socket, Request, sizeof(Request), 0);
        } while (Received > 0);
        closesocket(Socket);
    }
    return 0;
}

static void
CheckLoad(UINT Version, DWORD Safety, BOOL HasSite, PCSTR Url, HRESULT Expected)
{
    IXMLDOMDocument2 *Document = CreateDocument(Version);
    VARIANT_BOOL Loaded = 7;
    VARIANT Address;
    HRESULT hr;

    winetest_push_context("Document %u, options %#lx, site %d, %s", Version, Safety, HasSite, Url);
    if (HasSite)
        SetSite(Document, &SiteProvider);
    SetSafety(Document, Safety);
    V_VT(&Address) = VT_BSTR;
    V_BSTR(&Address) = AllocString(Url);
    hr = IXMLDOMDocument2_load(Document, Address, &Loaded);
    ok(hr == Expected, "load returned %#lx, expected %#lx\n", hr, Expected);
    ok(Loaded == (Expected == S_OK ? VARIANT_TRUE : VARIANT_FALSE), "The result is %d\n", Loaded);
    VariantClear(&Address);
    if (HasSite)
        SetSite(Document, NULL);
    IXMLDOMDocument2_Release(Document);
    winetest_pop_context();
}

static void
CheckRequest(UINT Version, DWORD Safety, BOOL HasSite, PCSTR Url, HRESULT Open, HRESULT Send)
{
    IXMLHTTPRequest *Request = NULL;
    VARIANT Async, Missing, Empty;
    BSTR Method, Address, Text = NULL;
    HRESULT hr;

    winetest_push_context("Request %u, options %#lx, site %d, %s", Version, Safety, HasSite, Url);
    hr = CoCreateInstance(RequestClasses[Version], NULL, CLSCTX_INPROC_SERVER, &IID_IXMLHTTPRequest, (void **)&Request);
    ok(hr == S_OK, "Creating the request returned %#lx\n", hr);
    if (HasSite)
        SetSite(Request, &SiteProvider);
    SetSafety(Request, Safety);
    Method = SysAllocString(L"GET");
    Address = AllocString(Url);
    V_VT(&Async) = VT_BOOL;
    V_BOOL(&Async) = VARIANT_FALSE;
    V_VT(&Missing) = VT_ERROR;
    V_ERROR(&Missing) = DISP_E_PARAMNOTFOUND;
    V_VT(&Empty) = VT_EMPTY;
    hr = IXMLHTTPRequest_open(Request, Method, Address, Async, Missing, Missing);
    ok(hr == Open, "open returned %#lx, expected %#lx\n", hr, Open);
    if (hr == S_OK && Open == S_OK)
    {
        hr = IXMLHTTPRequest_send(Request, Empty);
        ok(hr == Send, "send returned %#lx, expected %#lx\n", hr, Send);
        hr = IXMLHTTPRequest_get_responseText(Request, &Text);
        if (Send == S_OK)
            ok(hr == S_OK && Text && !wcscmp(Text, L"<d>data</d>"), "Got %#lx, %ls\n", hr, Text ? Text : L"(null)");
        else
            ok(!Text || !*Text, "Got the response %ls\n", Text);
        SysFreeString(Text);
    }
    SysFreeString(Address);
    SysFreeString(Method);
    if (HasSite)
        SetSite(Request, NULL);
    IXMLHTTPRequest_Release(Request);
    winetest_pop_context();
}

static void
CheckSheet(UINT Version, DWORD SourceSafety, DWORD StyleSafety, BOOL HasSite, PCSTR Sheet, HRESULT Expected,
           PCWSTR Text)
{
    IXMLDOMDocument2 *Source = CreateDocument(Version), *Style = CreateDocument(Version);
    HRESULT hr;

    winetest_push_context("Document %u, source %#lx, style %#lx, site %d", Version, SourceSafety, StyleSafety, HasSite);
    hr = SetFlag(Style, L"AllowDocumentFunction", TRUE);
    ok(hr == S_OK, "AllowDocumentFunction returned %#lx\n", hr);
    hr = IXMLDOMDocument2_put_resolveExternals(Style, VARIANT_TRUE);
    ok(hr == S_OK, "resolveExternals returned %#lx\n", hr);
    if (HasSite)
    {
        SetSite(Source, &SiteProvider);
        SetSite(Style, &SiteProvider);
    }
    SetSafety(Source, SourceSafety);
    SetSafety(Style, StyleSafety);
    LoadText(Source, "<r/>");
    LoadText(Style, Sheet);
    CheckTransform(Source, Style, Expected, Text);
    if (HasSite)
    {
        SetSite(Style, NULL);
        SetSite(Source, NULL);
    }
    IXMLDOMDocument2_Release(Style);
    IXMLDOMDocument2_Release(Source);
    winetest_pop_context();
}

static void
DocumentSheet(char *Sheet, PCSTR Url)
{
    sprintf(Sheet, XSL_BEGIN XSL_ROOT "<xsl:value-of select=\"document('%s')/d\"/>" XSL_END, Url);
}

static void
ImportSheet(char *Sheet, PCSTR Url)
{
    sprintf(Sheet, "<xsl:stylesheet version='1.0' xmlns:xsl='http://www.w3.org/1999/XSL/Transform'>"
            "<xsl:import href='%s'/><xsl:output method='text'/>" XSL_ROOT "<xsl:apply-templates/>" XSL_END, Url);
}

static void
TestEntity(UINT Version, PCSTR Url)
{
    IXMLDOMDocument2 *Source = CreateDocument(Version), *Style = CreateDocument(Version);
    BSTR Result = NULL;
    char Sheet[1024];

    DocumentSheet(Sheet, Url);
    SetFlag(Style, L"AllowDocumentFunction", TRUE);
    SetSite(Source, &SiteProvider);
    SetSite(Style, &SiteProvider);
    SetSafety(Source, 3);
    SetSafety(Style, 3);
    LoadText(Source, "<r/>");
    LoadText(Style, Sheet);
    IXMLDOMDocument2_transformNode(Source, (IXMLDOMNode *)Style, &Result);
    ok(!Result || !wcsstr(Result, L"data"), "Document %u: got %ls\n", Version, Result);
    SysFreeString(Result);
    SetSite(Style, NULL);
    SetSite(Source, NULL);
    IXMLDOMDocument2_Release(Style);
    IXMLDOMDocument2_Release(Source);
}

START_TEST(DocumentOrigin)
{
    char Data[64], Upper[64], Same[64], Redirected[64], Host[64], Secure[64], Entity[64], Style[64];
    char Path[MAX_PATH], StylePath[MAX_PATH], StyleUrl[MAX_PATH + 16], Sheet[1024];
    struct sockaddr_in Address = { 0 };
    int Size = sizeof(Address);
    UINT Version, Index;
    WCHAR Site[64];
    WSADATA WsaData;
    SOCKET Listener;
    HANDLE Thread;
    LONG Before;

    CoInitialize(NULL);
    WSAStartup(MAKEWORD(2, 2), &WsaData);
    WriteTempFile("docorigin.xml", "<d>data</d>", Path, FileUrl);
    WriteTempFile("docorigin.xsl",
                  "<xsl:stylesheet version='1.0' xmlns:xsl='http://www.w3.org/1999/XSL/Transform'>"
                  "<xsl:template match='r'>external</xsl:template></xsl:stylesheet>", StylePath, StyleUrl);

    Listener = socket(AF_INET, SOCK_STREAM, 0);
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(!bind(Listener, (struct sockaddr *)&Address, sizeof(Address)), "bind failed with %d\n", WSAGetLastError());
    ok(!listen(Listener, SOMAXCONN), "listen failed with %d\n", WSAGetLastError());
    getsockname(Listener, (struct sockaddr *)&Address, &Size);
    Port = ntohs(Address.sin_port);
    Thread = CreateThread(NULL, 0, ServerThread, (PVOID)Listener, 0, NULL);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());

    swprintf(Site, _countof(Site), L"http://127.0.0.1:%u/page.htm", Port);
    SiteAddress = Site;
    sprintf(Data, "http://127.0.0.1:%u/data.xml", Port);
    sprintf(Upper, "HTTP://127.0.0.1:%u/data.xml", Port);
    sprintf(Same, "http://127.0.0.1:%u/same", Port);
    sprintf(Redirected, "http://127.0.0.1:%u/other", Port);
    sprintf(Host, "http://localhost:%u/data.xml", Port);
    sprintf(Secure, "https://127.0.0.1:%u/data.xml", Port);
    sprintf(Entity, "http://127.0.0.1:%u/entity", Port);
    sprintf(Style, "http://127.0.0.1:%u/style", Port);

    for (Version = 0; Version < _countof(DocumentClasses); ++Version)
    {
        CheckLoad(Version, 0, FALSE, FileUrl, S_OK);
        CheckLoad(Version, 0, FALSE, Path, S_OK);
        CheckLoad(Version, 0, FALSE, Data, S_OK);
        CheckLoad(Version, 0, FALSE, Same, S_OK);
        CheckRequest(Version, 0, FALSE, FileUrl, S_OK, S_OK);
        CheckRequest(Version, 0, FALSE, Data, S_OK, S_OK);

        for (Index = 0; Index < _countof(Options); ++Index)
        {
            DWORD Safety = Options[Index];

            CheckLoad(Version, Safety, TRUE, Data, S_OK);
            CheckLoad(Version, Safety, TRUE, Upper, S_OK);
            CheckLoad(Version, Safety, TRUE, Same, S_OK);
            CheckLoad(Version, Safety, TRUE, Redirected, E_ACCESSDENIED);
            CheckRequest(Version, Safety, TRUE, Data, S_OK, S_OK);
            CheckRequest(Version, Safety, TRUE, Same, S_OK, S_OK);
            CheckRequest(Version, Safety, TRUE, Redirected, S_OK, E_ACCESSDENIED);

            Before = Hits;
            CheckLoad(Version, Safety, FALSE, FileUrl, E_ACCESSDENIED);
            CheckLoad(Version, Safety, FALSE, Path, E_ACCESSDENIED);
            CheckLoad(Version, Safety, FALSE, Data, E_ACCESSDENIED);
            CheckLoad(Version, Safety, TRUE, FileUrl, E_ACCESSDENIED);
            CheckLoad(Version, Safety, TRUE, Host, E_ACCESSDENIED);
            CheckLoad(Version, Safety, TRUE, Secure, E_ACCESSDENIED);
            CheckRequest(Version, Safety, FALSE, FileUrl, E_ACCESSDENIED, 0);
            CheckRequest(Version, Safety, FALSE, Data, E_ACCESSDENIED, 0);
            CheckRequest(Version, Safety, TRUE, FileUrl, E_ACCESSDENIED, 0);
            CheckRequest(Version, Safety, TRUE, Host, E_ACCESSDENIED, 0);
            CheckRequest(Version, Safety, TRUE, Secure, E_ACCESSDENIED, 0);
            ok(Hits == Before, "A refused address was requested\n");

            DocumentSheet(Sheet, FileUrl);
            CheckSheet(Version, Version ? 0 : Safety, Version ? Safety : 0, FALSE, Sheet, E_ACCESSDENIED, NULL);
            CheckSheet(Version, Version ? 0 : Safety, Version ? Safety : 0, TRUE, Sheet, E_ACCESSDENIED, NULL);
            CheckSheet(Version, Version ? Safety : 0, Version ? 0 : Safety, FALSE, Sheet, S_OK, L"[data]");
            DocumentSheet(Sheet, Data);
            CheckSheet(Version, Safety, Safety, TRUE, Sheet, S_OK, L"[data]");
            DocumentSheet(Sheet, Redirected);
            CheckSheet(Version, Safety, Safety, TRUE, Sheet, E_ACCESSDENIED, NULL);

            ImportSheet(Sheet, StyleUrl);
            CheckSheet(Version, 0, Safety, FALSE, Sheet, Version ? E_FAIL : E_ACCESSDENIED, NULL);
            CheckSheet(Version, 0, Safety, TRUE, Sheet, Version ? E_FAIL : E_ACCESSDENIED, NULL);
            CheckSheet(Version, Safety, 0, FALSE, Sheet, S_OK, L"[external]");
            ImportSheet(Sheet, Style);
            CheckSheet(Version, Safety, Safety, TRUE, Sheet, S_OK, L"[external]");
        }
        TestEntity(Version, Entity);
    }

    closesocket(Listener);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    DeleteFileA(StylePath);
    DeleteFileA(Path);
    WSACleanup();
    CoUninitialize();
}
