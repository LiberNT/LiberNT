/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for CRT structured-exception translator state
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <windows.h>

typedef void (__cdecl *se_translator)(unsigned int, struct _EXCEPTION_POINTERS *);
typedef se_translator (__cdecl *SET_SE_TRANSLATOR)(se_translator);

static SET_SE_TRANSLATOR p_set_se_translator;
static void __cdecl TranslatorA(unsigned int Code, struct _EXCEPTION_POINTERS *Info){(void)Code;(void)Info;}
static void __cdecl TranslatorB(unsigned int Code, struct _EXCEPTION_POINTERS *Info){(void)Code;(void)Info;}

static unsigned long DosError(void){unsigned long v=0;_get_doserrno(&v);return v;}
static void ResetState(void){errno=7;_set_doserrno(7);}

typedef struct _THREAD_RESULT{se_translator First;se_translator Second;int Error;unsigned long DosError;} THREAD_RESULT;
static DWORD WINAPI ThreadProc(LPVOID Parameter)
{
 THREAD_RESULT *r=Parameter;ResetState();r->First=p_set_se_translator(TranslatorB);r->Second=p_set_se_translator(NULL);r->Error=errno;r->DosError=DosError();return 0;
}

START_TEST(runtime_se_translator)
{
 HMODULE Ucrt=GetModuleHandleA(TEST_DLL_NAME);se_translator old;THREAD_RESULT r={0};HANDLE thread;DWORD wait;
 p_set_se_translator=(SET_SE_TRANSLATOR)GetProcAddress(Ucrt,"_set_se_translator");
 ok(p_set_se_translator!=NULL,"_set_se_translator export missing\n");if(!p_set_se_translator)return;
 ResetState();old=p_set_se_translator(TranslatorA);
 ok(old==NULL,"initial translator %p is not NULL\n",(void*)old);
 ok(errno==7&&DosError()==7,"set A changed errno/doserrno to %d/%lu\n",errno,DosError());
 ResetState();old=p_set_se_translator(TranslatorB);
 ok(old==TranslatorA,"set B: expected A %p, got %p\n",(void*)TranslatorA,(void*)old);
 ok(errno==7&&DosError()==7,"set B changed errno/doserrno to %d/%lu\n",errno,DosError());
 ResetState();old=p_set_se_translator(NULL);
 ok(old==TranslatorB,"set NULL: expected B %p, got %p\n",(void*)TranslatorB,(void*)old);
 ok(errno==7&&DosError()==7,"set NULL changed errno/doserrno to %d/%lu\n",errno,DosError());
 old=p_set_se_translator(TranslatorA);ok(old==NULL,"restore A: expected NULL, got %p\n",(void*)old);
 thread=CreateThread(NULL,0,ThreadProc,&r,0,NULL);ok(thread!=NULL,"thread creation failed\n");
 if(thread){wait=WaitForSingleObject(thread,5000);ok(wait==WAIT_OBJECT_0,"thread wait %lu\n",wait);CloseHandle(thread);}
 ok(r.First==NULL,"thread initial translator %p is not NULL\n",(void*)r.First);
 ok(r.Second==TranslatorB,"thread clear: expected B %p, got %p\n",(void*)TranslatorB,(void*)r.Second);
 ok(r.Error==7,"thread errno %d\n",r.Error);ok(r.DosError==7,"thread doserrno %lu\n",r.DosError);
 ResetState();old=p_set_se_translator(NULL);
 ok(old==TranslatorA,"main after thread: expected A %p, got %p\n",(void*)TranslatorA,(void*)old);
 ok(errno==7&&DosError()==7,"main after thread changed errno/doserrno to %d/%lu\n",errno,DosError());
}
