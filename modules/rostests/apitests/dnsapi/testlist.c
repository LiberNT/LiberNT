#define STANDALONE
#include <apitest.h>

extern void func_AddressName(void);
extern void func_CacheMiss(void);
extern void func_DnsQuery(void);
extern void func_DnsQueryTwoAdapters(void);
extern void func_HostsFile(void);
extern void func_QueryName(void);
extern void func_RecordNames(void);
extern void func_ResolverCore(void);
extern void func_ServerOrder(void);
extern void func_ReverseLoopback(void);

const struct test winetest_testlist[] =
{
    { "AddressName", func_AddressName },
    { "CacheMiss", func_CacheMiss },
    { "DnsQuery", func_DnsQuery },
    { "DnsQueryTwoAdapters", func_DnsQueryTwoAdapters },
    { "HostsFile", func_HostsFile },
    { "QueryName", func_QueryName },
    { "RecordNames", func_RecordNames },
    { "ResolverCore", func_ResolverCore },
    { "ServerOrder", func_ServerOrder },
    { "ReverseLoopback", func_ReverseLoopback },
    { 0, 0 }
};
