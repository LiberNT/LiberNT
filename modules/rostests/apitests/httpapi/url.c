/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for HttpPrepareUrl
 * COPYRIGHT:   Copyright 2027 Piery Garot <piery@garot.net>
 */

#include "httpapi_config.h"

static ULONG (WINAPI *prepare)(void *, ULONG, const WCHAR *, WCHAR **);

static void test_urls(void)
{
    static const struct { const WCHAR *url, *prepared; } urls[] =
    {
        {L"HTTP://+:59982/ABC/Def", L"http://+:59982/ABC/Def"},
        {L"http://*:59982/", L"http://*:59982/"},
        {L"http://Host.Example:59982/", L"http://Host.Example:59982/"},
        {L"http://127.0.0.1:59982/", L"http://127.0.0.1:59982/"},
        {L"http://[0:0::1]:59982/", L"http://[::1]:59982/"},
        {L"http://[fe80::1%3]:59982/", L"http://[fe80::1]:59982/"},
        {L"http://a:59982:127.0.0.1/", L"http://a:59982:127.0.0.1/"},
        {L"http://127.0.0.1:59982:127.0.0.2/", L"http://127.0.0.1:59982/"},
        {L"http://[::1]:59982:127.0.0.1/", NULL},
        {L"http://*:59982:127.0.0.1/", L"http://*:59982/"},
        {L"http://a-.b_c:59982/", L"http://a-.b_c:59982/"},
        {L"http://a.1:59982/", L"http://a.1:59982/"},
        {L"http://-a:59982/", NULL},
        {L"http://a.-b:59982/", NULL},
        {L"http://a.:59982/", NULL},
        {L"http://a..b:59982/", NULL},
        {L"http://1:59982/", NULL},
        {L"http://1.2.3:59982/", NULL},
        {L"http://1.2.3.256:59982/", NULL},
        {L"http://01.2.3.4:59982/", NULL},
        {L"http://0.0.0.0:59982/", L"http://0.0.0.0:59982/"},
        {L"http://[::]:59982/", L"http://[::]:59982/"},
        {L"http://[]:59982/", NULL},
        {L"http://[::1:59982/", NULL},
        {L"http://:59982/", NULL},
        {L"http://a@b:59982/", NULL},
        {L"http://a+b:59982/", NULL},
        {L"http://**:59982/", NULL},
        {L"http://b\x00fc" L"cher.de:59982/", L"http://b\x00fc" L"cher.de:59982/"},
        {L"http://xn--bcher-kva.de:59982/", L"http://b\x00fc" L"cher.de:59982/"},
        {L"http://\xff0a/", L"http://*:80/"},
        {L"http://\xff11.\xff12.\xff13.\xff14/", L"http://1.2.3.4:80/"},
        {L"http://\xff11/", L"http://1:80/"},
        {L"http://\xff41\xff42/", L"http://ab:80/"},
        {L"http://a\x3002" L"b/", L"http://a.b:80/"},
        {L"http://a\xff3f" L"b/", L"http://a_b:80/"},
        {L"http://\xfb01/", L"http://fi:80/"},
        {L"http://\x4e2d\x6587/", L"http://\x4e2d\x6587:80/"},
        {L"http://a\xff0f" L"b/", NULL},
        {L"http://a\xff20" L"b/", NULL},
        {L"http://a\xff05" L"b/", NULL},
        {L"http://a\xff1a" L"b/", NULL},
        {L"http://\xff0d" L"a/", NULL},
        {L"http://a\x2024" L"b/", NULL},
        {L"http://a/", L"http://a:80/"},
        {L"https://a", L"https://a:443/"},
        {L"http://a:59982", L"http://a:59982/"},
        {L"http://a:/", NULL},
        {L"http://a:0/", NULL},
        {L"http://a:080/", NULL},
        {L"http://a:65536/", NULL},
        {L"http://a:+1/", NULL},
        {L"http://a:1x/", NULL},
        {L"ftp://a:59982/", NULL},
        {L"", NULL},
        {L"http://a:59982/b c/", L"http://a:59982/b c/"},
        {L"http://a:59982/b<\"|>c/", L"http://a:59982/b<\"|>c/"},
        {L"http://a:59982/b/.", L"http://a:59982/b/"},
        {L"http://a:59982/b./.c/.../", L"http://a:59982/b./.c/.../"},
        {L"http://a:59982/./b/", L"http://a:59982/b/"},
        {L"http://a:59982/b/../c", L"http://a:59982/c"},
        {L"http://a:59982/b/..", L"http://a:59982/"},
        {L"http://a:59982/../b", NULL},
        {L"http://a:59982/b//c/", L"http://a:59982/b/c/"},
        {L"http://a:59982/b\\c", L"http://a:59982/b/c"},
        {L"http://a:59982/b?c", L"http://a:59982/b"},
        {L"http://a:59982/b#c", NULL},
        {L"http://a:59982/b*c", NULL},
        {L"http://a:59982/%41/", NULL},
        {L"http://a:59982/\t/", NULL},
        {L"http://a:59982/\x7f/", NULL},
    };
    WCHAR *prepared;
    ULONG i, ret;

    for (i = 0; i < ARRAYSIZE(urls); i++)
    {
        prepared = (WCHAR *)0xdeadbeef;
        ret = prepare(NULL, 0, urls[i].url, &prepared);
        ok(ret == (urls[i].prepared ? NO_ERROR : ERROR_INVALID_PARAMETER), "URL %lu: returned %lu\n", i, ret);
        if (ret == NO_ERROR)
        {
            if (urls[i].prepared)
                ok(!wcscmp(prepared, urls[i].prepared), "URL %lu: prepared as %ls\n", i, prepared);
            HeapFree(GetProcessHeap(), 0, prepared);
        }
        else
        {
            ok(prepared == NULL, "URL %lu: prepared URL %p\n", i, prepared);
        }
    }
    ok_ret(prepare(&i, 0, L"http://a/", &prepared), ERROR_INVALID_PARAMETER);
    ok_ret(prepare(NULL, 1, L"http://a/", &prepared), ERROR_INVALID_PARAMETER);
    ok_ret(prepare(NULL, 0, NULL, &prepared), ERROR_INVALID_PARAMETER);
    ok_ret(prepare(NULL, 0, L"http://a/", NULL), ERROR_INVALID_PARAMETER);
}

START_TEST(url)
{
    HTTPAPI_VERSION version = HTTPAPI_VERSION_2;
    WCHAR *prepared;
    ULONG ret;

    if (!(prepare = get_httpapi("HttpPrepareUrl")))
        return;
    ok_ret(prepare(NULL, 0, L"http://a/", &prepared), ERROR_INVALID_HANDLE);
    ret = HttpInitialize(version, HTTP_INITIALIZE_SERVER, NULL);
    ok(ret == NO_ERROR, "HttpInitialize returned %lu\n", ret);
    if (ret != NO_ERROR)
        return;
    test_urls();
    HttpTerminate(HTTP_INITIALIZE_SERVER, NULL);
}
