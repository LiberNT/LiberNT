#define STANDALONE
#include <wine/test.h>

extern void func_ConnectSession(void);
extern void func_EnumerateProcessesA(void);
extern void func_QuerySession(void);
extern void func_Qwinsta(void);
extern void func_QwinstaCounter(void);
extern void func_RemoteRecord(void);
extern void func_SessionInformation(void);
extern void func_TermSrvReady(void);

const struct test winetest_testlist[] =
{
    { "ConnectSession", func_ConnectSession },
    { "EnumerateProcessesA", func_EnumerateProcessesA },
    { "QuerySession", func_QuerySession },
    { "Qwinsta", func_Qwinsta },
    { "QwinstaCounter", func_QwinstaCounter },
    { "RemoteRecord", func_RemoteRecord },
    { "SessionInformation", func_SessionInformation },
    { "TermSrvReady", func_TermSrvReady },
    { 0, 0 }
};
