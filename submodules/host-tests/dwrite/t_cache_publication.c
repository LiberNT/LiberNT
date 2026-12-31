/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DWrite face cache publication racing an unregister of its loader, on the real factory cache code
 * COPYRIGHT:   Copyright 2026 Sabaoon Ullah <sabaoongfx@gmail.com>
 */

#define COBJMACROS
#define _WINSOCKAPI_
#define _WINSOCK2API_

#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>

#include "windef.h"
#include "winbase.h"
#include "winuser.h"
#include "winreg.h"
#include "winternl.h"

#include "initguid.h"

#include "dwrite_private.h"
#include "wine/debug.h"

#define wcsicmp _wcsicmp
#define wcsnicmp _wcsnicmp
#define wcslwr _wcslwr

#define EnterCriticalSection(cs) TestEnterCriticalSection(cs)
#define LeaveCriticalSection(cs) TestLeaveCriticalSection(cs)

static CRITICAL_SECTION *TestHookCs;
static void (*TestHook)(void);
static int TestLockDepth;

static void TestEnterCriticalSection(CRITICAL_SECTION *cs)
{
    (void)cs;
    TestLockDepth++;
}

/* The hook runs after the real unlock, where the publisher has nothing left to do but return */
static void TestLeaveCriticalSection(CRITICAL_SECTION *cs)
{
    void (*hook)(void) = NULL;

    TestLockDepth--;
    if (cs == TestHookCs && TestHook)
    {
        hook = TestHook;
        TestHook = NULL;
        hook();
    }
}

#include "../../../dll/win32/dwrite/main.c"

int ros_dbg_log(enum __wine_debug_class cls, struct __wine_debug_channel *ch, const char *file,
                const char *func, const int line, const char *format, ...)
{
    return 0;
}

const char *wine_dbg_sprintf(const char *format, ...)
{
    return "";
}

const char *wine_dbgstr_wn(const WCHAR *s, int n)
{
    return "";
}

void fontface_detach_from_cache(IDWriteFontFace7 *iface)
{
    CONTAINING_RECORD(iface, struct dwrite_fontface, IDWriteFontFace7_iface)->cached = NULL;
}

static unsigned int Checks, Failures;

#define CHECK(x)                                                                        \
    do                                                                                  \
    {                                                                                   \
        Checks++;                                                                       \
        if (!(x))                                                                       \
        {                                                                               \
            Failures++;                                                                 \
            printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #x);                      \
        }                                                                               \
    } while (0)

struct fake_loader
{
    IDWriteFontFileLoader iface;
    ULONG refcount;
};

struct fake_file
{
    IDWriteFontFile iface;
    struct fake_loader *loader;
};

static HRESULT STDMETHODCALLTYPE loader_QueryInterface(IDWriteFontFileLoader *iface, REFIID riid, void **obj)
{
    *obj = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE loader_AddRef(IDWriteFontFileLoader *iface)
{
    return ++CONTAINING_RECORD(iface, struct fake_loader, iface)->refcount;
}

static ULONG STDMETHODCALLTYPE loader_Release(IDWriteFontFileLoader *iface)
{
    return --CONTAINING_RECORD(iface, struct fake_loader, iface)->refcount;
}

static HRESULT STDMETHODCALLTYPE loader_CreateStreamFromKey(IDWriteFontFileLoader *iface, const void *key,
        UINT32 key_size, IDWriteFontFileStream **stream)
{
    *stream = NULL;
    return E_NOTIMPL;
}

static const IDWriteFontFileLoaderVtbl fake_loader_vtbl =
{
    loader_QueryInterface,
    loader_AddRef,
    loader_Release,
    loader_CreateStreamFromKey,
};

static HRESULT STDMETHODCALLTYPE file_QueryInterface(IDWriteFontFile *iface, REFIID riid, void **obj)
{
    *obj = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE file_AddRef(IDWriteFontFile *iface)
{
    return 1;
}

static ULONG STDMETHODCALLTYPE file_Release(IDWriteFontFile *iface)
{
    return 1;
}

static HRESULT STDMETHODCALLTYPE file_GetReferenceKey(IDWriteFontFile *iface, const void **key, UINT32 *key_size)
{
    *key = NULL;
    *key_size = 0;
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE file_GetLoader(IDWriteFontFile *iface, IDWriteFontFileLoader **loader)
{
    struct fake_loader *fake = CONTAINING_RECORD(iface, struct fake_file, iface)->loader;

    IDWriteFontFileLoader_AddRef(&fake->iface);
    *loader = &fake->iface;
    return S_OK;
}

static const IDWriteFontFileVtbl fake_file_vtbl =
{
    file_QueryInterface,
    file_AddRef,
    file_Release,
    file_GetReferenceKey,
    file_GetLoader,
    NULL,
};

static struct dwritefactory *TestFactory;
static struct fake_loader *TestLoader;
static HRESULT TestHookResult = E_FAIL;

static void unregister_hook(void)
{
    TestHookResult = IDWriteFactory7_UnregisterFontFileLoader(&TestFactory->IDWriteFactory7_iface, &TestLoader->iface);
}

static void init_factory(struct dwritefactory *factory)
{
    memset(factory, 0, sizeof(*factory));
    factory->IDWriteFactory7_iface.lpVtbl = &dwritefactoryvtbl;
    factory->refcount = 1;
    list_init(&factory->localfontfaces);
    list_init(&factory->collection_loaders);
    list_init(&factory->file_loaders);
    TestFactory = factory;
}

static void init_loader(struct fake_loader *loader)
{
    memset(loader, 0, sizeof(*loader));
    loader->iface.lpVtbl = &fake_loader_vtbl;
    loader->refcount = 1;
    TestLoader = loader;
}

static void test_publish_then_unregister(void)
{
    struct dwritefactory factory;
    struct fake_loader loader;
    struct fake_file file = {{&fake_file_vtbl}};
    struct dwrite_fontface face;
    HRESULT hr;

    init_factory(&factory);
    init_loader(&loader);
    file.loader = &loader;
    memset(&face, 0, sizeof(face));

    hr = IDWriteFactory7_RegisterFontFileLoader(&factory.IDWriteFactory7_iface, &loader.iface);
    CHECK(hr == S_OK);

    /* Unlock, then the unregister completes, then the publisher returns */
    TestHookCs = &factory.cs;
    TestHook = unregister_hook;
    factory_cache_fontface(&factory.IDWriteFactory7_iface, &file.iface, &face);
    CHECK(TestHook == NULL);
    CHECK(TestHookResult == S_OK);

    CHECK(face.cached == NULL);
    CHECK(factory_get_file_loader(&factory, &loader.iface) == NULL);
    CHECK(loader.refcount == 1);
    CHECK(list_empty(&factory.file_loaders));
    TestHookCs = NULL;
}

static void test_publish_then_release_registration(void)
{
    struct dwritefactory factory;
    struct fake_loader loader;
    struct fake_file file = {{&fake_file_vtbl}};
    struct dwrite_fontface face;
    HRESULT hr;

    init_factory(&factory);
    init_loader(&loader);
    file.loader = &loader;
    memset(&face, 0, sizeof(face));

    hr = IDWriteFactory7_RegisterFontFileLoader(&factory.IDWriteFactory7_iface, &loader.iface);
    CHECK(hr == S_OK);

    factory_cache_fontface(&factory.IDWriteFactory7_iface, &file.iface, &face);
    CHECK(face.cached != NULL);
    CHECK(!list_empty(&factory_get_file_loader(&factory, &loader.iface)->fontfaces));

    hr = IDWriteFactory7_UnregisterFontFileLoader(&factory.IDWriteFactory7_iface, &loader.iface);
    CHECK(hr == S_OK);
    CHECK(face.cached == NULL);
    CHECK(factory_get_file_loader(&factory, &loader.iface) == NULL);
    CHECK(loader.refcount == 1);
}

int main(void)
{
    test_publish_then_unregister();
    test_publish_then_release_registration();

    printf("dwrite.cache_publication: %u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
