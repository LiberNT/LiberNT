#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     The background processing tests of d3d12_apitest must wait for accepted work, and only for accepted work
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()

tests = pathlib.Path(args.root) / 'modules/rostests/apitests/d3d12'


def extract(file, pattern):
    match = re.search(r'(?ms)^' + pattern + r'.*?^\}\n', (tests / file).read_text())
    if not match:
        print(f'FAIL {pattern} not found in {file}')
        sys.exit(1)
    return match.group(0)


defines = re.findall(r'(?m)^#define D3D12_TEST_WAIT .*$', (tests / 'd3d12_apitest.h').read_text())
if len(defines) != 1:
    print('FAIL D3D12_TEST_WAIT not found')
    sys.exit(1)

fixture = r'''
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>

typedef uint32_t DWORD;
typedef uint32_t UINT;
typedef int32_t HRESULT;
typedef int BOOL;
typedef struct fake_event *HANDLE;
struct fake_event { bool open, signaled; };

#define TRUE 1
#define FALSE 0
#define INFINITE 0xffffffffu
#define WAIT_OBJECT_0 0u
#define WAIT_TIMEOUT 258u
#define S_OK ((HRESULT)0)
#define E_FAIL ((HRESULT)0x80004005)
#define E_INVALIDARG ((HRESULT)0x80070057)
#define FAILED(hr) ((HRESULT)(hr) < 0)
#define __uuidof(type) 0

enum D3D12_FEATURE { D3D12_FEATURE_D3D12_OPTIONS6, D3D12_FEATURE_SHADER_CACHE };
enum { D3D12_SHADER_CACHE_SUPPORT_SINGLE_PSO = 1 };
enum D3D12_BACKGROUND_PROCESSING_MODE
{
    D3D12_BACKGROUND_PROCESSING_MODE_ALLOWED,
    D3D12_BACKGROUND_PROCESSING_MODE_ALLOW_INTRUSIVE_MEASUREMENTS,
    D3D12_BACKGROUND_PROCESSING_MODE_DISABLE_BACKGROUND_WORK,
    D3D12_BACKGROUND_PROCESSING_MODE_DISABLE_PROFILING_BY_SYSTEM,
    D3D12_BACKGROUND_PROCESSING_MODE_LIMIT = 15,
};
enum D3D12_MEASUREMENTS_ACTION
{
    D3D12_MEASUREMENTS_ACTION_KEEP_ALL,
    D3D12_MEASUREMENTS_ACTION_COMMIT_RESULTS,
    D3D12_MEASUREMENTS_ACTION_COMMIT_RESULTS_HIGH_PRIORITY,
    D3D12_MEASUREMENTS_ACTION_DISCARD_PREVIOUS,
    D3D12_MEASUREMENTS_ACTION_LIMIT = 15,
};
struct D3D12_FEATURE_DATA_D3D12_OPTIONS6 { BOOL BackgroundProcessingSupported; };
struct D3D12_FEATURE_DATA_SHADER_CACHE { UINT SupportFlags; };

/* Late: the accepted work completes only once the test waits for it without a limit. */
enum behavior { Late, Rejected, Unsupported };

static behavior Behavior;
static fake_event Event;
static HANDLE Pending;
static int References, Submissions, Completions, EndlessWaits, Failures;

struct ID3D12Device6
{
    HRESULT SetBackgroundProcessingMode(D3D12_BACKGROUND_PROCESSING_MODE mode, D3D12_MEASUREMENTS_ACTION action,
                                        HANDLE event, BOOL *further)
    {
        if ((int)mode > D3D12_BACKGROUND_PROCESSING_MODE_DISABLE_PROFILING_BY_SYSTEM ||
            (int)action > D3D12_MEASUREMENTS_ACTION_DISCARD_PREVIOUS)
            return E_INVALIDARG;
        if (action != D3D12_MEASUREMENTS_ACTION_COMMIT_RESULTS)
            return event ? E_INVALIDARG : S_OK;
        if (Behavior == Rejected)
            return E_FAIL;
        if (further)
            *further = FALSE;
        if (!event)
            return S_OK;
        ++Submissions;
        if (Behavior == Late)
            Pending = event;
        else
            event->signaled = true;
        return S_OK;
    }
    void Release() { --References; }
};

struct ID3D12Device
{
    ID3D12Device6 device6;

    HRESULT CheckFeatureSupport(D3D12_FEATURE feature, void *data, UINT)
    {
        if (feature == D3D12_FEATURE_D3D12_OPTIONS6)
            ((D3D12_FEATURE_DATA_D3D12_OPTIONS6 *)data)->BackgroundProcessingSupported = Behavior != Unsupported;
        else
            ((D3D12_FEATURE_DATA_SHADER_CACHE *)data)->SupportFlags = D3D12_SHADER_CACHE_SUPPORT_SINGLE_PSO;
        return S_OK;
    }
    HRESULT QueryInterface(int, void **object)
    {
        ++References;
        *object = &device6;
        return S_OK;
    }
    HRESULT GetDeviceRemovedReason() { return S_OK; }
    void Release() { --References; }
};

static ID3D12Device Device;

static DWORD GetLastError(void) { return 0; }
static HANDLE CreateEventW(void *, BOOL, BOOL, const void *)
{
    Event.open = true;
    Event.signaled = false;
    return &Event;
}
static void CloseHandle(HANDLE event) { event->open = false; }
static DWORD WaitForSingleObject(HANDLE event, DWORD timeout)
{
    if (!event->signaled && timeout == INFINITE)
    {
        if (Pending == event)
        {
            Pending = NULL;
            event->signaled = true;
            ++Completions;
        }
        else
        {
            ++EndlessWaits;
        }
    }
    return event->signaled ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
}
static ID3D12Device *d3d12_test_create_device(void) { ++References; return &Device; }
static BOOL DeveloperModeResult(HRESULT hr) { return hr == S_OK; }
static void trace(const char *, ...) { }
static void ok(int condition, const char *format, ...)
{
    va_list arguments;

    if (condition)
        return;
    ++Failures;
    va_start(arguments, format);
    printf("  check failed: ");
    vprintf(format, arguments);
    va_end(arguments);
}
''' + defines[0] + '\n' + extract('versions.cpp', r'static void TestBackgroundProcessing\(') \
    + extract('bgwork.cpp', r'static void RunBackgroundWork\(') + r'''
static void Versions(void) { TestBackgroundProcessing(&Device); }
static void Bgwork(void) { RunBackgroundWork(NULL); }

int main(void)
{
    static const struct { const char *name; void (*run)(void); } functions[] = { { "versions", Versions }, { "bgwork", Bgwork } };
    static const char *const names[] = { "late completion", "rejected request", "no background processing" };
    int bad = 0;

    for (const auto &function : functions)
    {
        for (int i = Late; i <= Unsupported; ++i)
        {
            bool good;

            Behavior = (behavior)i;
            Event = {};
            Pending = NULL;
            References = Submissions = Completions = EndlessWaits = Failures = 0;
            function.run();
            good = !EndlessWaits && !References && !Event.open && !Pending;
            if (Behavior == Rejected)
                good = good && Failures && !Submissions;
            else
                good = good && !Failures && Submissions == 1 && Completions == (Behavior == Late);
            printf("%s %s, %s: %d failed checks, %d completions, %d endless waits, %d references left\n", good ? "ok  " : "FAIL",
                   function.name, names[i], Failures, Completions, EndlessWaits, References);
            bad += !good;
        }
    }
    printf("%s\n", bad ? "FAILED" : "PASS");
    return bad != 0;
}
'''

with tempfile.TemporaryDirectory() as directory:
    path = pathlib.Path(directory)
    (path / 'test.cpp').write_text(fixture)
    build = subprocess.run([args.cc, '-x', 'c++', '-std=c++17', '-Wall', '-Wextra', '-Wno-unused-function', '-Werror', str(path / 'test.cpp'),
                            '-o', str(path / 'test')], capture_output=True, text=True)
    if build.returncode:
        print(build.stderr)
        sys.exit(1)
    sys.exit(subprocess.run([str(path / 'test')]).returncode)
