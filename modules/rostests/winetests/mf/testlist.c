#define STANDALONE
#include <wine/test.h>

extern void func_mf(void);
#ifdef __LIBERNT__
extern void func_session_errors(void);
#endif
extern void func_topology(void);
extern void func_transform(void);

const struct test winetest_testlist[] =
{
    { "mf", func_mf },
#ifdef __LIBERNT__
    { "session_errors", func_session_errors },
#endif
    { "topology", func_topology },
    { "transform", func_transform },
    { 0, 0 }
};
