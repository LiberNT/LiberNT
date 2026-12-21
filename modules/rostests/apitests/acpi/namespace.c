/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Evaluate ACPI methods and resource templates with the NTOS AML interpreter
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <apitest.h>
#include "aml.h"

static void *
Allocate(void *Heap, size_t Size)
{
    return HeapAlloc(Heap, 0, Size);
}

static void
TestMethod(AML_CONTEXT *Context)
{
    /* Method (SUM0, 2) { Return (Add (Arg0, Arg1)) } */
    static const uint8_t Method[] = {0x14, 11, 'S','U','M','0', 2, 0xa4, 0x72, 0x68, 0x69, 0};
    AML_VALUE Args[2] = { {AmlInteger, 0, {0xffffffff}}, {AmlInteger, 0, {1}} };
    AML_VALUE Result = {0};
    AML_NODE *Node;

    ok(AmlLoad(Context, Method, sizeof(Method)), "Method definition failed\n");
    Node = AmlPath(Context->Root, "SUM0", 4);
    ok(Node != NULL, "Method missing\n");
    ok(!AmlEvaluate(Context, Node, Args, 1, &Result), "Accepted a missing argument\n");
    ok(AmlEvaluate(Context, Node, Args, 2, &Result), "Method call failed\n");
    ok(Result.Kind == AmlInteger && Result.Number == 0x100000000ULL, "Truncated result\n");
    Args[1].Number = 0;
    ok(AmlEvaluate(Context, Node, Args, 2, &Result) && Result.Number == 0xffffffff, "Stale argument\n");
}

static void
TestLocalBuffer(AML_CONTEXT *Context)
{
    static const uint8_t Method[] = {
        0x14,25,'M','A','S','K',1,
        0x70,0x68,0x60,0x70,0,0x88,0x60,0,0,
        0x70,0x60,0x5b,0x31,0xa4,0x82,0x99,0x60,0,0
    };
    uint8_t Bytes[] = {1, 4};
    AML_VALUE Arg = {AmlBuffer, sizeof(Bytes), {.Bytes = Bytes}}, Value = {0};
    AML_NODE *Node;

    ok(AmlLoad(Context, Method, sizeof(Method)), "Cannot load MASK\n");
    Node = AmlChild(Context->Root, "MASK");
    ok(Node != NULL, "Missing MASK\n");
    ok(AmlEvaluate(Context, Node, &Arg, 1, &Value), "MASK execution failed\n");
    ok(Value.Kind == AmlInteger && Value.Number == 11, "Unexpected bit position\n");
    ok(Bytes[0] == 1 && Bytes[1] == 4, "Local write changed the method argument\n");
}

static void
TestResources(AML_CONTEXT *Context)
{
    /* Name (RBUF, ResourceTemplate () { Memory32Fixed (...) }), returned by _CRS. */
    static const uint8_t Table[] = {
        8, 'R','B','U','F', 0x11, 17, 0x0a, 14,
        0x86, 9, 0, 1, 0, 0, 0, 0x80, 0, 0x10, 0, 0, 0x79, 0,
        0x14, 11, '_','C','R','S', 0, 0xa4, 'R','B','U','F'
    };
    AML_VALUE Value = {0};
    AML_NODE *Method;

    ok(AmlLoad(Context, Table, sizeof(Table)), "Resource definition failed\n");
    Method = AmlPath(Context->Root, "_CRS", 4);
    ok(Method != NULL, "Missing _CRS\n");
    ok(AmlEvaluate(Context, Method, NULL, 0, &Value), "Cannot evaluate _CRS\n");
    ok(Value.Kind == AmlBuffer && Value.Size == 14, "Unexpected template size or type\n");
    if (Value.Kind == AmlBuffer && Value.Size == 14)
        ok(!memcmp(Value.Bytes, Table + 9, 14), "Resource bytes changed\n");
    ok(AmlPath(Context->Root, "_PRS", 4) == NULL, "Unexpected _PRS\n");
}

static void
TestFirmwareObjects(AML_CONTEXT *Context)
{
    static const uint8_t Table[] = {
        8,'_','P','R','T',0x12,12,1,0x12,9,4,0,1,'L','N','K','0',0,
        0x5b,0x82,5,'L','N','K','0',
        0x14,43,'B','I','T','S',1,
        8,'B','U','F','0',0x11,6,0x0a,3,0xff,0,0xcc,
        0x5b,0x13,'B','U','F','0',0x0a,5,0x0a,14,'D','A','T','0',
        0x70,0x68,'D','A','T','0',0xa4,'B','U','F','0'
    };
    AML_VALUE Arg = {AmlInteger, 0, {0x1234}}, Result = {0};
    AML_NODE *Link, *Method;

    ok(AmlLoad(Context, Table, sizeof(Table)), "Cannot load forward reference\n");
    Link = AmlChild(Context->Root, "LNK0");
    ok(Link && Link->Value.Kind == AmlDevice, "Missing interrupt link\n");
    ok(AmlEvaluate(Context, AmlChild(Context->Root, "_PRT"), NULL, 0, &Result), "Cannot evaluate _PRT\n");
    ok(Result.Kind == AmlPackage && Result.Size == 1 && Result.Items[0].Kind == AmlPackage &&
       Result.Items[0].Size == 4 && Result.Items[0].Items[2].Kind == AmlReference &&
       Result.Items[0].Items[2].Object == Link, "Incorrect interrupt source\n");

    Method = AmlChild(Context->Root, "BITS");
    ok(AmlEvaluate(Context, Method, &Arg, 1, &Result), "Cannot set buffer field\n");
    ok(Result.Kind == AmlBuffer && Result.Size == 3 && Result.Bytes[0] == 0x9f &&
       Result.Bytes[1] == 0x46 && Result.Bytes[2] == 0xca, "Unaligned write damaged resource bits\n");
    ok(!AmlChild(Context->Root, "BUF0") && !AmlChild(Context->Root, "DAT0"), "Private name escaped\n");
}

static void
Run(void (*Test)(AML_CONTEXT *))
{
    AML_CONTEXT Context = {0};
    Context.Heap = HeapCreate(0, 0, 0);
    ok(Context.Heap != NULL, "Heap creation failed\n");
    if (Context.Heap)
    {
        Context.Allocate = Allocate;
        Test(&Context);
        HeapDestroy(Context.Heap);
    }
}

START_TEST(AmlMethods)
{
    Run(TestMethod);
    Run(TestLocalBuffer);
}

START_TEST(AmlResources)
{
    Run(TestResources);
    Run(TestFirmwareObjects);
}

const struct test winetest_testlist[] =
{
    { "AmlMethods", func_AmlMethods },
    { "AmlResources", func_AmlResources },
    { 0, 0 }
};
