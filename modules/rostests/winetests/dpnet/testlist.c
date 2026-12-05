/* Automatically generated file; DO NOT EDIT!! */

#define STANDALONE
#include <wine/test.h>

extern void func_address(void);
extern void func_client(void);
extern void func_server(void);
extern void func_thread(void);

const struct test winetest_testlist[] =
{
    { "address", func_address },
    { "client", func_client },
    { "server", func_server },
    { "thread", func_thread },
    { 0, 0 }
};
