/*++ NDK Version: 0098

Copyright (c) Alex Ionescu.  All rights reserved.

Header Name:

    setypes.h

Abstract:

    Type definitions for the security manager.

Author:

    Alex Ionescu (alexi@tinykrnl.org) - Updated - 27-Feb-2006

--*/

#ifndef _SETYPES_H
#define _SETYPES_H

//
// Dependencies
//
#include <umtypes.h>

//
// Well Known SIDs
//
#define SECURITY_INTERNETSITE_AUTHORITY     {0,0,0,0,0,7}

#ifdef NTOS_MODE_USER
//
// Privilege constants
//
#define SE_MIN_WELL_KNOWN_PRIVILEGE       (2L)
#define SE_CREATE_TOKEN_PRIVILEGE         (2L)
#define SE_ASSIGNPRIMARYTOKEN_PRIVILEGE   (3L)
#define SE_LOCK_MEMORY_PRIVILEGE          (4L)
#define SE_INCREASE_QUOTA_PRIVILEGE       (5L)
#define SE_UNSOLICITED_INPUT_PRIVILEGE    (6L)
#define SE_MACHINE_ACCOUNT_PRIVILEGE      (6L)
#define SE_TCB_PRIVILEGE                  (7L)
#define SE_SECURITY_PRIVILEGE             (8L)
#define SE_TAKE_OWNERSHIP_PRIVILEGE       (9L)
#define SE_LOAD_DRIVER_PRIVILEGE          (10L)
#define SE_SYSTEM_PROFILE_PRIVILEGE       (11L)
#define SE_SYSTEMTIME_PRIVILEGE           (12L)
#define SE_PROF_SINGLE_PROCESS_PRIVILEGE  (13L)
#define SE_INC_BASE_PRIORITY_PRIVILEGE    (14L)
#define SE_CREATE_PAGEFILE_PRIVILEGE      (15L)
#define SE_CREATE_PERMANENT_PRIVILEGE     (16L)
#define SE_BACKUP_PRIVILEGE               (17L)
#define SE_RESTORE_PRIVILEGE              (18L)
#define SE_SHUTDOWN_PRIVILEGE             (19L)
#define SE_DEBUG_PRIVILEGE                (20L)
#define SE_AUDIT_PRIVILEGE                (21L)
#define SE_SYSTEM_ENVIRONMENT_PRIVILEGE   (22L)
#define SE_CHANGE_NOTIFY_PRIVILEGE        (23L)
#define SE_REMOTE_SHUTDOWN_PRIVILEGE      (24L)
#define SE_UNDOCK_PRIVILEGE               (25L)
#define SE_SYNC_AGENT_PRIVILEGE           (26L)
#define SE_ENABLE_DELEGATION_PRIVILEGE    (27L)
#define SE_MANAGE_VOLUME_PRIVILEGE        (28L)
#define SE_IMPERSONATE_PRIVILEGE          (29L)
#define SE_CREATE_GLOBAL_PRIVILEGE        (30L)
#define SE_TRUSTED_CREDMAN_ACCESS_PRIVILEGE (31L)
#define SE_RELABEL_PRIVILEGE              (32L)
#define SE_INC_WORKING_SET_PRIVILEGE      (33L)
#define SE_TIME_ZONE_PRIVILEGE            (34L)
#define SE_CREATE_SYMBOLIC_LINK_PRIVILEGE (35L)
#define SE_DELEGATE_SESSION_USER_IMPERSONATE_PRIVILEGE (36L)
#define SE_MAX_WELL_KNOWN_PRIVILEGE       (SE_DELEGATE_SESSION_USER_IMPERSONATE_PRIVILEGE)

#else

//
// User and Group-related SID Attributes
//
#define SE_GROUP_MANDATORY                                  0x00000001
#define SE_GROUP_ENABLED_BY_DEFAULT                         0x00000002
#define SE_GROUP_ENABLED                                    0x00000004
#define SE_GROUP_OWNER                                      0x00000008
#define SE_GROUP_USE_FOR_DENY_ONLY                          0x00000010
#define SE_GROUP_INTEGRITY                                  0x00000020
#define SE_GROUP_INTEGRITY_ENABLED                          0x00000040
#define SE_GROUP_RESOURCE                                   0x20000000
#define SE_GROUP_LOGON_ID                                   0xC0000000

#define SE_GROUP_VALID_ATTRIBUTES                           \
    (SE_GROUP_MANDATORY                                 |   \
     SE_GROUP_ENABLED_BY_DEFAULT                        |   \
     SE_GROUP_ENABLED                                   |   \
     SE_GROUP_OWNER                                     |   \
     SE_GROUP_USE_FOR_DENY_ONLY                         |   \
     SE_GROUP_LOGON_ID                                  |   \
     SE_GROUP_RESOURCE                                  |   \
     SE_GROUP_INTEGRITY                                 |   \
     SE_GROUP_INTEGRITY_ENABLED)

//
// Privilege token filtering flags
//
#define DISABLE_MAX_PRIVILEGE 0x1
#define SANDBOX_INERT         0x2
#define LUA_TOKEN             0x4
#define WRITE_RESTRICTED      0x8

//
// Proxy Class enumeration
//
typedef enum _PROXY_CLASS
{
    ProxyFull = 0,
    ProxyService,
    ProxyTree,
    ProxyDirectory
} PROXY_CLASS;

//
// Audit and Policy Structures
//
typedef struct _SEP_AUDIT_POLICY
{
    struct
    {
        UCHAR PerUserPolicy[30];
    } AdtTokenPolicy;
    UCHAR PolicySetStatus;
} SEP_AUDIT_POLICY, *PSEP_AUDIT_POLICY;

C_ASSERT(FIELD_OFFSET(SEP_AUDIT_POLICY, PolicySetStatus) == 0x1E);
C_ASSERT(sizeof(SEP_AUDIT_POLICY) == 31);

typedef struct _SEP_TOKEN_PRIVILEGES
{
    ULONG64 Present;
    ULONG64 Enabled;
    ULONG64 EnabledByDefault;
} SEP_TOKEN_PRIVILEGES, *PSEP_TOKEN_PRIVILEGES;

C_ASSERT(sizeof(SEP_TOKEN_PRIVILEGES) == 0x18);

//
// Low Box Numbers and Handles Shared by the Tokens of a Logon Session
//
typedef struct _SEP_LOWBOX_NUMBER_ENTRY
{
    RTL_DYNAMIC_HASH_TABLE_ENTRY HashEntry;
    LONG64 ReferenceCount;
    PVOID PackageSid;
    ULONG LowboxNumber;
    PVOID AtomTable;
} SEP_LOWBOX_NUMBER_ENTRY, *PSEP_LOWBOX_NUMBER_ENTRY;

typedef enum _SEP_CACHED_HANDLES_ENTRY_TYPE
{
    SepCachedHandlesEntryLowbox = 0,
    SepCachedHandlesEntryBnoIsolation = 1
} SEP_CACHED_HANDLES_ENTRY_TYPE;

typedef struct _SEP_CACHED_HANDLES_ENTRY_DESCRIPTOR
{
    SEP_CACHED_HANDLES_ENTRY_TYPE DescriptorType;
    union
    {
        PVOID PackageSid;
        UNICODE_STRING IsolationPrefix;
    };
} SEP_CACHED_HANDLES_ENTRY_DESCRIPTOR, *PSEP_CACHED_HANDLES_ENTRY_DESCRIPTOR;

typedef struct _SEP_CACHED_HANDLES_ENTRY
{
    RTL_DYNAMIC_HASH_TABLE_ENTRY HashEntry;
    LONG64 ReferenceCount;
    SEP_CACHED_HANDLES_ENTRY_DESCRIPTOR EntryDescriptor;
    ULONG HandleCount;
    PVOID *Handles;
} SEP_CACHED_HANDLES_ENTRY, *PSEP_CACHED_HANDLES_ENTRY;

typedef struct _SEP_CACHED_HANDLES_TABLE
{
    EX_PUSH_LOCK Lock;
    PRTL_DYNAMIC_HASH_TABLE HashTable;
} SEP_CACHED_HANDLES_TABLE, *PSEP_CACHED_HANDLES_TABLE;

#ifdef _WIN64
C_ASSERT(FIELD_OFFSET(SEP_LOWBOX_NUMBER_ENTRY, ReferenceCount) == 0x18);
C_ASSERT(FIELD_OFFSET(SEP_LOWBOX_NUMBER_ENTRY, PackageSid) == 0x20);
C_ASSERT(FIELD_OFFSET(SEP_LOWBOX_NUMBER_ENTRY, LowboxNumber) == 0x28);
C_ASSERT(FIELD_OFFSET(SEP_LOWBOX_NUMBER_ENTRY, AtomTable) == 0x30);
C_ASSERT(sizeof(SEP_LOWBOX_NUMBER_ENTRY) == 0x38);
C_ASSERT(FIELD_OFFSET(SEP_CACHED_HANDLES_ENTRY_DESCRIPTOR, IsolationPrefix) == 0x08);
C_ASSERT(FIELD_OFFSET(SEP_CACHED_HANDLES_ENTRY, ReferenceCount) == 0x18);
C_ASSERT(FIELD_OFFSET(SEP_CACHED_HANDLES_ENTRY, EntryDescriptor) == 0x20);
C_ASSERT(FIELD_OFFSET(SEP_CACHED_HANDLES_ENTRY, HandleCount) == 0x38);
C_ASSERT(FIELD_OFFSET(SEP_CACHED_HANDLES_ENTRY, Handles) == 0x40);
C_ASSERT(sizeof(SEP_CACHED_HANDLES_ENTRY) == 0x48);
C_ASSERT(sizeof(SEP_CACHED_HANDLES_TABLE) == 0x10);
#endif

//
// Security Logon Session References
//
typedef struct _SEP_LOGON_SESSION_REFERENCES
{
    struct _SEP_LOGON_SESSION_REFERENCES *Next;
    LUID LogonId;
    LUID BuddyLogonId;
    LONG64 ReferenceCount;
    ULONG Flags;
    PDEVICE_MAP pDeviceMap;
    PVOID Token;
    SEP_CACHED_HANDLES_TABLE CachedHandlesTable;
    LIST_ENTRY TokenList;
} SEP_LOGON_SESSION_REFERENCES, *PSEP_LOGON_SESSION_REFERENCES;

typedef struct _SE_AUDIT_PROCESS_CREATION_INFO
{
    POBJECT_NAME_INFORMATION ImageFileName;
} SE_AUDIT_PROCESS_CREATION_INFO, *PSE_AUDIT_PROCESS_CREATION_INFO;

//
// Token Audit Data
//
typedef struct _SECURITY_TOKEN_AUDIT_DATA
{
    ULONG Length;
    ULONG GrantMask;
    ULONG DenyMask;
} SECURITY_TOKEN_AUDIT_DATA, *PSECURITY_TOKEN_AUDIT_DATA;

//
// Token Proxy Data
//
typedef struct _SECURITY_TOKEN_PROXY_DATA
{
    ULONG Length;
    PROXY_CLASS ProxyClass;
    UNICODE_STRING PathInfo;
    ULONG ContainerMask;
    ULONG ObjectMask;
} SECURITY_TOKEN_PROXY_DATA, *PSECURITY_TOKEN_PROXY_DATA;

//
// Token Security Attributes
//
typedef struct _AUTHZBASEP_SECURITY_ATTRIBUTES_INFORMATION
{
    ULONG SecurityAttributeCount;
    LIST_ENTRY SecurityAttributesList;
    ULONG WorkingSecurityAttributeCount;
    LIST_ENTRY WorkingSecurityAttributesList;
} AUTHZBASEP_SECURITY_ATTRIBUTES_INFORMATION, *PAUTHZBASEP_SECURITY_ATTRIBUTES_INFORMATION;
#ifdef _WIN64
C_ASSERT(FIELD_OFFSET(AUTHZBASEP_SECURITY_ATTRIBUTES_INFORMATION, SecurityAttributeCount) == 0x00);
C_ASSERT(FIELD_OFFSET(AUTHZBASEP_SECURITY_ATTRIBUTES_INFORMATION, SecurityAttributesList) == 0x08);
C_ASSERT(FIELD_OFFSET(AUTHZBASEP_SECURITY_ATTRIBUTES_INFORMATION, WorkingSecurityAttributeCount) == 0x18);
C_ASSERT(FIELD_OFFSET(AUTHZBASEP_SECURITY_ATTRIBUTES_INFORMATION, WorkingSecurityAttributesList) == 0x20);
C_ASSERT(sizeof(AUTHZBASEP_SECURITY_ATTRIBUTES_INFORMATION) == 0x30);
#endif

//
// Token and auxiliary data
//
typedef struct _TOKEN
{
    TOKEN_SOURCE TokenSource;                         /* 0x00 */
    LUID TokenId;                                     /* 0x10 */
    LUID AuthenticationId;                            /* 0x18 */
    LUID ParentTokenId;                               /* 0x20 */
    LARGE_INTEGER ExpirationTime;                     /* 0x28 */
    PERESOURCE TokenLock;                             /* 0x30 */
    SEP_AUDIT_POLICY AuditPolicy;                     /* 0x38 */
    LUID ModifiedId;                                  /* 0x40 */
    ULONG SessionId;                                  /* 0x48 */
    ULONG UserAndGroupCount;                          /* 0x4C */
    ULONG RestrictedSidCount;                         /* 0x50 */
    ULONG VariableLength;                             /* 0x58 */
    ULONG DynamicCharged;                             /* 0x5C */
    ULONG DynamicAvailable;                           /* 0x60 */
    ULONG DefaultOwnerIndex;                          /* 0x64 */
    PSID_AND_ATTRIBUTES UserAndGroups;                /* 0x68 */
    PSID_AND_ATTRIBUTES RestrictedSids;               /* 0x6C */
    PSID PrimaryGroup;                                /* 0x70 */
    SEP_TOKEN_PRIVILEGES Privileges;
    PULONG DynamicPart;                               /* 0x78 */
    PACL DefaultDacl;                                 /* 0x7C */
    TOKEN_TYPE TokenType;                             /* 0x80 */
    SECURITY_IMPERSONATION_LEVEL ImpersonationLevel;  /* 0x84 */
    ULONG TokenFlags;                                 /* 0x88 */
    BOOLEAN TokenInUse;                               /* 0x8C */
    PSEP_LOGON_SESSION_REFERENCES LogonSession;       /* 0x98 */
    LUID OriginatingLogonSession;                     /* 0x9C */
    SID_AND_ATTRIBUTES_HASH SidHash;
    SID_AND_ATTRIBUTES_HASH RestrictedSidHash;
    ULONG IntegrityLevelIndex;
    ULONG MandatoryPolicy;
    PAUTHZBASEP_SECURITY_ATTRIBUTES_INFORMATION pSecurityAttributes;
    PSID Package;
    PSID_AND_ATTRIBUTES Capabilities;
    ULONG CapabilityCount;
    SID_AND_ATTRIBUTES_HASH CapabilitiesHash;
    PSEP_LOWBOX_NUMBER_ENTRY LowboxNumberEntry;
    PSEP_CACHED_HANDLES_ENTRY LowboxHandlesEntry;
    PSEP_CACHED_HANDLES_ENTRY BnoIsolationHandlesEntry;
    ULONG VariablePart;                               /* 0xC0 */
} TOKEN, *PTOKEN;

typedef struct _AUX_ACCESS_DATA
{
    PPRIVILEGE_SET PrivilegesUsed;
    GENERIC_MAPPING GenericMapping;
    ACCESS_MASK AccessesToAudit;
    ACCESS_MASK MaximumAuditMask;
    GUID TransactionId;
    PVOID NewSecurityDescriptor;
    PVOID ExistingSecurityDescriptor;
    PVOID ParentSecurityDescriptor;
    VOID (NTAPI *DerefSecurityDescriptor)(PVOID, PVOID);
    PVOID SDLock;
    ACCESS_REASONS AccessReasons;
    BOOLEAN GenerateStagingEvents;
} AUX_ACCESS_DATA, *PAUX_ACCESS_DATA;

//
// External SRM Data
//
extern PACL NTSYSAPI SePublicDefaultDacl;
extern PACL NTSYSAPI SeSystemDefaultDacl;

#endif
#endif
