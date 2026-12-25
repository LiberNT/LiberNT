# Ordinal-to-name map taken from the export tables of Windows 11 build 26300
# clbcatq.dll (System32 x64 and SysWOW64 x86 are identical; read-only dump,
# evidence/drivers-host and evidence/host-dumps dumps of 2026-12-23).
# Only DllCanUnloadNow/DllGetClassObject/DllRegisterServer/DllUnregisterServer
# are implemented; the remaining entries are documented-as-stub, their
# prototypes are not published in any SDK.

1 stub ActivatorUpdateForIsRouterChanges
2 stub CoRegCleanup
3 stub DeleteAllActivatorsForClsid
4 stub DowngradeAPL
5 stub GetGlobalBabyJITEnabled
6 stub UpdateFromAppChange
7 stub UpdateFromComponentChange
8 stub CLSIDFromStringByBitness
9 stub CheckMemoryGates
10 stub ComPlusEnablePartitions
11 stub ComPlusEnableRemoteAccess
12 stub ComPlusMigrate
13 stub ComPlusPartitionsEnabled
14 stub ComPlusRemoteAccessEnabled
15 stub CreateComponentLibraryEx
16 stdcall DllCanUnloadNow()
17 stdcall DllGetClassObject(ptr ptr ptr)
18 stdcall DllRegisterServer()
19 stdcall DllUnregisterServer()
20 stub GetCatalogObject
21 stub GetCatalogObject2
22 stub GetComputerObject
23 stub GetSimpleTableDispenser
24 stub InprocServer32FromString
25 stub OpenComponentLibraryEx
26 stub OpenComponentLibraryOnMemEx
27 stub OpenComponentLibraryOnStreamEx
28 stub ServerGetApplicationType
29 stub SetSetupOpen
30 stub SetSetupSave
31 stub SetupOpen
32 stub SetupSave
