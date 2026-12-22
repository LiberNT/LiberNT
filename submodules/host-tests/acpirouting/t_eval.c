/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise the NTOS ACPI request and result paths with the kernel test's AML
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "aml.h"
#include "gpio_events_aml.h"
#include <hostcheck.h>
#include <string.h>
#include <psdk/guiddef.h>
#include <psdk/sdkddkver.h>

typedef void VOID, *PVOID;
typedef char CHAR;
typedef const char *PCSTR;
typedef uint8_t BOOLEAN, UCHAR, *PUCHAR;
typedef uint16_t USHORT;
typedef uint32_t ULONG, *PULONG;
typedef uint64_t ULONGLONG, ULONG64;
typedef uintptr_t ULONG_PTR, *PULONG_PTR;
typedef int32_t NTSTATUS;

#define ANYSIZE_ARRAY 1
#define _ANONYMOUS_UNION
#define DUMMYUNIONNAME
#define UNALIGNED
#define __unaligned
#define _Null_terminated_
#define _Field_size_bytes_(n)
#define _Field_size_(n)
#include <ddk/acpiioct.h>
#include <psdk/ntstatus.h>

#define FIELD_OFFSET(t,m) offsetof(t,m)
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define RtlCopyMemory memcpy
#define RtlZeroMemory(p,n) memset(p,0,n)
#define NT_SUCCESS(s) ((s) >= 0)
#define MAXULONG UINT32_MAX
#define MAXUSHORT UINT16_MAX
#define NOTHING ((void)0)
#define min(a,b) ((a) < (b) ? (a) : (b))
#define max(a,b) ((a) > (b) ? (a) : (b))
#define PAGE_SIZE 4096
#define IoGetRemainingStackSize() StackRemaining

unsigned int HostChecks, HostCheckFailures;
static unsigned StackRemaining = PAGE_SIZE;
static AML_CONTEXT Context;
static AML_NODE *Scope;
static uint64_t Heap[8192];
static size_t Used, FailAt, Allocations;

static void *
Allocate(void *Unused, size_t Size)
{
    size_t Start = Used;

    (void)Unused;
    if (++Allocations == FailAt || Size > sizeof(Heap) - Start)
        return NULL;
    Used += (Size + 7) & ~(size_t)7;
    return (uint8_t *)Heap + Start;
}

#include "eval.h"

static NTSTATUS
Evaluate(BOOLEAN Extended, PVOID Input, ULONG In, PVOID Output, ULONG Out, PULONG_PTR Information)
{
    size_t Start = Used;
    NTSTATUS Status;

    *Information = 0;
    Allocations = 0;
    Status = LbpEvaluate(&Context, Scope, Extended, Input, In, Output, Out, Information);
    HOST_CHECK(!Context.Depth);
    Used = Start;
    return Status;
}

static unsigned ConversionChecks;

static NTSTATUS
SendBuffered(PVOID Input, ULONG In, PVOID Output, ULONG Out, PULONG_PTR Information)
{
    ACPI_EVAL_INPUT_BUFFER_EX Buffer;
    NTSTATUS Status;

    if (In > sizeof(Buffer) || Out > sizeof(Buffer))
        return STATUS_INVALID_PARAMETER;
    memcpy(&Buffer, Input, In);
    Status = Evaluate(1, &Buffer, In, &Buffer, Out, Information);
    HOST_CHECK(*Information <= Out);
    if (*Information <= Out)
        memcpy(Output, &Buffer, *Information);
    return Status;
}

#define Send(code,...) SendBuffered(__VA_ARGS__)
#define ok(test,...) do { ++ConversionChecks; HOST_CHECK_MSG(test, "%s", Cases[I].Name); } while (0)
#define skip(test,...) (!(test))
#include "conversions.h"

static void
TestTable(const char *FileName)
{
    uint8_t Table[4096], Sum = 0;
    FILE *File = fopen(FileName, "rb");
    size_t Size, I;

    HOST_CHECK(File != NULL);
    if (!File)
        return;
    Size = fread(Table, 1, sizeof(Table), File);
    HOST_CHECK(!ferror(File) && feof(File));
    fclose(File);
    HOST_CHECK(Size > 36 && !memcmp(Table, "SSDT", 4));
    if (Size <= 36)
        return;
    for (I = 0; I < Size; ++I)
        Sum += Table[I];
    HOST_CHECK(Sum == 0);
    HOST_CHECK(AmlLoad(&Context, Table + 36, Size - 36));
    Scope = AmlPath(Context.Root, "\\_SB.PCI0", 9);
    HOST_CHECK(Scope != NULL);
    if (!Scope)
        return;
    TestConversions();
    HOST_CHECK(ConversionChecks == 53);
}

static void
TestBuffers(void)
{
    ACPI_EVAL_INPUT_BUFFER_EX Input = {ACPI_EVAL_INPUT_BUFFER_SIGNATURE_EX, "DATA"};
    _Alignas(ULONG) UCHAR Storage[40] = {0};
    ULONG Length;
    PACPI_EVAL_OUTPUT_BUFFER Output = (PVOID)Storage;
    ULONG_PTR Information;
    NTSTATUS Status;

    for (Length = 0; Length <= sizeof(Storage); ++Length)
    {
        memset(Storage, 0xcc, sizeof(Storage));
        Status = Evaluate(1, &Input, sizeof(Input), Storage, Length, &Information);
        if (!Length)
            HOST_CHECK(Status == STATUS_SUCCESS && !Information);
        else if (Length < sizeof(*Output))
            HOST_CHECK(Status == STATUS_BUFFER_TOO_SMALL && !Information);
        else if (Length < 24)
            HOST_CHECK(Status == STATUS_BUFFER_OVERFLOW && Information == sizeof(*Output) && Output->Length == 24);
        else
        {
            HOST_CHECK(Status == STATUS_SUCCESS && Information == 24 && Output->Length == 24);
            HOST_CHECK(Output->Signature == ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE && Output->Count == 1);
            HOST_CHECK(Output->Argument[0].Type == ACPI_METHOD_ARGUMENT_INTEGER && Output->Argument[0].DataLength == 8);
            HOST_CHECK(!memcmp(Output->Argument[0].Data, "\1\2\3\4\5\6\7\10", 8));
        }
        HOST_CHECK(Storage[Length < 24 ? Length : 24] == 0xcc);
    }
    StackRemaining = PAGE_SIZE - 1;
    HOST_CHECK(Evaluate(1, &Input, sizeof(Input), Storage, sizeof(Storage), &Information) == STATUS_STACK_OVERFLOW);
    HOST_CHECK(!Information);
    StackRemaining = PAGE_SIZE;
    HOST_CHECK(Evaluate(1, &Input, sizeof(Input), Storage, sizeof(Storage), &Information) == STATUS_SUCCESS);
    HOST_CHECK(Information == 24);
}

static void
TestSharedBuffer(void)
{
    union
    {
        ACPI_EVAL_INPUT_BUFFER_SIMPLE_INTEGER_EX Long;
        ACPI_EVAL_INPUT_BUFFER_SIMPLE_INTEGER Short;
        ACPI_EVAL_INPUT_BUFFER_COMPLEX Complex;
        ACPI_EVAL_OUTPUT_BUFFER Output;
    } Buffer = {0};
    PACPI_METHOD_ARGUMENT Arg = Buffer.Output.Argument;
    ULONG_PTR Information;
    NTSTATUS Status;

    Buffer.Short.Signature = ACPI_EVAL_INPUT_BUFFER_SIMPLE_INTEGER_SIGNATURE;
    memcpy(Buffer.Short.MethodName, "ECHO", 4);
    Buffer.Short.IntegerArgument = 0x88776655;
    Status = Evaluate(0, &Buffer, sizeof(Buffer.Short), &Buffer, sizeof(Buffer), &Information);
    HOST_CHECK(Status == STATUS_SUCCESS && Information == sizeof(Buffer.Output));
    HOST_CHECK(Arg->Type == ACPI_METHOD_ARGUMENT_INTEGER && Arg->DataLength == 4 && Arg->Argument == 0x88776655);

    Buffer.Long.Signature = ACPI_EVAL_INPUT_BUFFER_SIMPLE_INTEGER_SIGNATURE_EX;
    memcpy(Buffer.Long.MethodName, "ECHO", 5);
    Buffer.Long.IntegerArgument = UINT64_C(0x8877665544332211);
    Status = Evaluate(1, &Buffer, sizeof(Buffer.Long) - 1, &Buffer, sizeof(Buffer), &Information);
    HOST_CHECK(Status == STATUS_INFO_LENGTH_MISMATCH && !Information);
    Status = Evaluate(1, &Buffer, sizeof(Buffer.Long), &Buffer, sizeof(Buffer), &Information);
    HOST_CHECK(Status == STATUS_SUCCESS && Information == 24);
    HOST_CHECK(Arg->Type == ACPI_METHOD_ARGUMENT_INTEGER && Arg->DataLength == 8);
    HOST_CHECK(!memcmp(Arg->Data, "\x11\x22\x33\x44\x55\x66\x77\x88", 8));

    Buffer.Complex.Signature = ACPI_EVAL_INPUT_BUFFER_COMPLEX_SIGNATURE;
    memcpy(Buffer.Complex.MethodName, "ECHO", 4);
    Buffer.Complex.Size = sizeof(Buffer.Complex);
    Buffer.Complex.ArgumentCount = 1;
    Buffer.Complex.Argument->Type = ACPI_METHOD_ARGUMENT_BUFFER;
    Buffer.Complex.Argument->DataLength = 4;
    Buffer.Complex.Argument->Argument = 0x64636261;
    Status = Evaluate(0, &Buffer, sizeof(Buffer.Complex), &Buffer, sizeof(Buffer), &Information);
    HOST_CHECK(Status == STATUS_SUCCESS && Information == sizeof(Buffer.Output));
    HOST_CHECK(Arg->Type == ACPI_METHOD_ARGUMENT_BUFFER && Arg->DataLength == 4 && !memcmp(Arg->Data, "abcd", 4));
}

static int
ReadCounter(const char *Name, ULONG Expected)
{
    ACPI_EVAL_INPUT_BUFFER Input = {0};
    ACPI_EVAL_OUTPUT_BUFFER Output = {0};
    ULONG_PTR Information;

    Input.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE;
    memcpy(Input.MethodName, Name, 4);
    if (Evaluate(0, &Input, sizeof(Input), &Output, sizeof(Output), &Information) != STATUS_SUCCESS)
        return 0;
    return Information == sizeof(Output) && Output.Count == 1 &&
           Output.Argument->Type == ACPI_METHOD_ARGUMENT_INTEGER && Output.Argument->DataLength == sizeof(ULONG) &&
           Output.Argument->Argument == Expected;
}

static void
TestEventMethods(void)
{
    /* Match GpioCxEvaluateAcpiEventInformation's initial, header-sized request. */
    static const USHORT Pins[] = {0x59, 0x23, 0x10, 0x77, 0x1234, 0x24, 0x25};
    const ULONG TemplateLength = RTL_NUMBER_OF(Pins) * 35 + 2;
    ACPI_EVAL_INPUT_BUFFER Input = {0};
    ACPI_EVAL_INPUT_BUFFER_SIMPLE_INTEGER Event = {0};
    _Alignas(ULONG) UCHAR Storage[320];
    PACPI_EVAL_OUTPUT_BUFFER Output = (PVOID)Storage;
    PACPI_METHOD_ARGUMENT Arg = Output->Argument;
    ULONG Length, I, Offset = 0;
    ULONG_PTR Information;
    NTSTATUS Status;
    int Loaded = AmlLoad(&Context, GpioEventsAml + 36, sizeof(GpioEventsAml) - 36);

    HOST_CHECK(Loaded);
    if (!Loaded)
        return;
    Scope = AmlPath(Context.Root, "\\_SB.GPIO", 9);
    HOST_CHECK(Scope != NULL);
    if (!Scope)
        return;
    Input.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE;
    memcpy(Input.MethodName, "_AEI", 4);
    memset(Storage, 0xcc, sizeof(Storage));
    Status = Evaluate(0, &Input, sizeof(Input), Storage, sizeof(*Output), &Information);
    HOST_CHECK(Status == STATUS_BUFFER_OVERFLOW && Information == sizeof(*Output));
    HOST_CHECK(Storage[sizeof(*Output)] == 0xcc);
    Length = Output->Length;
    HOST_CHECK(Length == FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument) + ACPI_METHOD_ARGUMENT_LENGTH(TemplateLength));
    if (Length >= sizeof(Storage))
        return;
    Status = Evaluate(0, &Input, sizeof(Input), Storage, Length, &Information);
    HOST_CHECK(Status == STATUS_SUCCESS && Information == Length && Storage[Length] == 0xcc);
    HOST_CHECK(Output->Signature == ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE && Output->Count == 1);
    HOST_CHECK(Arg->Type == ACPI_METHOD_ARGUMENT_BUFFER && Arg->DataLength == TemplateLength);
    if (Status != STATUS_SUCCESS || Arg->DataLength != TemplateLength)
        return;
    for (I = 0; I < RTL_NUMBER_OF(Pins); ++I)
    {
        const UCHAR *Data = Arg->Data + Offset;
        HOST_CHECK(Data[0] == 0x8c && Data[1] == 32 && !Data[2]);
        HOST_CHECK(Data[4] == (I == 6) && Data[14] == 23 && Data[17] == 25);
        HOST_CHECK((Data[23] | (Data[24] << 8)) == Pins[I]);
        HOST_CHECK(!memcmp(Data + 25, I == 5 ? "\\_SB.GPI2" : "\\_SB.GPIO", 10));
        Offset += 35;
    }
    HOST_CHECK(Arg->Data[Offset] == 0x79 && !Arg->Data[Offset + 1]);

    memcpy(Input.MethodName, "_L23", 4);
    HOST_CHECK(Evaluate(0, &Input, sizeof(Input), NULL, 0, &Information) == STATUS_SUCCESS);
    HOST_CHECK(!Information && ReadCounter("LV23", 1));
    memcpy(Input.MethodName, "_E10", 4);
    HOST_CHECK(Evaluate(0, &Input, sizeof(Input), NULL, 0, &Information) == STATUS_SUCCESS);
    HOST_CHECK(!Information && ReadCounter("EV10", 1));
    memcpy(Input.MethodName, "_E77", 4);
    HOST_CHECK(Evaluate(0, &Input, sizeof(Input), NULL, 0, &Information) == STATUS_OBJECT_NAME_NOT_FOUND);
    HOST_CHECK(!Information && ReadCounter("LV77", 0));
    Event.Signature = ACPI_EVAL_INPUT_BUFFER_SIMPLE_INTEGER_SIGNATURE;
    memcpy(Event.MethodName, "_EVT", 4);
    Event.IntegerArgument = 0x1234;
    HOST_CHECK(Evaluate(0, &Event, sizeof(Event), NULL, 0, &Information) == STATUS_SUCCESS);
    HOST_CHECK(!Information && ReadCounter("EVTN", 1));
    HOST_CHECK(ReadCounter("EVTP", 0x1234));
}

static void
TestArguments(void)
{
    ACPI_EVAL_INPUT_BUFFER_COMPLEX_EX Input = {ACPI_EVAL_INPUT_BUFFER_COMPLEX_SIGNATURE_EX, "ECHO", 0, 1, {{0}}};
    PACPI_METHOD_ARGUMENT Arg = Input.Argument;
    ULONG Storage[10] = {0}, Length;
    PACPI_EVAL_OUTPUT_BUFFER Output = (PVOID)Storage;
    ULONG_PTR Information;
    size_t I, Count;

    Input.Size = sizeof(Input);
    Arg->Type = ACPI_METHOD_ARGUMENT_BUFFER;
    Arg->DataLength = 4;
    memcpy(Arg->Data, "abcd", 4);
    for (Length = 0; Length < sizeof(Input); ++Length)
    {
        HOST_CHECK(Evaluate(1, &Input, Length, Storage, sizeof(Storage), &Information) == STATUS_INFO_LENGTH_MISMATCH);
        HOST_CHECK(!Information);
    }
    HOST_CHECK(Evaluate(1, &Input, sizeof(Input), Storage, sizeof(Storage), &Information) == STATUS_SUCCESS);
    HOST_CHECK(Information == sizeof(*Output) && Output->Argument[0].Type == Arg->Type);
    HOST_CHECK(Output->Argument[0].DataLength == 4 && !memcmp(Output->Argument[0].Data, "abcd", 4));
    Count = Allocations;
    HOST_CHECK(Count > 1);
    for (I = 1; I <= Count; ++I)
    {
        FailAt = I;
        memset(Storage, 0xcc, sizeof(Storage));
        HOST_CHECK(!NT_SUCCESS(Evaluate(1, &Input, sizeof(Input), Storage, sizeof(Storage), &Information)));
        HOST_CHECK(!Information && Storage[0] == 0xcccccccc && !memcmp(Arg->Data, "abcd", 4));
        FailAt = 0;
        HOST_CHECK(Evaluate(1, &Input, sizeof(Input), Storage, sizeof(Storage), &Information) == STATUS_SUCCESS);
        HOST_CHECK(Information == sizeof(*Output) && !memcmp(Output->Argument[0].Data, "abcd", 4));
    }
    Arg->Type = ACPI_METHOD_ARGUMENT_STRING;
    HOST_CHECK(Evaluate(1, &Input, sizeof(Input), Storage, sizeof(Storage), &Information) == STATUS_ACPI_INVALID_DATA);
    Arg->Data[3] = 0;
    HOST_CHECK(Evaluate(1, &Input, sizeof(Input), Storage, sizeof(Storage), &Information) == STATUS_SUCCESS);
    HOST_CHECK(Output->Argument[0].Type == Arg->Type && !memcmp(Output->Argument[0].Data, "abc", 4));
}

int main(int argc, char **argv)
{
    static const uint8_t Table[] = {
        8,'D','A','T','A',14,1,2,3,4,5,6,7,8,
        20,8,'E','C','H','O',1,0xa4,0x68
    };

    Context.Allocate = Allocate;
    HOST_CHECK(AmlLoad(&Context, Table, sizeof(Table)));
    Scope = Context.Root;
    if (argc == 3 && !strcmp(argv[1], "conversions"))
        TestTable(argv[2]);
    else if (argc == 2 && !strcmp(argv[1], "buffers"))
        TestBuffers();
    else if (argc == 2 && !strcmp(argv[1], "shared"))
        TestSharedBuffer();
    else if (argc == 2 && !strcmp(argv[1], "events"))
        TestEventMethods();
    else if (argc == 2 && !strcmp(argv[1], "arguments"))
        TestArguments();
    else
        return 2;
    return HOST_CHECK_DONE();
}
