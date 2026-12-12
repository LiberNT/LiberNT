#define STANDALONE
#include <apitest.h>

extern void func_DnsQuery(void);
extern void func_HostsFile(void);
extern void func_HostsFileNoService(void);
extern void func_ResolverCore(void);

const struct test winetest_testlist[] =
{
    { "DnsQuery", func_DnsQuery },
    { "HostsFile", func_HostsFile },
    { "HostsFileNoService", func_HostsFileNoService },
    { "ResolverCore", func_ResolverCore },
    { 0, 0 }
};
