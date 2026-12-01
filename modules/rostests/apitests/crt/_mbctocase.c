#include <apitest.h>
#include <locale.h>
typedef unsigned int (CDECL *PFN_CASE)(unsigned int);
typedef unsigned int (CDECL *PFN_CASE_L)(unsigned int,void*);
typedef char *(CDECL *PFN_SETLOCALE)(int,const char*);
typedef void *(CDECL *PFN_CREATE_LOCALE)(int,const char*);
static PFN_CASE lo,up;static PFN_CASE_L lol,upl;static PFN_SETLOCALE sl;static PFN_CREATE_LOCALE cl;
static void tc(int u,const char*n,unsigned c,void*l,int p,unsigned er){unsigned r;int e;*_errno()=0;r=p?(u?up(c):lo(c)):(u?upl(c,l):lol(c,l));e=*_errno();ok(r==er,"%s ret=%x expected=%x\n",n,r,er);ok(e==0,"%s errno=%d\n",n,e);}
START_TEST(_mbctocase){HMODULE m=LoadLibraryA(TEST_DLL_NAME);void*j,*x;lo=(PFN_CASE)GetProcAddress(m,"_mbctolower");lol=(PFN_CASE_L)GetProcAddress(m,"_mbctolower_l");up=(PFN_CASE)GetProcAddress(m,"_mbctoupper");upl=(PFN_CASE_L)GetProcAddress(m,"_mbctoupper_l");sl=(PFN_SETLOCALE)GetProcAddress(m,"setlocale");cl=(PFN_CREATE_LOCALE)GetProcAddress(m,"_create_locale");ok(lo&&lol&&up&&upl&&sl&&cl,"exports missing\n");if(!lo||!lol||!up||!upl||!sl||!cl)return;
tc(0,"cA",0x41,NULL,0,0x61);tc(0,"ca",0x61,NULL,0,0x61);tc(1,"uA",0x41,NULL,0,0x41);tc(1,"ua",0x61,NULL,0,0x41);tc(0,"cC0",0xc0,NULL,0,0xe0);tc(1,"uE0",0xe0,NULL,0,0xc0);
ok(sl(LC_CTYPE,"Japanese_Japan.932")!=NULL,"setlocale failed\n");j=cl(LC_CTYPE,"Japanese_Japan.932");x=cl(LC_CTYPE,"C");ok(j&&x,"locale missing\n");if(!j||!x)return;
tc(0,"jj-upfw",0x8260,j,0,0x8281);tc(1,"ju-lowfw",0x8281,j,0,0x8260);tc(0,"jj-lowfw",0x8281,j,0,0x8281);tc(1,"ju-upfw",0x8260,j,0,0x8260);tc(0,"jj-8278",0x8278,j,0,0x8299);tc(1,"ju-8278",0x8278,j,0,0x8278);tc(0,"jj-space",0x82a0,j,0,0x82a0);tc(0,"jj-bad",0x8220,j,0,0x8220);tc(0,"jj-zero",0x8200,j,0,0x8200);tc(0,"jj-41xx",0x4182,j,0,0x4182);tc(0,"jj-big",0x123456,j,0,0x123456);
tc(0,"jc-upfw",0x8260,x,0,0x8260);tc(1,"jc-lowfw",0x8281,x,0,0x8281);tc(0,"jn-upfw",0x8260,NULL,0,0x8260);tc(1,"jn-lowfw",0x8281,NULL,0,0x8281);tc(0,"jp-upfw",0x8260,NULL,1,0x8260);tc(1,"jp-lowfw",0x8281,NULL,1,0x8281);tc(0,"jj-A",0x41,j,0,0x61);tc(1,"ju-a",0x61,j,0,0x41);
}
