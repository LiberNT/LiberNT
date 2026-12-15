# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     The name under which the description of a category is looked up has room for each language
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

HEADER = r'''
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define __REACTOS__
#define FIXME(...) ((void)0)
#define S_OK 0
#define E_INVALIDARG ((HRESULT)0x80070057)
#define CAT_E_NODESCRIPTION ((HRESULT)0x80040161)
#define ERROR_SUCCESS 0
#define ERROR_FILE_NOT_FOUND 2
#define REG_SZ 1
#define REG_DWORD 4
typedef int32_t HRESULT, LONG;
typedef uint32_t DWORD, ULONG, LCID;
typedef uint16_t WCHAR, *PWCHAR;
typedef uint8_t BYTE, *LPBYTE;
typedef void *HKEY;
static char Name[16];
static unsigned Room;
static int Cases, Failures, TooLong;
static DWORD Type = REG_SZ;
/* Writes what the real routine writes, as far as there is room */
static int Format(WCHAR *Text, unsigned Size, const void *Unused, LCID Language)
{
    int i, n = snprintf(Name, sizeof(Name), "%X", Language);
    Room = Size;
    if ((unsigned)n + 1 > Size) TooLong = 1;
    for (i = 0; i <= n && (unsigned)i < Size; i++) Text[i] = Name[i];
    return n;
}
#define wsprintfW(t, f, l) Format(t, sizeof(t) / sizeof((t)[0]), NULL, l)
static const WCHAR Stored[] = {'T', 'e', 'x', 't', 0};
static LONG RegQueryValueExW(HKEY Key, const WCHAR *Value, void *r, DWORD *t, LPBYTE Data, DWORD *Size)
{
    unsigned i;
    if (TooLong) return ERROR_FILE_NOT_FOUND;
    for (i = 0; i < Room && Name[i]; i++) if (Value[i] != Name[i]) return ERROR_FILE_NOT_FOUND;
    *t = Type; memcpy(Data, Stored, sizeof(Stored)); *Size = sizeof(Stored); return ERROR_SUCCESS;
}
'''

MAIN = r'''
static void Case(const char *What, LCID Language)
{
    WCHAR Text[128];
    HRESULT hr;
    TooLong = 0; memset(Text, 0xcc, sizeof(Text));
    hr = COMCAT_GetCategoryDesc((HKEY)1, Language, Text, 128);
    Cases++;
    if (TooLong || hr != S_OK || memcmp(Text, Stored, sizeof(Stored))) { Failures++; printf("FAIL %s: %s\n", What, TooLong ? "the name does not fit into its buffer" : "no description"); }
}
int main(void)
{
    WCHAR Text[128];
    Case("neutral", 0);
    Case("one digit", 0x9);
    Case("English, United States", 0x409);
    Case("four digits", 0xffff);
    Case("German, phone book order", 0x10407);
    Case("Chinese, bopomofo order", 0x30404);
    Case("all sort bits", 0xf0409);
    Case("the largest number", 0xffffffff);
    Cases++; if (COMCAT_GetCategoryDesc((HKEY)1, 0x409, NULL, 128) != E_INVALIDARG) { Failures++; printf("FAIL no buffer\n"); }
    Type = REG_DWORD;
    Cases++; if (COMCAT_GetCategoryDesc((HKEY)1, 0x409, Text, 128) != CAT_E_NODESCRIPTION) { Failures++; printf("FAIL a value that is no text\n"); }
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
source = (options.root / 'dll/win32/combase/comcat.c').read_text(errors='replace').replace('\r\n', '\n')
function = re.search(r'(?ms)^static HRESULT COMCAT_GetCategoryDesc\(.*?^\}\n', source).group(0)
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text(HEADER + function + MAIN)
    subprocess.run([options.cc, '-std=gnu11', '-w', '-fshort-wchar', '-Werror=implicit-function-declaration', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
