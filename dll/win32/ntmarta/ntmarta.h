#define WIN32_NO_STATUS
#define WIN32_LEAN_AND_MEAN
#define NTOS_MODE_USER
#include <windows.h>
#include <ndk/cmfuncs.h>
#include <ndk/iofuncs.h>
#include <ndk/obfuncs.h>
#include <ndk/rtlfuncs.h>
#include <aclapi.h>
#include <ntsecapi.h>

#ifndef HAS_FN_PROGRESSW
#define FN_PROGRESSW FN_PROGRESS
#endif
#ifndef HAS_FN_PROGRESSA
#define FN_PROGRESSA FN_PROGRESS
#endif

ULONG DbgPrint(PCCH Format,...);

NTSYSAPI NTSTATUS NTAPI RtlNewSecurityObjectEx(PSECURITY_DESCRIPTOR, PSECURITY_DESCRIPTOR,
    PSECURITY_DESCRIPTOR *, GUID *, BOOLEAN, ULONG, HANDLE, PGENERIC_MAPPING);

extern HINSTANCE hDllInstance;

/* ntmarta.c */
ACCESS_MODE AccpGetAceAccessMode(PACE_HEADER AceHeader);
NTSTATUS AccpQueryFileSecurity(HANDLE Handle, SECURITY_INFORMATION Information,
                               PSECURITY_DESCRIPTOR *Descriptor);

/* filedacl.c */
DWORD AccpProjectFileSecurity(HANDLE Handle, PSECURITY_DESCRIPTOR *Descriptor);
NTSTATUS AccpSetProtectedFileDacl(HANDLE Handle, SECURITY_INFORMATION Information,
                                  PSECURITY_DESCRIPTOR Descriptor);

/* EOF */
