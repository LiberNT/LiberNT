/*
 * PROJECT:     LiberNT Service Control Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Security descriptors of the manager and of the services
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "services.h"
#include "handles.h"

#include <sddl.h>
#include <pseh/pseh2.h>

#define NDEBUG
#include <debug.h>

#define SETTABLE_PARTS (OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | \
                        DACL_SECURITY_INFORMATION | SACL_SECURITY_INFORMATION)

/* These have no effect here: the control bits of the new descriptor decide */
#define IGNORED_PARTS (PROTECTED_DACL_SECURITY_INFORMATION | UNPROTECTED_DACL_SECURITY_INFORMATION | \
                       PROTECTED_SACL_SECURITY_INFORMATION | UNPROTECTED_SACL_SECURITY_INFORMATION)

static const WCHAR DefaultManagerDescriptor[] =
    L"O:SYG:SY"
    L"D:(A;;CC;;;AU)(A;;CCLCRPRC;;;IU)(A;;CCLCRPRC;;;SU)(A;;CCLCRPWPRC;;;SY)(A;;KA;;;BA)(A;;CC;;;AC)"
    L"S:(AU;FA;KA;;;WD)(AU;OIIOFA;GA;;;WD)";

/* The manager's Security key is a subkey of this one, as a service's is of the service's key */
static const WCHAR ManagerKeyName[] = L"SYSTEM\\CurrentControlSet\\Control\\ServiceGroupOrder";

static SRWLOCK ManagerLock = SRWLOCK_INIT;
static PSECURITY_DESCRIPTOR ManagerDescriptor;

/* A descriptor in use is self-relative and in the process heap, as RtlSetSecurityObject wants it */
static DWORD
CopyDescriptor(
    _In_ PSECURITY_DESCRIPTOR Source,
    _Out_ PSECURITY_DESCRIPTOR *Copy)
{
    ULONG Length = RtlLengthSecurityDescriptor(Source);

    *Copy = RtlAllocateHeap(RtlGetProcessHeap(), 0, Length);
    if (*Copy == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;
    RtlCopyMemory(*Copy, Source, Length);
    return ERROR_SUCCESS;
}

static PSECURITY_DESCRIPTOR
ReadStoredManagerDescriptor(VOID)
{
    PSECURITY_DESCRIPTOR Stored = NULL;
    DWORD Type, Size = 0, Error;
    PSID Owner = NULL;
    BOOLEAN Defaulted;
    HKEY Key;

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\ServiceGroupOrder\\Security",
                          0, KEY_QUERY_VALUE, &Key);
    if (Error != ERROR_SUCCESS)
        return NULL;
    Error = RegQueryValueExW(Key, L"Security", NULL, &Type, NULL, &Size);
    if (Error == ERROR_SUCCESS && Type == REG_BINARY && Size >= sizeof(SECURITY_DESCRIPTOR_RELATIVE))
    {
        Stored = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size);
        if (Stored != NULL)
        {
            Error = RegQueryValueExW(Key, L"Security", NULL, &Type, (PBYTE)Stored, &Size);
            if (Error != ERROR_SUCCESS || Type != REG_BINARY ||
                !RtlValidRelativeSecurityDescriptor(Stored, Size, 0) ||
                !NT_SUCCESS(RtlGetOwnerSecurityDescriptor(Stored, &Owner, &Defaulted)) || Owner == NULL)
            {
                DPRINT1("The stored security descriptor of the manager is damaged, the default one is used\n");
                RtlFreeHeap(RtlGetProcessHeap(), 0, Stored);
                Stored = NULL;
            }
        }
    }
    RegCloseKey(Key);
    return Stored;
}

DWORD
ScmLoadManagerDescriptor(VOID)
{
    PSECURITY_DESCRIPTOR Default;
    DWORD Error;

    ASSERT(ManagerDescriptor == NULL);

    ManagerDescriptor = ReadStoredManagerDescriptor();
    if (ManagerDescriptor != NULL)
        return ERROR_SUCCESS;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(DefaultManagerDescriptor, SDDL_REVISION_1, &Default, NULL))
        return GetLastError();
    Error = CopyDescriptor(Default, &ManagerDescriptor);
    LocalFree(Default);
    return Error;
}

DWORD
ScmCopyManagerDescriptor(
    _Out_ PSECURITY_DESCRIPTOR *Descriptor)
{
    DWORD Error;

    AcquireSRWLockShared(&ManagerLock);
    ASSERT(ManagerDescriptor != NULL);
    Error = CopyDescriptor(ManagerDescriptor, Descriptor);
    ReleaseSRWLockShared(&ManagerLock);
    return Error;
}

/* Finds the object of a handle of either kind; the service of a manager's handle is NULL */
static DWORD
ReferToObject(
    _In_ SC_RPC_HANDLE Handle,
    _Out_ PACCESS_MASK Granted,
    _Out_ PSERVICE *Service)
{
    DWORD Error = ERROR_INVALID_HANDLE;

    *Granted = 0;
    *Service = NULL;
    _SEH2_TRY
    {
        if (Handle != NULL && ((PMANAGER_HANDLE)Handle)->Handle.Tag == MANAGER_TAG)
        {
            *Granted = ((PMANAGER_HANDLE)Handle)->Handle.DesiredAccess;
            Error = ERROR_SUCCESS;
        }
        else if (Handle != NULL && ((PSERVICE_HANDLE)Handle)->Handle.Tag == SERVICE_TAG &&
                 ((PSERVICE_HANDLE)Handle)->ServiceEntry != NULL)
        {
            *Granted = ((PSERVICE_HANDLE)Handle)->Handle.DesiredAccess;
            *Service = ((PSERVICE_HANDLE)Handle)->ServiceEntry;
            Error = ERROR_SUCCESS;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Error = ERROR_INVALID_HANDLE;
    }
    _SEH2_END;
    return Error;
}

static DWORD
OpenClientToken(
    _Out_ PHANDLE Token)
{
    DWORD Error = ERROR_SUCCESS;

    *Token = NULL;
    if (RpcImpersonateClient(NULL) != RPC_S_OK)
        return ERROR_ACCESS_DENIED;
    if (!OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, Token))
        Error = GetLastError();
    /* An impersonating worker never goes back to the RPC thread pool */
    if (RpcRevertToSelf() != RPC_S_OK && !RevertToSelf())
        RtlRaiseStatus(STATUS_CANNOT_IMPERSONATE);
    return Error;
}

/* Function 4 */
DWORD
WINAPI
RQueryServiceObjectSecurity(
    SC_RPC_HANDLE hService,
    SECURITY_INFORMATION dwSecurityInformation,
    LPBYTE lpSecurityDescriptor,
    DWORD cbBufSize,
    LPBOUNDED_DWORD_256K pcbBytesNeeded)
{
    ACCESS_MASK Granted, Wanted = 0;
    ULONG Needed = 0;
    PSERVICE Service;
    NTSTATUS Status;
    DWORD Error;

    Error = ReferToObject(hService, &Granted, &Service);
    if (Error != ERROR_SUCCESS)
        return Error;

    if (dwSecurityInformation & (OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION))
        Wanted |= READ_CONTROL;
    if (dwSecurityInformation & SACL_SECURITY_INFORMATION)
        Wanted |= ACCESS_SYSTEM_SECURITY;
    if (!RtlAreAllAccessesGranted(Granted, Wanted))
        return ERROR_ACCESS_DENIED;

    if (Service != NULL)
        ScmLockDatabaseShared();
    else
        AcquireSRWLockShared(&ManagerLock);
    Status = RtlQuerySecurityObject(Service != NULL ? Service->pSecurityDescriptor : ManagerDescriptor,
                                    dwSecurityInformation, (PSECURITY_DESCRIPTOR)lpSecurityDescriptor,
                                    cbBufSize, &Needed);
    if (Service != NULL)
        ScmUnlockDatabase();
    else
        ReleaseSRWLockShared(&ManagerLock);

    if (NT_SUCCESS(Status) || Status == STATUS_BUFFER_TOO_SMALL)
        *pcbBytesNeeded = Needed;
    if (NT_SUCCESS(Status))
        return ERROR_SUCCESS;
    if (Status == STATUS_BUFFER_TOO_SMALL)
        return ERROR_INSUFFICIENT_BUFFER;
    if (Status == STATUS_BAD_DESCRIPTOR_FORMAT)
        return ERROR_GEN_FAILURE;
    return RtlNtStatusToDosError(Status);
}

/*
 * The caller holds the exclusive lock of the object. The change is made on a
 * copy, which replaces the descriptor only once it is in the registry.
 */
static DWORD
ReplaceDescriptor(
    _Inout_ PSECURITY_DESCRIPTOR *Current,
    _In_ SECURITY_INFORMATION Parts,
    _In_ PSECURITY_DESCRIPTOR Change,
    _In_ PGENERIC_MAPPING Mapping,
    _In_ HANDLE Token,
    _In_ HKEY Key)
{
    PSECURITY_DESCRIPTOR Changed, Previous;
    NTSTATUS Status;
    DWORD Error;

    ASSERT(*Current != NULL);

    Error = CopyDescriptor(*Current, &Changed);
    if (Error != ERROR_SUCCESS)
        return Error;
    Status = RtlSetSecurityObject(Parts, Change, &Changed, Mapping, Token);
    Error = NT_SUCCESS(Status) ? ScmWriteSecurityDescriptor(Key, Changed) : RtlNtStatusToDosError(Status);
    if (Error != ERROR_SUCCESS)
    {
        RtlFreeHeap(RtlGetProcessHeap(), 0, Changed);
        return Error;
    }

    ASSERT(RtlValidSecurityDescriptor(Changed));
    Previous = *Current;
    *Current = Changed;
    RtlFreeHeap(RtlGetProcessHeap(), 0, Previous);
    RegFlushKey(Key);
    return ERROR_SUCCESS;
}

static DWORD
SetServiceDescriptor(
    _In_ PSERVICE Service,
    _In_ SECURITY_INFORMATION Parts,
    _In_ PSECURITY_DESCRIPTOR Change,
    _In_ HANDLE Token)
{
    HKEY Key = NULL;
    DWORD Error;

    ScmLockDatabaseExclusive();
    if (Service->bDeleted)
        Error = ERROR_SERVICE_MARKED_FOR_DELETE;
    else
        Error = ScmOpenServiceKey(Service->lpServiceName, READ_CONTROL | KEY_CREATE_SUB_KEY | KEY_SET_VALUE, &Key);
    if (Error == ERROR_SUCCESS)
    {
        Error = ReplaceDescriptor(&Service->pSecurityDescriptor, Parts, Change, &ScmServiceMapping, Token, Key);
        RegCloseKey(Key);
    }
    ScmUnlockDatabase();
    return Error;
}

static DWORD
SetManagerDescriptor(
    _In_ SECURITY_INFORMATION Parts,
    _In_ PSECURITY_DESCRIPTOR Change,
    _In_ HANDLE Token)
{
    DWORD Error;
    HKEY Key;

    AcquireSRWLockExclusive(&ManagerLock);
    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, ManagerKeyName, 0, NULL, 0,
                            KEY_CREATE_SUB_KEY | KEY_SET_VALUE, NULL, &Key, NULL);
    if (Error == ERROR_SUCCESS)
    {
        Error = ReplaceDescriptor(&ManagerDescriptor, Parts, Change, &ScmManagerMapping, Token, Key);
        RegCloseKey(Key);
    }
    ReleaseSRWLockExclusive(&ManagerLock);
    return Error;
}

/* Function 5 */
DWORD
WINAPI
RSetServiceObjectSecurity(
    SC_RPC_HANDLE hService,
    DWORD dwSecurityInformation,
    LPBYTE lpSecurityDescriptor,
    DWORD dwSecurityDescriptorSize)
{
    PSECURITY_DESCRIPTOR Change = (PSECURITY_DESCRIPTOR)lpSecurityDescriptor;
    ACCESS_MASK Granted, Wanted = 0;
    PSID Owner = NULL, Group = NULL;
    PSERVICE Service;
    BOOLEAN Defaulted;
    HANDLE Token;
    DWORD Error;

    Error = ReferToObject(hService, &Granted, &Service);
    if (Error != ERROR_SUCCESS)
        return Error;

    dwSecurityInformation &= ~IGNORED_PARTS;
    if ((dwSecurityInformation & ~SETTABLE_PARTS) ||
        !RtlValidRelativeSecurityDescriptor(Change, dwSecurityDescriptorSize, 0) ||
        !NT_SUCCESS(RtlGetOwnerSecurityDescriptor(Change, &Owner, &Defaulted)) ||
        !NT_SUCCESS(RtlGetGroupSecurityDescriptor(Change, &Group, &Defaulted)))
    {
        return ERROR_INVALID_PARAMETER;
    }
    if (((dwSecurityInformation & OWNER_SECURITY_INFORMATION) && Owner == NULL) ||
        ((dwSecurityInformation & GROUP_SECURITY_INFORMATION) && Group == NULL))
    {
        return ERROR_INVALID_PARAMETER;
    }
    if (dwSecurityInformation == 0)
        return ERROR_SUCCESS;

    if (dwSecurityInformation & SACL_SECURITY_INFORMATION)
        Wanted |= ACCESS_SYSTEM_SECURITY;
    if (dwSecurityInformation & DACL_SECURITY_INFORMATION)
        Wanted |= WRITE_DAC;
    if (dwSecurityInformation & (OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION))
        Wanted |= WRITE_OWNER;
    if (!RtlAreAllAccessesGranted(Granted, Wanted))
        return ERROR_ACCESS_DENIED;

    Error = OpenClientToken(&Token);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = Service != NULL ? SetServiceDescriptor(Service, dwSecurityInformation, Change, Token)
                            : SetManagerDescriptor(dwSecurityInformation, Change, Token);
    CloseHandle(Token);
    return Error;
}
