/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Query and predicate creation rules, data sizes and occlusion predicate data
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <wine/test.h>

static void TestSizes(ID3D11Device *device)
{
    static const struct { D3D11_QUERY type; UINT size; } tests[] =
    {
        { D3D11_QUERY_EVENT, sizeof(BOOL) },
        { D3D11_QUERY_OCCLUSION, sizeof(UINT64) },
        { D3D11_QUERY_TIMESTAMP, sizeof(UINT64) },
        { D3D11_QUERY_TIMESTAMP_DISJOINT, sizeof(D3D11_QUERY_DATA_TIMESTAMP_DISJOINT) },
        { D3D11_QUERY_PIPELINE_STATISTICS, sizeof(D3D11_QUERY_DATA_PIPELINE_STATISTICS) },
        { D3D11_QUERY_OCCLUSION_PREDICATE, sizeof(BOOL) },
        { D3D11_QUERY_SO_STATISTICS, sizeof(D3D11_QUERY_DATA_SO_STATISTICS) },
    };
    D3D11_QUERY_DESC desc = {0};
    ID3D11Query *query;
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAYSIZE(tests); ++i)
    {
        desc.Query = tests[i].type;
        query = NULL;
        hr = ID3D11Device_CreateQuery(device, &desc, &query);
        ok(hr == S_OK, "query %u: %#lx\n", tests[i].type, hr);
        if (!query)
            continue;
        ok(ID3D11Query_GetDataSize(query) == tests[i].size, "query %u: size %u\n", tests[i].type,
           ID3D11Query_GetDataSize(query));
        ID3D11Query_Release(query);
    }
}

static void TestPredicates(ID3D11Device *device)
{
    D3D11_QUERY_DESC desc = {0};
    ID3D11Predicate *predicate;
    HRESULT hr;
    UINT type;

    for (type = D3D11_QUERY_EVENT; type <= D3D11_QUERY_SO_OVERFLOW_PREDICATE_STREAM3 + 1; ++type)
    {
        desc.Query = type;
        hr = ID3D11Device_CreatePredicate(device, &desc, NULL);
        if (type == D3D11_QUERY_OCCLUSION_PREDICATE)
            ok(hr == S_FALSE, "predicate %u: %#lx\n", type, hr);
        else if (type != D3D11_QUERY_SO_OVERFLOW_PREDICATE)
            ok(hr == E_INVALIDARG, "predicate %u: %#lx\n", type, hr);
    }
    desc.Query = D3D11_QUERY_SO_OVERFLOW_PREDICATE;
    predicate = NULL;
    hr = ID3D11Device_CreatePredicate(device, &desc, &predicate);
    if (FAILED(hr))
        skip("stream output overflow predicates are not available: %#lx\n", hr);
    else
        ok(ID3D11Predicate_GetDataSize(predicate) == sizeof(BOOL), "overflow predicate size %u\n",
           ID3D11Predicate_GetDataSize(predicate));
    if (predicate)
        ID3D11Predicate_Release(predicate);

    desc.Query = D3D11_QUERY_EVENT;
    desc.MiscFlags = D3D11_QUERY_MISC_PREDICATEHINT;
    hr = ID3D11Device_CreateQuery(device, &desc, NULL);
    ok(hr == E_INVALIDARG, "event query with the predicate hint: %#lx\n", hr);
    desc.MiscFlags = 2;
    hr = ID3D11Device_CreateQuery(device, &desc, NULL);
    ok(hr == E_INVALIDARG, "event query with undefined misc flags: %#lx\n", hr);
    desc.Query = D3D11_QUERY_OCCLUSION_PREDICATE;
    desc.MiscFlags = D3D11_QUERY_MISC_PREDICATEHINT;
    hr = ID3D11Device_CreatePredicate(device, &desc, NULL);
    ok(hr == S_FALSE, "occlusion predicate with the predicate hint: %#lx\n", hr);
}

static void TestEmptyPredicate(ID3D11Device *device, ID3D11DeviceContext *context)
{
    D3D11_QUERY_DESC desc = {D3D11_QUERY_OCCLUSION_PREDICATE, 0};
    ID3D11Predicate *predicate = NULL;
    UINT64 samples = 0xdeadbeef;
    BOOL value = 0xcc;
    DWORD start;
    HRESULT hr;

    hr = ID3D11Device_CreatePredicate(device, &desc, &predicate);
    ok(hr == S_OK, "occlusion predicate: %#lx\n", hr);
    if (!predicate)
        return;
    ID3D11DeviceContext_Begin(context, (ID3D11Asynchronous *)predicate);
    ID3D11DeviceContext_End(context, (ID3D11Asynchronous *)predicate);
    ID3D11DeviceContext_Flush(context);
    start = GetTickCount();
    while ((hr = ID3D11DeviceContext_GetData(context, (ID3D11Asynchronous *)predicate, &value, sizeof(value), 0))
            == S_FALSE && GetTickCount() - start < 1000)
        Sleep(0);
    ok(hr == S_OK && value == FALSE, "empty occlusion predicate: %#lx, %d\n", hr, value);
    hr = ID3D11DeviceContext_GetData(context, (ID3D11Asynchronous *)predicate, &samples, sizeof(samples), 0);
    ok(hr == E_INVALIDARG, "occlusion predicate read as 64 bits: %#lx\n", hr);
    ID3D11Predicate_Release(predicate);
}

START_TEST(query_rules)
{
    static const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    ID3D11DeviceContext *context = NULL;
    ID3D11Device *device = NULL;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &level, 1, D3D11_SDK_VERSION, &device, NULL,
            &context);
    if (FAILED(hr))
    {
        skip("no feature level 11_0 device: %#lx\n", hr);
        return;
    }
    TestSizes(device);
    TestPredicates(device);
    TestEmptyPredicate(device, context);
    ID3D11DeviceContext_Release(context);
    ID3D11Device_Release(device);
}
