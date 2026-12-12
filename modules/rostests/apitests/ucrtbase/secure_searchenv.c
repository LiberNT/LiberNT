/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise secure environment-search validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <direct.h>
#include <errno.h>
#include <io.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef errno_t (__cdecl *Search8Fn)(const char *, const char *, char *, size_t);
typedef errno_t (__cdecl *SearchWFn)(const wchar_t *, const wchar_t *, wchar_t *, size_t);
static Search8Fn p_searchenv_s;
static SearchWFn p_wsearchenv_s;
static unsigned InvalidParameters;
static volatile size_t ZeroSize;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static size_t DirectLength;

static void Hex8(const unsigned char *b, char out[17])
{
    static const char h[]="0123456789abcdef";
    int i;
    for(i=0;i<8;++i){out[i*2]=h[b[i]>>4];out[i*2+1]=h[b[i]&15];}
    out[16]=0;
}
static void HexW(const wchar_t *b, char out[17])
{
    unsigned char c[8];int i;
    for(i=0;i<8;++i)c[i]=(unsigned char)b[i];
    Hex8(c,out);
}

static void Run8(const char *Name,const char *File,const char *Env,size_t Size,int NullResult,
                errno_t ExpectedResult,int ExpectedErrno,unsigned ExpectedHandlers,
                size_t ExpectedLength,const char *ExpectedString,const char *ExpectedHex,
                int CheckHex,int Direct)
{
    char b[MAX_PATH + 40],hex[17];errno_t r;size_t len;int error;
    memset(b,0x55,sizeof(b));
    InvalidParameters=0;errno=7;
    if(Direct){Size=sizeof(b);ExpectedLength=DirectLength;}
    r=p_searchenv_s(File,Env,NullResult?NULL:b,Size);
    error=errno;
    len=strnlen(b,Direct?sizeof(b):40);Hex8((const unsigned char*)b,hex);
    ok(r == ExpectedResult, "%s result %d expected %d\n", Name, r, ExpectedResult);
    ok(error == ExpectedErrno, "%s errno %d expected %d\n", Name, error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "%s handlers %u expected %u\n", Name, InvalidParameters, ExpectedHandlers);
    ok(len == ExpectedLength, "%s length %lu expected %lu\n", Name, (unsigned long)len, (unsigned long)ExpectedLength);
    if (Direct)
        ok(len >= 13 && strcmp(b + len - 13, "\\localhit.dat") == 0, "%s direct suffix mismatch\n", Name);
    else if (len < 40)
        ok(strcmp(b, ExpectedString) == 0, "%s string mismatch\n", Name);
    ok(!CheckHex || strcmp(hex, ExpectedHex) == 0, "%s output bytes mismatch\n", Name);
}
static void RunW(const char *Name,const wchar_t *File,const wchar_t *Env,size_t Size,int NullResult,
                 errno_t ExpectedResult,int ExpectedErrno,unsigned ExpectedHandlers,
                 size_t ExpectedLength,const char *ExpectedString,const char *ExpectedHex,
                 int CheckHex,int Direct)
{
    wchar_t b[MAX_PATH + 40];char hex[17],mb[40];errno_t r;size_t len,i;int error;
    for(i=0;i<ARRAY_SIZE(b);++i)b[i]=0x5555;
    InvalidParameters=0;errno=7;
    if(Direct){Size=ARRAY_SIZE(b);ExpectedLength=DirectLength;}
    r=p_wsearchenv_s(File,Env,NullResult?NULL:b,Size);
    error=errno;
    len=wcsnlen(b,Direct?ARRAY_SIZE(b):40);HexW(b,hex);
    for(i=0;i<len&&i<39;++i)mb[i]=(char)b[i];mb[len<39?len:39]=0;
    ok(r == ExpectedResult, "%s result %d expected %d\n", Name, r, ExpectedResult);
    ok(error == ExpectedErrno, "%s errno %d expected %d\n", Name, error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "%s handlers %u expected %u\n", Name, InvalidParameters, ExpectedHandlers);
    ok(len == ExpectedLength, "%s length %lu expected %lu\n", Name, (unsigned long)len, (unsigned long)ExpectedLength);
    if (Direct)
        ok(len >= 13 && wcscmp(b + len - 13, L"\\localhit.dat") == 0, "%s direct suffix mismatch\n", Name);
    else if (len < 40)
        ok(strcmp(mb, ExpectedString) == 0, "%s string mismatch\n", Name);
    ok(!CheckHex || strcmp(hex, ExpectedHex) == 0, "%s output bytes mismatch\n", Name);
}

static void MakeFile(const char *Path)
{
    FILE *f=fopen(Path,"wb");
    if(f){fputc('x',f);fclose(f);}
}

START_TEST(secure_searchenv)
{
    HMODULE Ucrt=GetModuleHandleW(L"ucrtbase.dll");
    char Directory[MAX_PATH] = "";
    p_searchenv_s=(Search8Fn)GetProcAddress(Ucrt,"_searchenv_s");
    p_wsearchenv_s=(SearchWFn)GetProcAddress(Ucrt,"_wsearchenv_s");
    ok(p_searchenv_s != NULL, "_searchenv_s export is missing\n");
    ok(p_wsearchenv_s != NULL, "_wsearchenv_s export is missing\n");
    if(!p_searchenv_s||!p_wsearchenv_s)return;
    _set_invalid_parameter_handler(CountInvalidParameter);
    ok(GetCurrentDirectoryA(sizeof(Directory), Directory) != 0, "GetCurrentDirectoryA failed, error %lu\n", GetLastError());
    DirectLength = strlen(Directory);
    if (DirectLength && Directory[DirectLength - 1] != '\\')
        DirectLength++;
    DirectLength += strlen("localhit.dat");
    _mkdir("sd");
    MakeFile("sd\\target.dat");
    MakeFile("localhit.dat");
    _putenv("SECSV=sd");
    _putenv("SECSV_MULTI=missingdir;sd");
    _putenv("SECSV_EMPTY=;sd");
    _putenv("SECSV_SLASH=sd\\");
    _wputenv(L"WSECSV=sd");
    _wputenv(L"WSECSV_MULTI=missingdir;sd");
    _wputenv(L"WSECSV_EMPTY=;sd");
    _wputenv(L"WSECSV_SLASH=sd\\");

    Run8("found","target.dat","SECSV",40,0, 0, 7, 0, 13, "sd\\target.dat", "73645c7461726765", 1, 0);
    Run8("foundexact","target.dat","SECSV",14,0, 0, 7, 0, 13, "sd\\target.dat", "73645c7461726765", 1, 0);
    Run8("foundshort","target.dat","SECSV",12,0, ERANGE, ERANGE, 0, 0, "", "0055555555555555", 1, 0);
    Run8("missing","missing.dat","SECSV",40,0, ENOENT, ENOENT, 0, 0, "", "0055555555555555", 1, 0);
    Run8("missingenv","target.dat","SECSV_NONE",40,0, ENOENT, ENOENT, 0, 0, "", "0055555555555555", 1, 0);
    Run8("emptyfile","","SECSV",40,0, ENOENT, ENOENT, 0, 0, "", "0055555555555555", 1, 0);
    Run8("nullfile",NULL,"SECSV",40,0, EINVAL, EINVAL, 1, 0, "", "0055555555555555", 1, 0);
    Run8("nullresult","target.dat","SECSV",40,1, EINVAL, EINVAL, 1, 40, "", "5555555555555555", 1, 0);
    Run8("zerosize","target.dat","SECSV",ZeroSize,0, EINVAL, EINVAL, 1, 40, "", "5555555555555555", 1, 0);
    Run8("direct","localhit.dat","SECSV",40,0, 0, 7, 0, 15, "E:\\localhit.dat", "453a5c6c6f63616c", 0, 1);
    Run8("directshort","localhit.dat","SECSV",10,0, ERANGE, ERANGE, 0, 0, "", "0055555555555555", 0, 0);
    Run8("multi","target.dat","SECSV_MULTI",40,0, 0, 7, 0, 13, "sd\\target.dat", "73645c7461726765", 1, 0);
    Run8("emptyfirst","target.dat","SECSV_EMPTY",40,0, 0, 7, 0, 13, "sd\\target.dat", "73645c7461726765", 1, 0);
    Run8("slash","target.dat","SECSV_SLASH",40,0, 0, 7, 0, 13, "sd\\target.dat", "73645c7461726765", 1, 0);

    RunW("found",L"target.dat",L"WSECSV",40,0, 0, 7, 0, 13, "sd\\target.dat", "73645c7461726765", 1, 0);
    RunW("foundexact",L"target.dat",L"WSECSV",14,0, 0, 7, 0, 13, "sd\\target.dat", "73645c7461726765", 1, 0);
    RunW("foundshort",L"target.dat",L"WSECSV",12,0, ERANGE, ERANGE, 0, 0, "", "0055555555555555", 1, 0);
    RunW("missing",L"missing.dat",L"WSECSV",40,0, ENOENT, ENOENT, 0, 0, "", "0055555555555555", 1, 0);
    RunW("missingenv",L"target.dat",L"WSECSV_NONE",40,0, ENOENT, ENOENT, 0, 0, "", "0055555555555555", 1, 0);
    RunW("emptyfile",L"",L"WSECSV",40,0, ENOENT, ENOENT, 0, 0, "", "0055555555555555", 1, 0);
    RunW("nullfile",NULL,L"WSECSV",40,0, EINVAL, EINVAL, 1, 0, "", "0055555555555555", 1, 0);
    RunW("nullresult",L"target.dat",L"WSECSV",40,1, EINVAL, EINVAL, 1, 40, "", "5555555555555555", 1, 0);
    RunW("zerosize",L"target.dat",L"WSECSV",ZeroSize,0, EINVAL, EINVAL, 1, 40, "", "5555555555555555", 1, 0);
    RunW("direct",L"localhit.dat",L"WSECSV",40,0, 0, 7, 0, 15, "E:\\localhit.dat", "453a5c6c6f63616c", 0, 1);
    RunW("directshort",L"localhit.dat",L"WSECSV",10,0, ERANGE, ERANGE, 0, 0, "", "003a5c0000000000", 0, 0);
    RunW("multi",L"target.dat",L"WSECSV_MULTI",40,0, 0, 7, 0, 13, "sd\\target.dat", "73645c7461726765", 1, 0);
    RunW("emptyfirst",L"target.dat",L"WSECSV_EMPTY",40,0, 0, 7, 0, 13, "sd\\target.dat", "73645c7461726765", 1, 0);
    RunW("slash",L"target.dat",L"WSECSV_SLASH",40,0, 0, 7, 0, 13, "sd\\target.dat", "73645c7461726765", 1, 0);
}
