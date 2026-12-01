#include <apitest.h>
#include <locale.h>
typedef size_t (CDECL *PFN_CNT)(const unsigned char *, size_t);
typedef size_t (CDECL *PFN_CNT_L)(const unsigned char *, size_t, void *);
typedef char *(CDECL *PFN_SETLOCALE)(int, const char *);
typedef void *(CDECL *PFN_CREATE_LOCALE)(int, const char *);
static PFN_CNT nb,nbc;static PFN_CNT_L nbl,nbcl;static PFN_SETLOCALE sl;static PFN_CREATE_LOCALE cl;
static void tc(int cc,const char*n,const unsigned char*s,size_t z,void*l,int p,size_t er,int ee){size_t r;int e;*_errno()=0;r=p?(cc?nbc(s,z):nb(s,z)):(cc?nbcl(s,z,l):nbl(s,z,l));e=*_errno();ok(r==er,"%s r=%Iu expected=%Iu\n",n,r,er);ok(e==ee,"%s errno=%d expected=%d\n",n,e,ee);}
START_TEST(_mbsntcnt){HMODULE m=LoadLibraryA(TEST_DLL_NAME);void*j,*c;static const unsigned char a[]="abc";static const unsigned char t[]={0x82,0xa0,0x82,0xa1,0};static const unsigned char o[]={0x82,0};static const unsigned char bt[]={0x82,0x20,0x41,0};static const unsigned char le[]={0x41,0x82,0};
nb=(PFN_CNT)GetProcAddress(m,"_mbsnbcnt");nbl=(PFN_CNT_L)GetProcAddress(m,"_mbsnbcnt_l");nbc=(PFN_CNT)GetProcAddress(m,"_mbsnccnt");nbcl=(PFN_CNT_L)GetProcAddress(m,"_mbsnccnt_l");sl=(PFN_SETLOCALE)GetProcAddress(m,"setlocale");cl=(PFN_CREATE_LOCALE)GetProcAddress(m,"_create_locale");ok(nb&&nbl&&nbc&&nbcl&&sl&&cl,"exports missing\n");if(!nb||!nbl||!nbc||!nbcl||!sl||!cl)return;
tc(0,"null-nb0",NULL,0,NULL,0,0,0);tc(0,"null-nb1",NULL,1,NULL,0,0,EINVAL);tc(1,"null-nc0",NULL,0,NULL,0,0,0);tc(1,"null-nc1",NULL,1,NULL,0,0,EINVAL);
tc(0,"a-nb0",a,0,NULL,0,0,0);tc(0,"a-nb1",a,1,NULL,0,1,0);tc(0,"a-nb3",a,3,NULL,0,3,0);tc(0,"a-nb9",a,9,NULL,0,3,0);tc(1,"a-nc0",a,0,NULL,0,0,0);tc(1,"a-nc1",a,1,NULL,0,1,0);tc(1,"a-nc3",a,3,NULL,0,3,0);tc(1,"a-nc9",a,9,NULL,0,3,0);
ok(sl(LC_CTYPE,"Japanese_Japan.932")!=NULL,"setlocale failed\n");j=cl(LC_CTYPE,"Japanese_Japan.932");c=cl(LC_CTYPE,"C");ok(j&&c,"locale missing\n");if(!j||!c)return;
tc(0,"jj-nb1",t,1,j,0,2,0);tc(0,"jj-nb2",t,2,j,0,4,0);tc(0,"jj-nb3",t,3,j,0,4,0);tc(1,"jj-nc1",t,1,j,0,0,0);tc(1,"jj-nc2",t,2,j,0,1,0);tc(1,"jj-nc3",t,3,j,0,1,0);tc(1,"jj-nc4",t,4,j,0,2,0);tc(1,"jj-nc9",t,9,j,0,2,0);
tc(0,"jc-nb1",t,1,c,0,1,0);tc(1,"jc-nc1",t,1,c,0,1,0);tc(0,"jn-nb1",t,1,NULL,0,1,0);tc(1,"jn-nc1",t,1,NULL,0,1,0);tc(0,"jp-nb1",t,1,NULL,1,1,0);tc(1,"jp-nc1",t,1,NULL,1,1,0);
tc(0,"jj-orph-nb1",o,1,j,0,0,0);tc(1,"jj-orph-nc1",o,1,j,0,0,0);tc(1,"jj-orph-nc2",o,2,j,0,0,0);tc(0,"jj-bt-nb1",bt,1,j,0,2,0);tc(1,"jj-bt-nc2",bt,2,j,0,1,0);tc(1,"jj-bt-nc3",bt,3,j,0,2,0);tc(0,"jj-le-nb2",le,2,j,0,1,0);tc(1,"jj-le-nc2",le,2,j,0,1,0);tc(1,"jj-le-nc3",le,3,j,0,1,0);
}
