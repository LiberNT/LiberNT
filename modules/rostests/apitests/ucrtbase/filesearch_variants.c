/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test file search size and time representation variants
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "filesearch_testlib.h"

static void CheckCommon(const char *Label,unsigned Attrib,long long Size,long long Create,long long Access,long long Write)
{
    long long ExpectedAccess=FileSearchExpectedAccessTime();
    ok(Attrib==_A_ARCH,"%s attrib %x\n",Label,Attrib);
    ok(Size==3,"%s size %lld\n",Label,Size);
    ok(Create==FS_CREATE_TIME,"%s create %lld\n",Label,Create);
    ok(Access==ExpectedAccess,"%s access %lld expected %lld\n",Label,Access,ExpectedAccess);
    ok(Write==FS_WRITE_FAT,"%s write %lld\n",Label,Write);
}

START_TEST(filesearch_variants)
{
    struct _finddata32_t F32;
    struct _finddata32i64_t F32I64;
    struct _finddata64i32_t F64I32;
    struct __finddata64_t F64;
    intptr_t Handle;
    int Count,Result;
    char Narrow[260];
    _invalid_parameter_handler OldHandler=_set_thread_local_invalid_parameter_handler(FileSearchInvalidHandler);
    ok(FileSearchSetup(),"variant fixture setup failed\n");

#define CHECK_FIRST(Func,Data,Label,SizeExpr) do{ \
    FileSearchReset();Handle=Func("fsearch\\alpha.txt",&Data); \
    ok(Handle!=-1,Label " handle invalid\n"); \
    ok(errno==7,Label " errno %d\n",errno); \
    ok(FileSearchHandlerCalls==0,Label " handlers %u\n",FileSearchHandlerCalls); \
    if(Handle!=-1){ \
      ok(!strcmp(Data.name,"alpha.txt"),Label " name differs\n"); \
      CheckCommon(Label,Data.attrib,(long long)(SizeExpr),(long long)Data.time_create,(long long)Data.time_access,(long long)Data.time_write); \
      ok(_findclose(Handle)==0,Label " close failed\n"); \
    }}while(0)
    CHECK_FIRST(_findfirst32,F32,"time32",F32.size);
    CHECK_FIRST(_findfirst32i64,F32I64,"time32-size64",F32I64.size);
    CHECK_FIRST(_findfirst64i32,F64I32,"time64-size32",F64I32.size);
    CHECK_FIRST(_findfirst64,F64,"time64-size64",F64.size);
#undef CHECK_FIRST

    FileSearchReset();Handle=_findfirst32(NULL,&F32);ok(Handle==-1&&errno==EINVAL&&FileSearchHandlerCalls==1,"time32 null pattern failed\n");
    FileSearchReset();Handle=_findfirst32i64(NULL,&F32I64);ok(Handle==-1&&errno==EINVAL&&FileSearchHandlerCalls==1,"time32-size64 null pattern failed\n");
    FileSearchReset();Handle=_findfirst64i32(NULL,&F64I32);ok(Handle==-1&&errno==EINVAL&&FileSearchHandlerCalls==1,"time64-size32 null pattern failed\n");
    FileSearchReset();Handle=_findfirst64(NULL,&F64);ok(Handle==-1&&errno==EINVAL&&FileSearchHandlerCalls==1,"time64-size64 null pattern failed\n");

    FileSearchReset();Handle=_findfirst64("fsearch\\*.txt",&F64);
    ok(Handle!=-1,"variant enumeration handle invalid\n");Count=0;
    if(Handle!=-1)
    {
        do{
            unsigned int i;for(i=0;i<259&&F64.name[i];++i)Narrow[i]=F64.name[i];Narrow[i]=0;
            ok(FileSearchNameIndex(Narrow)>=0,"variant unexpected entry\n");++Count;Result=_findnext64(Handle,&F64);
        }while(Result==0);
        ok(Count==3,"variant txt count %d expected 3\n",Count);
        ok(Result==-1&&errno==ENOENT,"variant end result/errno failed\n");
        ok(_findclose(Handle)==0,"variant enumeration close failed\n");
    }
    _set_thread_local_invalid_parameter_handler(OldHandler);
}
