#define STANDALONE
#include <apitest.h>

extern void func_accepthandle(void);
extern void func_AfdCreatePacket(void);
extern void func_bind(void);
extern void func_connect(void);
extern void func_connectdata(void);
extern void func_context(void);
extern void func_poll(void);
extern void func_receive(void);
extern void func_send(void);
extern void func_socketevents(void);
extern void func_gracefulclose(void);
extern void func_udpdelivery(void);
extern void func_windowsize(void);
extern void func_tcpbuffers(void);

const struct test winetest_testlist[] =
{
    { "accepthandle", func_accepthandle },
    { "AfdCreatePacket", func_AfdCreatePacket },
    { "bind", func_bind },
    { "connect", func_connect },
    { "connectdata", func_connectdata },
    { "context", func_context },
    { "poll", func_poll },
    { "receive", func_receive },
    { "send", func_send },
    { "socketevents", func_socketevents },
    { "gracefulclose", func_gracefulclose },
    { "udpdelivery", func_udpdelivery },
    { "windowsize", func_windowsize },
    { "tcpbuffers", func_tcpbuffers },
    { 0, 0 }
};
