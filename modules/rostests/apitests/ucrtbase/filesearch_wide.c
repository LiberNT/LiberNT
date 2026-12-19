/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test wide file search enumeration and validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "filesearch_testlib.h"

static void WideName(const wchar_t *Input,char Output[260])
{
    unsigned int i;
    for(i=0;i<259&&Input[i];++i)Output[i]=(char)Input[i];
    Output[i]=0;
}

static void CheckWideFailure(const char *Label,const wchar_t *Pattern,struct _wfinddata32_t *Data,int ExpectedErrno,unsigned ExpectedHandlers)
{
    intptr_t Handle;
    FileSearchReset();
    Handle=_wfindfirst32(Pattern,Data);
    ok(Handle==-1,"%s handle is valid\n",Label);
    ok(errno==ExpectedErrno,"%s errno %d expected %d\n",Label,errno,ExpectedErrno);
    ok((unsigned long)_doserrno==0,"%s doserrno %lu\n",Label,(unsigned long)_doserrno);
    ok(FileSearchHandlerCalls==ExpectedHandlers,"%s handlers %u expected %u\n",Label,FileSearchHandlerCalls,ExpectedHandlers);
}

START_TEST(filesearch_wide)
{
    struct _wfinddata32_t Data;
    intptr_t Handle;
    int Seen[7]={0},Count=0,Result,EndErrno=0;
    char Narrow[260];
    int SetupOk;
    _invalid_parameter_handler OldHandler=_set_thread_local_invalid_parameter_handler(FileSearchInvalidHandler);
    SetupOk=FileSearchSetup();
    ok(SetupOk,"wide fixture setup failed\n");
    if(!SetupOk){FileSearchLeave();_set_thread_local_invalid_parameter_handler(OldHandler);return;}

    CheckWideFailure("null-pattern",NULL,&Data,EINVAL,1);
    CheckWideFailure("null-data",L"fsearch\\*",NULL,EINVAL,1);
    CheckWideFailure("empty-pattern",L"",&Data,ENOENT,0);
    CheckWideFailure("missing",L"fsearch\\missing.zzz",&Data,ENOENT,0);

    FileSearchReset();
    Handle=_wfindfirst32(L"fsearch\\*",&Data);
    ok(Handle!=-1,"wide all first invalid\n");
    ok(errno==7,"wide first errno %d\n",errno);
    ok(FileSearchHandlerCalls==0,"wide first handlers %u\n",FileSearchHandlerCalls);
    if(Handle!=-1)
    {
        for(;;)
        {
            int Index;
            WideName(Data.name,Narrow);Index=FileSearchNameIndex(Narrow);
            ok(Index>=0,"wide unexpected entry\n");
            if(Index>=0){ok(!Seen[Index],"wide duplicate entry\n");Seen[Index]=1;}
            ++Count;
            if(Count>20){ok(0,"wide enumeration did not terminate\n");break;}
            Result=_wfindnext32(Handle,&Data);
            if(Result!=0){EndErrno=errno;break;}
        }
        ok(Result==-1,"wide end result %d\n",Result);
        ok(EndErrno==ENOENT,"wide end errno %d\n",EndErrno);
        ok(Count==7,"wide count %d expected 7\n",Count);
        ok(_findclose(Handle)==0,"wide close failed\n");
    }

    FileSearchReset();
    Handle=_wfindfirst32(L"fsearch\\ALPHA.TXT",&Data);
    ok(Handle!=-1,"wide case handle invalid\n");
    if(Handle!=-1)
    {
        long long ExpectedAccess=FileSearchExpectedAccessTime();
        ok(!wcscmp(Data.name,L"alpha.txt"),"wide case name differs\n");
        ok(Data.attrib==_A_ARCH,"wide alpha attrib %x\n",Data.attrib);
        ok(Data.size==3,"wide alpha size %lu\n",(unsigned long)Data.size);
        ok(Data.time_create==FS_CREATE_TIME,"wide alpha create %ld\n",(long)Data.time_create);
        ok(Data.time_access==ExpectedAccess,"wide alpha access %ld expected %ld\n",(long)Data.time_access,(long)ExpectedAccess);
        ok(Data.time_write==FileSearchExpectedWriteTime(),"wide alpha write %ld\n",(long)Data.time_write);
        FileSearchReset();
        ok(_wfindnext32(Handle,NULL)==-1,"wide null next result\n");
        ok(errno==EINVAL,"wide null next errno %d\n",errno);
        ok(FileSearchHandlerCalls==1,"wide null next handlers %u\n",FileSearchHandlerCalls);
        ok(_findclose(Handle)==0,"wide alpha close failed\n");
    }

    FileSearchReset();
    ok(_wfindnext32(-1,&Data)==-1,"wide bad next result\n");
    ok(errno==EINVAL,"wide bad next errno %d\n",errno);
    ok(FileSearchHandlerCalls==1,"wide bad next handlers %u\n",FileSearchHandlerCalls);
    FileSearchLeave();
    _set_thread_local_invalid_parameter_handler(OldHandler);
}
