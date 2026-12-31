#define STANDALONE
#include <apitest.h>

extern void func_ActiveComputerName(void);
extern void func_ApiPortLabel(void);
extern void func_DisconnectedSession(void);
extern void func_LogonEnds(void);
extern void func_LsmService(void);
extern void func_NewSessionAdapter(void);
extern void func_RegistryValue(void);
extern void func_SessionToken(void);
extern void func_StartSession(void);
extern void func_UserTokenHeld(void);

const struct test winetest_testlist[] =
{
    { "ActiveComputerName", func_ActiveComputerName },
    { "ApiPortLabel", func_ApiPortLabel },
    { "DisconnectedSession", func_DisconnectedSession },
    { "LogonEnds", func_LogonEnds },
    { "LsmService", func_LsmService },
    { "NewSessionAdapter", func_NewSessionAdapter },
    { "RegistryValue", func_RegistryValue },
    { "SessionToken", func_SessionToken },
    { "StartSession", func_StartSession },
    { "UserTokenHeld", func_UserTokenHeld },
    { 0, 0 }
};
