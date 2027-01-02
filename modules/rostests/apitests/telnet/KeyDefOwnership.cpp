/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Copy/assignment ownership tests for the telnet TKeyDef class
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include <apitest.h>

#include <stdio.h>
#include <string.h>
#include <new>

/*
 * The production class implementation is compiled into this binary. Its
 * allocations go through the global operator new/delete, which this binary
 * replaces with a counting implementation that zero-fills freed blocks:
 * a use-after-free read then deterministically observes zeros instead of
 * the previous content.
 *
 * The definitions must precede every other inclusion so no inline code in
 * headers binds the stock operators instead.
 */

static int OpNewCalls;
static int OpDeleteCalls;
static int OpNewArrayCalls;
static int OpDeleteArrayCalls;

struct AllocHeader
{
    size_t Size;
    unsigned int Kind;
};

#define KIND_SCALAR 0x11aa22bb
#define KIND_ARRAY  0x33cc44dd

static void *AllocateCounted(size_t size, unsigned int kind)
{
    AllocHeader *header = (AllocHeader *)malloc(sizeof(AllocHeader) + size);
    if (header == NULL)
        return NULL;
    header->Size = size;
    header->Kind = kind;
    return header + 1;
}

static void ReleaseCounted(void *mem, unsigned int expect)
{
    AllocHeader *header;
    if (mem == NULL)
        return;
    header = ((AllocHeader *)mem) - 1;
    if (header->Kind != expect)
        fprintf(stderr, "harness: kind mismatch in release\n");
    memset(header + 1, 0, header->Size);
    free(header);
}

void *operator new(size_t size)
{
    OpNewCalls++;
    return AllocateCounted(size, KIND_SCALAR);
}

void *operator new[](size_t size)
{
    OpNewArrayCalls++;
    return AllocateCounted(size, KIND_ARRAY);
}

void operator delete(void *mem) noexcept
{
    if (mem != NULL)
        OpDeleteCalls++;
    ReleaseCounted(mem, KIND_SCALAR);
}

void operator delete[](void *mem) noexcept
{
    if (mem != NULL)
        OpDeleteArrayCalls++;
    ReleaseCounted(mem, KIND_ARRAY);
}

void operator delete(void *mem, size_t) noexcept
{
    if (mem != NULL)
        OpDeleteCalls++;
    ReleaseCounted(mem, KIND_SCALAR);
}

void operator delete[](void *mem, size_t) noexcept
{
    if (mem != NULL)
        OpDeleteArrayCalls++;
    ReleaseCounted(mem, KIND_ARRAY);
}

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#define _INC_WINDOWS

#include "tkeydef.h"

/* the production source's precomp.h content is not needed for this class */
#define _TELNET_PCH_

#include "tkeydef.cpp"

static void ResetCounts(int *newScalar, int *newArray, int *delScalar, int *delArray)
{
    *newScalar = OpNewCalls;
    *newArray = OpNewArrayCalls;
    *delScalar = OpDeleteCalls;
    *delArray = OpDeleteArrayCalls;
}

static int Balanced(int newScalar, int newArray, int delScalar, int delArray)
{
    return OpNewCalls - newScalar == OpDeleteCalls - delScalar &&
           OpNewArrayCalls - newArray == OpDeleteArrayCalls - delArray;
}

static int IsStringKey(TKeyDef &key)
{
    /*
     * The class discriminates the union through the first byte: a string
     * key definition is never empty, an op key definition always has a
     * zero sendstr byte.
     */
    const char *str = key.GetszKey();
    if (str == NULL)
        return -1;
    return key.GetKeyDef().op->sendstr != 0;
}

/*
 * Self-assignment must be a no-op: the string key keeps its exact content.
 * Before the fix the operator deleted the very allocation it then copied
 * from; with the zero-filling harness the string content is destroyed and
 * the key degrades into a zero-filled op-shaped key deterministically.
 */
static void TestSelfAssignment(void)
{
    int ns, na, ds, da;
    int stringKey;
    const char *content;
    int contentOk;

    ResetCounts(&ns, &na, &ds, &da);
    {
        TKeyDef key((char *)"keydef-content", 3, 7);
        TKeyDef &self = key;

        key = self;

        stringKey = IsStringKey(key);
        content = key.GetszKey();
        contentOk = content != NULL && strcmp(content, "keydef-content") == 0;
    }

    ok(stringKey == 1,
       "self-assignment must preserve the string key kind, got %d\n", stringKey);
    ok(contentOk,
       "self-assignment must preserve the exact string content\n");
    ok(Balanced(ns, na, ds, da),
       "allocation balance across self-assignment: new %d/%d delete %d/%d\n",
       OpNewCalls - ns, OpNewArrayCalls - na, OpDeleteCalls - ds, OpDeleteArrayCalls - da);
}

/*
 * Ordinary copy assignment between two distinct objects must deep-copy the
 * string: same content, different storage, no sharing.
 */
static void TestCrossAssignment(void)
{
    int ns, na, ds, da;
    int contentOk;
    int independent;
    int stringKey;

    ResetCounts(&ns, &na, &ds, &da);
    {
        TKeyDef source((char *)"source-text", 1, 2);
        TKeyDef target((char *)"target-text", 3, 4);

        target = source;

        stringKey = IsStringKey(target);
        contentOk = target.GetszKey() != NULL &&
                    strcmp(target.GetszKey(), "source-text") == 0;
        independent = target.GetszKey() != source.GetszKey();
    }

    ok(stringKey == 1, "cross assignment must keep the string kind, got %d\n", stringKey);
    ok(contentOk, "cross assignment must copy the exact content\n");
    ok(independent, "cross assignment must deep-copy the storage\n");
    ok(Balanced(ns, na, ds, da),
       "allocation balance across cross assignment: new %d/%d delete %d/%d\n",
       OpNewCalls - ns, OpNewArrayCalls - na, OpDeleteCalls - ds, OpDeleteArrayCalls - da);
}

/*
 * Assigning an empty key definition must release the previous string
 * allocation instead of overwriting the pointer. Before the fix the else
 * branch leaked the existing buffer.
 */
static void TestEmptyAssignment(void)
{
    int ns, na, ds, da;

    ResetCounts(&ns, &na, &ds, &da);
    {
        TKeyDef key((char *)"to-be-cleared", 1, 2);
        TKeyDef empty;

        key = empty;
    }

    ok(Balanced(ns, na, ds, da),
       "allocation balance across empty assignment: new %d/%d delete %d/%d\n",
       OpNewCalls - ns, OpNewArrayCalls - na, OpDeleteCalls - ds, OpDeleteArrayCalls - da);
}

/*
 * Op-shaped keys survive assignment with their operation intact; included
 * as the behavior-preservation control for the union discrimination.
 */
static void TestOpAssignment(void)
{
    int ns, na, ds, da;
    int opOk;

    ResetCounts(&ns, &na, &ds, &da);
    {
        optype op;
        op.sendstr = 0;
        op.the_op = TN_SCROLLBACK;

        TKeyDef source(op, 5, 6);
        TKeyDef target((char *)"displaced", 1, 2);

        target = source;

        opOk = target.GetKeyDef().op != NULL &&
               target.GetKeyDef().op->sendstr == 0 &&
               target.GetKeyDef().op->the_op == TN_SCROLLBACK;
    }

    ok(opOk, "op assignment must preserve the operation\n");
    ok(Balanced(ns, na, ds, da),
       "allocation balance across op assignment: new %d/%d delete %d/%d\n",
       OpNewCalls - ns, OpNewArrayCalls - na, OpDeleteCalls - ds, OpDeleteArrayCalls - da);
}

/*
 * Directly assigning an operation to a key that holds a string must
 * release the string allocation instead of overwriting the pointer.
 */
static void TestDirectOpAssignment(void)
{
    int ns, na, ds, da;
    int opOk;

    ResetCounts(&ns, &na, &ds, &da);
    {
        optype op;
        op.sendstr = 0;
        op.the_op = TN_SCROLLBACK;

        TKeyDef key((char *)"displaced-string", 1, 2);

        key = op;

        opOk = key.GetKeyDef().op != NULL &&
               key.GetKeyDef().op->sendstr == 0 &&
               key.GetKeyDef().op->the_op == TN_SCROLLBACK;
    }

    ok(opOk, "direct op assignment must preserve the operation\n");
    ok(Balanced(ns, na, ds, da),
       "allocation balance across direct op assignment: new %d/%d delete %d/%d\n",
       OpNewCalls - ns, OpNewArrayCalls - na, OpDeleteCalls - ds, OpDeleteArrayCalls - da);
}

START_TEST(KeyDefOwnership)
{
    TestSelfAssignment();
    TestCrossAssignment();
    TestEmptyAssignment();
    TestOpAssignment();
    TestDirectOpAssignment();
}
