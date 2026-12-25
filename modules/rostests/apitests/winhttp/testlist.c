
#define STANDALONE
#include <apitest.h>

extern void func_AutologonPolicy(void);
extern void func_ConnectionHeaders(void);
extern void func_GzipChunkedReuse(void);
extern void func_HeaderGrowth(void);
extern void func_LongHeader(void);
extern void func_ProxyScriptHost(void);
extern void func_Renegotiation(void);
extern void func_SecureFailure(void);
extern void func_TimeFromSystemTime(void);
extern void func_WinHttpOpen(void);

const struct test winetest_testlist[] =
{
    { "AutologonPolicy", func_AutologonPolicy },
    { "ConnectionHeaders", func_ConnectionHeaders },
    { "GzipChunkedReuse", func_GzipChunkedReuse },
    { "HeaderGrowth", func_HeaderGrowth },
    { "LongHeader", func_LongHeader },
    { "ProxyScriptHost", func_ProxyScriptHost },
    { "Renegotiation", func_Renegotiation },
    { "SecureFailure", func_SecureFailure },
    { "TimeFromSystemTime", func_TimeFromSystemTime },
    { "WinHttpOpen", func_WinHttpOpen },

    { 0, 0 }
};
