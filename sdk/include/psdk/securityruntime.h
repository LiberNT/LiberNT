/*
 * PROJECT:     LiberNT SDK
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Transient object security query definitions
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#ifndef __SECURITY_RUNTIME_H__
#define __SECURITY_RUNTIME_H__

#define OBJPATH_INTEROP_RPC_INTERFACE L"InteropRPC\\Interface"
#define OBJPATH_INTEROP_RPC_SERVER L"InteropRPC\\Server"

typedef enum
{
    TransientObject_Type_Mutex = 0,
    TransientObject_Type_Event,
    TransientObject_Type_Semaphore,
    TransientObject_Type_WaitableTimer,
    TransientObject_Type_JobObject,
    TransientObject_Type_FileMapping,
    TransientObject_Type_NamedPipe,
    TransientObject_Type_MailSlot,
    TransientObject_Type_AlpcPort,
    TransientObject_Type_Rpc,
    TransientObject_Type_Wnf,
    TransientObject_Type_Template,
    TransientObject_Type_Private,
} TransientObject_Type;

#ifdef __cplusplus
extern "C" {
#endif

NTSTATUS WINAPI QueryTransientObjectSecurityDescriptor(TransientObject_Type ObjectType, LPCWSTR pszObjectPath,
                                                       PSECURITY_DESCRIPTOR *ppSecurityDescriptor);
void WINAPI FreeTransientObjectSecurityDescriptor(PSECURITY_DESCRIPTOR pSecurityDescriptor);

#ifdef __cplusplus
}
#endif

#endif /* __SECURITY_RUNTIME_H__ */
