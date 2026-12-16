# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     The llvmpipe shared shader cache stores and reloads JIT objects that carry dead writable data
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--clang', default='clang')
parser.add_argument('--mingw', default='x86_64-w64-mingw32-gcc')
parser.add_argument('--wine', default='wine')
parser.add_argument('--source', default=None)
parser.add_argument('--llvm-include', default='/usr/lib/llvm-21/include')
args = parser.parse_args()

mesa = pathlib.Path(args.root).resolve() / 'submodules/mesa'
gallivm = mesa / 'src/gallium/auxiliary/gallivm'
for tool in (args.clang, args.mingw, args.wine):
    if not shutil.which(tool):
        print('SKIP: %s not found' % tool)
        sys.exit(0)

# One JIT-like object per case: the large code model of the llvmpipe JIT, Win64 entry point, ELF container.
dead_data = r'''
__attribute__((used)) static int dead_state[2] = {63, 63};
float __attribute__((ms_abi)) fs_variant_partial(float x) { return x * 1.5f + 0.25f; }
'''
live_data = r'''
static volatile float bias = 0.25f;
float __attribute__((ms_abi)) fs_variant_partial(float x) { bias = bias + 1.0f; return x * 1.5f + bias; }
'''

driver = r'''
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lp_bld_shared_cache.h"
#define CHECK(x) do { if (!(x)) { printf("%s:%d: %s failed\n", argv[1], __LINE__, #x); return 1; } } while (0)
typedef float (__attribute__((ms_abi)) *entry_fn)(float);
int main(int argc, char **argv)
{
    static const char *const names[LP_SHARED_CACHE_MAX_ENTRIES] = { "fs_variant_partial" };
    uint8_t key[32];
    void *entries[LP_SHARED_CACHE_MAX_ENTRIES] = { 0 };
    char dir[MAX_PATH];
    FILE *f;
    long size;
    void *elf;
    struct lp_shared_cache *cache;
    struct lp_shared_code *code;
    int expect_cached = atoi(argv[2]);

    GetTempPathA(sizeof(dir), dir);
    strcat(dir, "lpshc-");
    strcat(dir, argv[1]);
    CHECK(SetEnvironmentVariableA("MESA_SHADER_CACHE_DIR", dir));
    f = fopen(argv[1], "rb");
    CHECK(f != NULL);
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    elf = malloc(size);
    CHECK(fread(elf, 1, size, f) == (size_t)size);
    fclose(f);
    memset(key, 0x5a, sizeof(key));
    key[0] = (uint8_t)GetCurrentProcessId();
    key[1] = (uint8_t)GetTickCount();

    cache = lp_shared_cache_create();
    CHECK(cache != NULL);
    CHECK(lp_shared_cache_lookup(cache, LP_SHCACHE_STAGE_FS, key, 1, entries) == NULL);
    CHECK(lp_shared_cache_store(cache, LP_SHCACHE_STAGE_FS, key, elf, size, 1, names) == expect_cached);
    code = lp_shared_cache_lookup(cache, LP_SHCACHE_STAGE_FS, key, 1, entries);
    if (!expect_cached)
    {
        CHECK(code == NULL);
        printf("%s: not cached\n", argv[1]);
        return 0;
    }
    CHECK(code != NULL);
    CHECK(entries[0] != NULL);
    CHECK(((entry_fn)entries[0])(2.0f) == 3.25f);
    lp_shared_code_destroy(code);
    lp_shared_cache_destroy(cache);
    printf("%s: cached and reloaded\n", argv[1]);
    return 0;
}
'''

stubs = r'''
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "util/u_cpu_detect.h"
unsigned lp_native_vector_width = 256;
struct _util_cpu_caps_state_t _util_cpu_caps_state;
void _util_cpu_detect_once(void) { _util_cpu_caps_state.detect_done = 1; }
unsigned gallivm_get_perf_flags(void) { return 0; }
bool debug_get_bool_option(const char *name, bool dfault) { const char *v = getenv(name); return v ? !strcmp(v, "1") || !strcmp(v, "true") : dfault; }
void _debug_printf(const char *format, ...) { (void)format; }
int64_t os_time_get_nano(void) { return 0; }
void call_once(once_flag *flag, void (*func)(void)) { (void)flag; func(); }
'''

with tempfile.TemporaryDirectory() as tmp:
    t = pathlib.Path(tmp)
    shutil.copy(args.source or (gallivm / 'lp_bld_shared_cache.c'), t / 'lp_bld_shared_cache.c')
    (t / 'lp_bld_init.h').write_text('unsigned gallivm_get_perf_flags(void);\n')
    (t / 'lp_bld_type.h').write_text('extern unsigned lp_native_vector_width;\n')
    (t / 'driver.c').write_text(driver)
    (t / 'stubs.c').write_text(stubs)
    for name, text in (('dead', dead_data), ('live', live_data)):
        (t / (name + '.c')).write_text(text)
        subprocess.run([args.clang, '-target', 'x86_64-unknown-linux-gnu', '-O2', '-mcmodel=large',
                        '-mlarge-data-threshold=0', '-fno-pic', '-c', name + '.c', '-o', name + '.elf'],
                       cwd=t, check=True)
    inc = ['-I.', '-I%s' % gallivm, '-I%s' % (mesa / 'src'), '-I%s' % (mesa / 'include'),
           '-I%s' % (mesa / 'src/gallium/include'), '-I%s' % (mesa / 'src/gallium/auxiliary'),
           '-I%s' % args.llvm_include]
    defs = ['-DPACKAGE_VERSION="test"', '-DMESA_LLVM_VERSION_STRING="test"', '-DGALLIVM_USE_ORCJIT=1',
            '-DBLAKE3_NO_SSE2', '-DBLAKE3_NO_SSE41', '-DBLAKE3_NO_AVX2', '-DBLAKE3_NO_AVX512', '-DBLAKE3_USE_NEON=0',
            '-D_WIN32_WINNT=0x0A00', '-DHAVE_STRUCT_TIMESPEC']
    sources = ['lp_bld_shared_cache.c', 'driver.c', 'stubs.c',
               str(mesa / 'src/util/mesa-blake3.c'), str(mesa / 'src/util/crc32.c'),
               str(mesa / 'src/util/blake3/blake3.c'), str(mesa / 'src/util/blake3/blake3_dispatch.c'),
               str(mesa / 'src/util/blake3/blake3_portable.c')]
    subprocess.run([args.mingw, '-O1', '-std=gnu11', '-w'] + defs + inc + sources + ['-o', 'shcache.exe'],
                   cwd=t, check=True)
    env = dict(os.environ, WINEDEBUG='-all', WINEPREFIX=str(t / 'prefix'))
    failed = False
    for name, expect in (('dead.elf', '1'), ('live.elf', '0')):
        r = subprocess.run([args.wine, 'shcache.exe', name, expect], cwd=t, env=env,
                           capture_output=True, text=True, timeout=300)
        print(r.stdout.strip())
        failed |= r.returncode != 0
    sys.exit(1 if failed else 0)
