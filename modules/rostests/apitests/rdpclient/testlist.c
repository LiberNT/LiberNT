#define STANDALONE
#include <apitest.h>

extern void func_ClientCertificate(void);
extern void func_ClientChannels(void);
extern void func_ClientCommandLine(void);
extern void func_ClientDefaults(void);
extern void func_ClientDevices(void);
extern void func_ClientDisconnect(void);
extern void func_ClientDriveFile(void);
extern void func_ClientFile(void);
extern void func_ClientH264(void);
extern void func_ClientPublisher(void);
extern void func_ClientSession(void);
extern void func_ClientSignature(void);
extern void func_ClientWarning(void);

const struct test winetest_testlist[] =
{
    { "ClientCertificate", func_ClientCertificate },
    { "ClientChannels", func_ClientChannels },
    { "ClientCommandLine", func_ClientCommandLine },
    { "ClientDefaults", func_ClientDefaults },
    { "ClientDevices", func_ClientDevices },
    { "ClientDisconnect", func_ClientDisconnect },
    { "ClientDriveFile", func_ClientDriveFile },
    { "ClientFile", func_ClientFile },
    { "ClientH264", func_ClientH264 },
    { "ClientPublisher", func_ClientPublisher },
    { "ClientSession", func_ClientSession },
    { "ClientSignature", func_ClientSignature },
    { "ClientWarning", func_ClientWarning },
    { 0, 0 }
};
