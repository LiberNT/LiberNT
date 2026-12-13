#define STANDALONE
#include <apitest.h>

extern void func_accepthandle(void);
extern void func_AfdCreatePacket(void);
extern void func_poll(void);
extern void func_send(void);
extern void func_gracefulclose(void);
extern void func_udpdelivery(void);
extern void func_windowsize(void);

const struct test winetest_testlist[] =
{
    { "accepthandle", func_accepthandle },
    { "AfdCreatePacket", func_AfdCreatePacket },
    { "poll", func_poll },
    { "send", func_send },
    { "gracefulclose", func_gracefulclose },
    { "udpdelivery", func_udpdelivery },
    { "windowsize", func_windowsize },
    { 0, 0 }
};
