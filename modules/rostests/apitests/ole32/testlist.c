
#define STANDALONE
#include <wine/test.h>

extern void func_globaloptions(void);
extern void func_initializespy(void);
extern void func_localserver(void);
extern void func_nosurrogate(void);
extern void func_revokeforeign(void);
extern void func_serverexit(void);
extern void func_storagestat(void);
extern void func_uninitquit(void);

extern void func_CancelObject(void);
extern void func_CoMisc(void);
extern void func_CoWaitForMultipleObjects(void);
const struct test winetest_testlist[] =
{
    { "globaloptions", func_globaloptions },
    { "initializespy", func_initializespy },
    { "localserver", func_localserver },
    { "nosurrogate", func_nosurrogate },
    { "revokeforeign", func_revokeforeign },
    { "serverexit", func_serverexit },
    { "storagestat", func_storagestat },
    { "uninitquit", func_uninitquit },

    { "CancelObject", func_CancelObject },
    { "CoMisc", func_CoMisc },
    { "CoWaitForMultipleObjects", func_CoWaitForMultipleObjects },
    { 0, 0 }
};
