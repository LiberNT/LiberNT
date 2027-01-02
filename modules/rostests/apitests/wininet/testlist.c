
#define STANDALONE
#include <apitest.h>

extern void func_FtpListing(void);
extern void func_HeadCache(void);
extern void func_InternetOpen(void);
extern void func_KeepAliveQuery(void);

extern void func_MiscExports(void);
extern void func_PasswordDialog(void);
extern void func_ProxyTunnel(void);
extern void func_QueryNumber(void);
extern void func_RequestFragment(void);
extern void func_StatusCodeSize(void);
extern void func_UrlCacheMutex(void);
extern void func_UrlCacheSyncTime(void);
extern void func_UrlScheme(void);
const struct test winetest_testlist[] =
{
    { "FtpListing", func_FtpListing },
    { "HeadCache", func_HeadCache },
    { "InternetOpen", func_InternetOpen },
    { "KeepAliveQuery", func_KeepAliveQuery },

    { "MiscExports", func_MiscExports },
    { "PasswordDialog", func_PasswordDialog },
    { "ProxyTunnel", func_ProxyTunnel },
    { "QueryNumber", func_QueryNumber },
    { "RequestFragment", func_RequestFragment },
    { "StatusCodeSize", func_StatusCodeSize },
    { "UrlCacheMutex", func_UrlCacheMutex },
    { "UrlCacheSyncTime", func_UrlCacheSyncTime },
    { "UrlScheme", func_UrlScheme },
    { 0, 0 }
};
