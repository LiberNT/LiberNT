
#define STANDALONE
#include <wine/test.h>

extern void func_globaloptions(void);
extern void func_initializespy(void);
extern void func_localserver(void);
extern void func_RevokeDuringRegister(void);
extern void func_revokeforeign(void);
extern void func_storagestat(void);
extern void func_uninitquit(void);

extern void func_CancelObject(void);
extern void func_CategoryDescription(void);
extern void func_ClassLoadError(void);
extern void func_ClassServerPath(void);
extern void func_CoMisc(void);
extern void func_CoWaitForMultipleObjects(void);
extern void func_ElevationMoniker(void);
extern void func_FreeThreadedIdentity(void);
extern void func_FreeThreadedProxy(void);
extern void func_BitmapMarshal(void);
extern void func_GlobalInterfaceTable(void);
extern void func_HandleMarshal(void);
extern void func_HStringMarshal(void);
extern void func_NdrStubCall3(void);
extern void func_ProxyExports(void);
extern void func_ProxyThunks(void);
extern void func_ReleaseMarshalData(void);
extern void func_ServerEndpoint(void);
extern void func_ServerLaunch(void);
extern void func_ServerSecurity(void);
extern void func_ServiceActivation(void);
extern void func_SuspendedClass(void);
extern void func_MtaCallTeardown(void);
extern void func_ObjectCollectionMta(void);
const struct test winetest_testlist[] =
{
    { "globaloptions", func_globaloptions },
    { "initializespy", func_initializespy },
    { "localserver", func_localserver },
    { "RevokeDuringRegister", func_RevokeDuringRegister },
    { "revokeforeign", func_revokeforeign },
    { "storagestat", func_storagestat },
    { "uninitquit", func_uninitquit },

    { "CancelObject", func_CancelObject },
    { "CategoryDescription", func_CategoryDescription },
    { "ClassLoadError", func_ClassLoadError },
    { "ClassServerPath", func_ClassServerPath },
    { "CoMisc", func_CoMisc },
    { "CoWaitForMultipleObjects", func_CoWaitForMultipleObjects },
    { "ElevationMoniker", func_ElevationMoniker },
    { "FreeThreadedIdentity", func_FreeThreadedIdentity },
    { "FreeThreadedProxy", func_FreeThreadedProxy },
    { "MtaCallTeardown", func_MtaCallTeardown },
    { "ObjectCollectionMta", func_ObjectCollectionMta },
    { "BitmapMarshal", func_BitmapMarshal },
    { "GlobalInterfaceTable", func_GlobalInterfaceTable },
    { "HandleMarshal", func_HandleMarshal },
    { "HStringMarshal", func_HStringMarshal },
    { "NdrStubCall3", func_NdrStubCall3 },
    { "ProxyExports", func_ProxyExports },
    { "ProxyThunks", func_ProxyThunks },
    { "ReleaseMarshalData", func_ReleaseMarshalData },
    { "ServerEndpoint", func_ServerEndpoint },
    { "ServerLaunch", func_ServerLaunch },
    { "ServerSecurity", func_ServerSecurity },
    { "ServiceActivation", func_ServiceActivation },
    { "SuspendedClass", func_SuspendedClass },
    { 0, 0 }
};
