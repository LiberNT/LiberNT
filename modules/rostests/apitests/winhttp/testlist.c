
#define STANDALONE
#include <apitest.h>

extern void func_AuthChallenge(void);
extern void func_AuthenticatedConnection(void);
extern void func_AutologonPolicy(void);
extern void func_CertificateErrors(void);
extern void func_ConnectionHeaders(void);
extern void func_ConnectionPolicy(void);
extern void func_FailedResponse(void);
extern void func_GzipChunkedReuse(void);
extern void func_HeaderGrowth(void);
extern void func_Headers(void);
extern void func_LongHeader(void);
extern void func_ProxyScriptHost(void);
extern void func_RawHeaders(void);
extern void func_ReadData(void);
extern void func_RedirectPath(void);
extern void func_Renegotiation(void);
extern void func_SecureFailure(void);
extern void func_TimeFromSystemTime(void);
extern void func_WinHttpOpen(void);

const struct test winetest_testlist[] =
{
    { "AuthChallenge", func_AuthChallenge },
    { "AuthenticatedConnection", func_AuthenticatedConnection },
    { "AutologonPolicy", func_AutologonPolicy },
    { "CertificateErrors", func_CertificateErrors },
    { "ConnectionHeaders", func_ConnectionHeaders },
    { "ConnectionPolicy", func_ConnectionPolicy },
    { "FailedResponse", func_FailedResponse },
    { "GzipChunkedReuse", func_GzipChunkedReuse },
    { "HeaderGrowth", func_HeaderGrowth },
    { "Headers", func_Headers },
    { "LongHeader", func_LongHeader },
    { "ProxyScriptHost", func_ProxyScriptHost },
    { "RawHeaders", func_RawHeaders },
    { "ReadData", func_ReadData },
    { "RedirectPath", func_RedirectPath },
    { "Renegotiation", func_Renegotiation },
    { "SecureFailure", func_SecureFailure },
    { "TimeFromSystemTime", func_TimeFromSystemTime },
    { "WinHttpOpen", func_WinHttpOpen },

    { 0, 0 }
};
