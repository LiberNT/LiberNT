/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     ACPI 6.6 definition blocks and control method values
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

typedef struct _AML_NODE AML_NODE;
typedef struct _AML_VALUE AML_VALUE;
typedef struct _AML_CONTEXT AML_CONTEXT;

typedef enum
{
    AmlEmpty, AmlInteger, AmlString, AmlBuffer, AmlPackage, AmlReference,
    AmlScope, AmlDevice, AmlProcessor, AmlThermal, AmlPower, AmlMethod,
    AmlRegion, AmlField, AmlMutex, AmlEvent, AmlPending
} AML_KIND;

typedef enum
{
    AmlNoError, AmlInvalidArgType, AmlFatal
} AML_ERROR;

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
    };
};

struct _AML_NODE
{
    AML_NODE *Parent, *Next, *Child, *Last;
    char Name[4];
    AML_VALUE Value;
    uint64_t Address;
    uint32_t Flags, PowerUsers;
    uint8_t Space, Absent;
    struct _AML_CONNECTION *Connection;
    void *Binding;
};

struct _AML_CONTEXT
{
    void *Heap;
    void *(*Allocate)(void *, size_t);
    int (*Access)(AML_NODE *, uint64_t, unsigned, int, uint64_t *);
    int (*Gpio)(AML_NODE *, const uint8_t *, unsigned, unsigned, unsigned, int, uint64_t *);
    int (*Notify)(AML_CONTEXT *, AML_NODE *, uint64_t);
    int (*StackAvailable)(void);
    AML_NODE *Root;
    const uint8_t *Fault;
    AML_ERROR Error;
    uint32_t Budget;
    unsigned Depth;
};

AML_NODE *AmlChild(AML_NODE *Scope, const char *Name);
AML_NODE *AmlPath(AML_NODE *Scope, const char *Path, size_t Length);
size_t AmlFormatPath(const AML_NODE *Node, char *Buffer, size_t Size);
size_t AmlFormatReference(const AML_VALUE *Value, char *Buffer, size_t Size);
int AmlLoad(AML_CONTEXT *Context, const uint8_t *Code, size_t Length);
int AmlEvaluate(AML_CONTEXT *Context, AML_NODE *Node, const AML_VALUE *Args, unsigned Count, AML_VALUE *Result);
