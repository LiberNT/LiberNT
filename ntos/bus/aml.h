/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ACPI 6.6 definition blocks and control method values
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

typedef struct _AML_NODE AML_NODE;
typedef struct _AML_VALUE AML_VALUE;
typedef struct _AML_CONTEXT AML_CONTEXT;
typedef struct _AML_TABLE AML_TABLE;

typedef enum
{
    AmlEmpty, AmlInteger, AmlString, AmlBuffer, AmlPackage, AmlReference,
    AmlScope, AmlDevice, AmlProcessor, AmlThermal, AmlPower, AmlMethod,
    AmlRegion, AmlField, AmlMutex, AmlEvent, AmlPending, AmlAlias, AmlIndirect, AmlDdb
} AML_KIND;

typedef enum
{
    AmlNoError, AmlInvalidArgType, AmlFatal, AmlInvalidObjectType, AmlInvalidOpcode, AmlUnsupported,
    AmlCancelled, AmlRemoving, AmlMissing, AmlInvalidTable, AmlBusy, AmlNoMemory, AmlInvalidTargetType,
    AmlNamespaceStopped, AmlInvalidSuperName, AmlInvalidParameter, AmlInvalidMutexLevel, AmlMutexNotOwned, AmlBadSignature, AmlBadPath
} AML_ERROR;

typedef enum
{
    AmlWaitFailed, AmlWaitGranted, AmlWaitTimedOut
} AML_WAIT_RESULT;

typedef struct _AML_TABLES
{
    void *(*Allocate)(size_t);
    void (*Free)(void *);
    const uint8_t *(*Find)(unsigned, size_t *);
    int (*Read)(uint64_t, uint8_t *, uint32_t);
    int (*CanUnload)(AML_CONTEXT *);
    int (*Write)(const uint8_t *, uint64_t, unsigned);
    const uint8_t *(*Replace)(const uint8_t *, size_t *);
    void (*Changed)(AML_TABLE *, int);
    AML_TABLE *Active, *Retired;
    struct _AML_SAVED *Saved;
    uint64_t Sequence;
    size_t Bytes;
} AML_TABLES;

struct _AML_VALUE
{
    AML_KIND Kind;
    uint32_t Size;
    union
    {
        uint64_t Number;
        uint8_t *Bytes;
        AML_VALUE *Items;
        AML_NODE *Object;
        struct _AML_PATH *Path;
        struct _AML_TARGET *Target;
    };
};

struct _AML_NODE
{
    AML_NODE *Parent, *Next, *Child, *Last;
    char Name[4];
    AML_VALUE Value;
    uint64_t Address;
    uint32_t Flags, PowerUsers;
    uint8_t Space, Absent, Attribute, AccessLength, PowerTransition, Registered, Linked;
    uint32_t Pins;
    struct _AML_CONNECTION *Connection;
    struct _AML_SELECTOR *Selector;
    void *Binding;
    AML_CONTEXT *Owner;
    AML_TABLE *Table;
};

struct _AML_FRAME;

struct _AML_CONTEXT
{
    void *Heap;
    void *(*Allocate)(void *, size_t);
    void (*Rewind)(void *, void *);
    int (*Temporary)(void *, const void *);
    int (*Access)(AML_NODE *, uint64_t, unsigned, int, uint64_t *);
    int (*Gpio)(AML_NODE *, const uint8_t *, unsigned, unsigned, unsigned, int, uint64_t *);
    int (*Serial)(AML_CONTEXT *, AML_NODE *, const uint8_t *, unsigned, const uint8_t *, unsigned, uint8_t *, unsigned);
    int (*Notify)(AML_CONTEXT *, AML_NODE *, uint64_t);
    int (*Interface)(const AML_VALUE *, int);
    int (*Available)(const AML_NODE *, unsigned);
    void (*Debug)(AML_CONTEXT *, const AML_VALUE *);
    const uint8_t *(*Exception)(struct _AML_FRAME *, const uint8_t *, const uint8_t *);
    void (*BreakPoint)(void);
    int (*Fatal)(uint8_t, uint32_t, uint64_t);
    int (*Transfer)(AML_CONTEXT *, AML_NODE *, int, uint8_t *, unsigned);
    int (*Complete)(AML_CONTEXT *, AML_NODE *);
    void (*Detach)(AML_CONTEXT *, AML_NODE *);
    AML_WAIT_RESULT (*Wait)(AML_CONTEXT *, AML_NODE *, unsigned);
    AML_CONTEXT *(*Wake)(AML_NODE *);
    unsigned (*RegionLock)(const AML_NODE *);
    AML_WAIT_RESULT (*FirmwareLock)(AML_CONTEXT *, int, unsigned);
    uint64_t (*Timer)(void);
    void (*Stall)(unsigned);
    void *Invocation;
    void *EventDevice;
    int (*StackAvailable)(void);
    int (*RunBlock)(int (*)(void *), void *);
    AML_NODE *Root, *Connected;
    AML_TABLES *Tables;
    AML_TABLE *Loading;
    struct _AML_CONTEXT *Origin;
    AML_TABLE *Keeper;
    AML_TABLE *Table;
    struct _AML_FRAME *Frame;
    struct _AML_LOCK *Locks;
    const uint8_t *Fault;
    AML_ERROR Error;
    uint32_t Budget;
    uint32_t Allowance;
    uint32_t Escapes;
    unsigned Depth;
    unsigned SerialLevel;
};

AML_NODE *AmlChild(AML_NODE *Scope, const char *Name);
AML_NODE *AmlPath(AML_NODE *Scope, const char *Path, size_t Length);
AML_NODE *AmlResourceSource(AML_NODE *Scope, const uint8_t *Source, unsigned Size);
size_t AmlFormatPath(const AML_NODE *Node, char *Buffer, size_t Size);
size_t AmlFormatReference(const AML_VALUE *Value, char *Buffer, size_t Size);
int AmlPortBlocked(uint64_t Port);
int AmlLoad(AML_CONTEXT *Context, const uint8_t *Code, size_t Length);
int AmlInitializeDevices(AML_CONTEXT *Context);
int AmlRegisterSpace(AML_CONTEXT *Context, AML_NODE *Scope, unsigned Space, int Available);
int AmlTableBound(const AML_TABLE *Table);
int AmlNodeRetired(const AML_NODE *Node);
void AmlReclaimTables(AML_TABLES *Tables);
void AmlFreeValues(AML_TABLES *Tables);
int AmlEvaluate(AML_CONTEXT *Context, AML_NODE *Node, const AML_VALUE *Args, unsigned Count, AML_VALUE *Result);
int AmlEvaluateRequest(AML_CONTEXT *Context, AML_NODE *Node, const AML_VALUE *Args, unsigned Count, AML_VALUE *Result);
