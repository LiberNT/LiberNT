#define STANDALONE
#include <apitest.h>

extern void func_AddressName(void);
extern void func_DnsQuery(void);
extern void func_DnsQueryTwoAdapters(void);
extern void func_DnsService(void);
extern void func_HostsFile(void);
extern void func_QueryConfig(void);
extern void func_ResolverCore(void);
extern void func_ReverseLoopback(void);

const struct test winetest_testlist[] =
{
    { "AddressName", func_AddressName },
    { "DnsQuery", func_DnsQuery },
    { "DnsQueryTwoAdapters", func_DnsQueryTwoAdapters },
    { "DnsService", func_DnsService },
    { "HostsFile", func_HostsFile },
    { "QueryConfig", func_QueryConfig },
    { "ResolverCore", func_ResolverCore },
    { "ReverseLoopback", func_ReverseLoopback },
    { 0, 0 }
};
