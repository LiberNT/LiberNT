/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     The WIM reader rejects hostile resource sizes, directory entries and integrity tables
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include WIMCORE_SOURCE

static int Failures;

#define CHECK(Condition, ...) do { if (!(Condition)) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); Failures++; } } while (0)

static void* TestAlloc(size_t Size, void* Context)
{
    (void)Context;
    return malloc(Size ? Size : 1);
}

static void TestFree(void* Memory, void* Context)
{
    (void)Context;
    free(Memory);
}

static void OpenContext(WimCoreCtx* Ctx, const uint8_t* Image, uint64_t ImageSize)
{
    WimCoreAllocator Allocator = { TestAlloc, TestFree, NULL };

    wimcore_init(Ctx);
    Ctx->Allocator = Allocator;
    Ctx->MemoryBase = Image;
    Ctx->ImageSize = ImageSize;
    Ctx->DecompressWorkspace = TestAlloc(WIMCORE_DECOMPRESS_WORKSPACE_SIZE, NULL);
}

static void CloseContext(WimCoreCtx* Ctx)
{
    TestFree(Ctx->DecompressWorkspace, NULL);
    Ctx->DecompressWorkspace = NULL;
}

static void Put16(uint8_t* Out, uint16_t Value)
{
    Out[0] = (uint8_t)Value;
    Out[1] = (uint8_t)(Value >> 8);
}

static void Put32(uint8_t* Out, uint32_t Value)
{
    Put16(Out, (uint16_t)Value);
    Put16(Out + 2, (uint16_t)(Value >> 16));
}

static void Put64(uint8_t* Out, uint64_t Value)
{
    Put32(Out, (uint32_t)Value);
    Put32(Out + 4, (uint32_t)(Value >> 32));
}

/* One directory entry: length, attributes, subdirectory offset and name size at their on-disk offsets */
static void PutDentry(uint8_t* Entry, uint64_t Length, uint32_t Attributes, uint64_t SubdirOffset, uint16_t NameBytes)
{
    memset(Entry, 0, WIMCORE_DENTRY_FIXED_SIZE);
    Put64(Entry, Length);
    Put32(Entry + 8, Attributes);
    Put64(Entry + 16, SubdirOffset);
    Put16(Entry + 100, NameBytes);
}

static void TestUncompressedSizeMismatch(void)
{
    uint8_t* Image = malloc(32);
    uint8_t Out[64];
    WimCoreCtx Ctx;

    memset(Image, 0xA5, 32);
    OpenContext(&Ctx, Image, 32);
    CHECK(core_read_resource_into(&Ctx, 16, 16, sizeof(Out), 0, Out, sizeof(Out), NULL, NULL, NULL) != 0,
          "an uncompressed resource larger than its stored bytes was read");
    CHECK(core_read_resource_into(&Ctx, 16, 16, 16, 0, Out, 16, NULL, NULL, NULL) == 0,
          "a well-formed uncompressed resource was refused");
    CloseContext(&Ctx);
    free(Image);
}

static void TestSizesBeyondAddressSpace(void)
{
    uint8_t Image[32] = { 0 };
    uint8_t Out[16];
    WimCoreCtx Ctx;

    OpenContext(&Ctx, Image, sizeof(Image));
    if (sizeof(size_t) < sizeof(uint64_t))
    {
        CHECK(core_read_resource_into(&Ctx, 0, ((uint64_t)1 << 32) + 16, ((uint64_t)1 << 32) + 16, 0, Out, 16, NULL, NULL, NULL) != 0,
              "a resource size above SIZE_MAX was truncated and read");
    }
    CloseContext(&Ctx);
}

static void TestOddNameLength(void)
{
    uint8_t* Metadata = calloc(1, 256);
    WimDentry Root;
    WimCoreCtx Ctx;

    Put32(Metadata, 8);
    PutDentry(Metadata + 8, 112, WIM_FILE_ATTRIBUTE_DIRECTORY, 0, 3);
    OpenContext(&Ctx, Metadata, 256);
    core_dentry_init(&Root);
    CHECK(core_deserialize_dentry_tree(&Ctx, Metadata, 256, &Root) != 0, "a name with an odd byte count was accepted");
    core_dentry_free(&Ctx, &Root);
    CloseContext(&Ctx);
    free(Metadata);
}

static void TestEntryLengthWraps(void)
{
    const uint64_t Length = 256;
    uint8_t* Metadata = calloc(1, Length);
    WimDentry Root;
    WimCoreCtx Ctx;
    int Status;

    Put32(Metadata, 8);
    PutDentry(Metadata + 8, 104, WIM_FILE_ATTRIBUTE_DIRECTORY, Length - 8, 0);
    Put64(Metadata + Length - 8, (uint64_t)0 - (Length - 8) + 16);
    OpenContext(&Ctx, Metadata, Length);
    core_dentry_init(&Root);
    Status = core_deserialize_dentry_tree(&Ctx, Metadata, Length, &Root);
    CHECK(Status != 0 || Root.child_count == 0, "an entry length that wraps the offset was followed");
    core_dentry_free(&Ctx, &Root);
    CloseContext(&Ctx);
    free(Metadata);
}

static void TestCyclicDirectory(void)
{
    const uint64_t Length = 8 + 104 + 8;
    uint8_t* Metadata = calloc(1, Length);
    WimDentry Root;
    WimCoreCtx Ctx;

    Put32(Metadata, 8);
    PutDentry(Metadata + 8, 104, WIM_FILE_ATTRIBUTE_DIRECTORY, 8, 0);
    OpenContext(&Ctx, Metadata, Length);
    core_dentry_init(&Root);
    alarm(2);
    CHECK(core_deserialize_dentry_tree(&Ctx, Metadata, Length, &Root) != 0, "a directory listing itself was accepted");
    alarm(0);
    core_dentry_free(&Ctx, &Root);
    CloseContext(&Ctx);
    free(Metadata);
}

static WimCoreCtx* IntegrityContext(uint8_t* Image, uint64_t ImageSize, uint64_t TableOffset, uint64_t TableSize, uint64_t XmlOffset)
{
    static WimCoreCtx Ctx;

    OpenContext(&Ctx, Image, ImageSize);
    memset(Ctx.Header.integrity.size_and_flags, 0, sizeof(Ctx.Header.integrity.size_and_flags));
    memcpy(Ctx.Header.integrity.size_and_flags, &TableSize, 7);
    Ctx.Header.integrity.offset = TableOffset;
    Ctx.Header.integrity.original_size = TableSize;
    Ctx.Header.xml_data.offset = XmlOffset;
    return &Ctx;
}

static void TestIntegrityCountOverflow(void)
{
    const uint64_t TableOffset = WIM_HEADER_SIZE + 64;
    uint8_t* Image = calloc(1, TableOffset + 16);
    WimCoreCtx* Ctx;

    Put32(Image + TableOffset, 16);
    Put32(Image + TableOffset + 4, 0x0CCCCCCDu);
    Put32(Image + TableOffset + 8, 64);
    Ctx = IntegrityContext(Image, TableOffset + 16, TableOffset, 16, TableOffset);
    alarm(2);
    CHECK(wimcore_verify_integrity(Ctx) != 0, "an entry count whose table size overflows was accepted");
    alarm(0);
    CloseContext(Ctx);
    free(Image);
}

static void TestIntegrityShortTable(void)
{
    const uint64_t DataSize = 128, ChunkSize = 64, TableOffset = WIM_HEADER_SIZE + DataSize;
    uint8_t* Image = calloc(1, TableOffset + 12 + 20);
    WimCoreCtx* Ctx;

    memset(Image + WIM_HEADER_SIZE, 0x5A, DataSize);
    Put32(Image + TableOffset, 12 + 20);
    Put32(Image + TableOffset + 4, 1);
    Put32(Image + TableOffset + 8, (uint32_t)ChunkSize);
    sha1_hash(Image + WIM_HEADER_SIZE, (size_t)ChunkSize, Image + TableOffset + 12);
    Ctx = IntegrityContext(Image, TableOffset + 12 + 20, TableOffset, 12 + 20, TableOffset);
    CHECK(wimcore_verify_integrity(Ctx) != 0, "a table hashing half the data reported the WIM as intact");
    CloseContext(Ctx);
    free(Image);
}

static void TestIntegrityComplete(void)
{
    const uint64_t DataSize = 128, ChunkSize = 64, TableOffset = WIM_HEADER_SIZE + DataSize;
    uint8_t* Image = calloc(1, TableOffset + 12 + 40);
    WimCoreCtx* Ctx;

    memset(Image + WIM_HEADER_SIZE, 0x5A, DataSize);
    Image[WIM_HEADER_SIZE + DataSize - 1] = 0x11;
    Put32(Image + TableOffset, 12 + 40);
    Put32(Image + TableOffset + 4, 2);
    Put32(Image + TableOffset + 8, (uint32_t)ChunkSize);
    sha1_hash(Image + WIM_HEADER_SIZE, (size_t)ChunkSize, Image + TableOffset + 12);
    sha1_hash(Image + WIM_HEADER_SIZE + ChunkSize, (size_t)ChunkSize, Image + TableOffset + 32);
    Ctx = IntegrityContext(Image, TableOffset + 12 + 40, TableOffset, 12 + 40, TableOffset);
    CHECK(wimcore_verify_integrity(Ctx) == 0, "a complete integrity table was refused");
    Image[WIM_HEADER_SIZE + 3] ^= 1;
    CHECK(wimcore_verify_integrity(Ctx) != 0, "a changed data byte went unnoticed");
    CloseContext(Ctx);
    free(Image);
}

static void OnAlarm(int Signal)
{
    static const char Message[] = "FAIL: a parser did not finish within 2 seconds\n";

    (void)Signal;
    (void)!write(STDOUT_FILENO, Message, sizeof(Message) - 1);
    _exit(1);
}

static const struct
{
    const char* Name;
    void (*Run)(void);
} Tests[] =
{
    { "UncompressedSizeMismatch", TestUncompressedSizeMismatch },
    { "SizesBeyondAddressSpace", TestSizesBeyondAddressSpace },
    { "OddNameLength", TestOddNameLength },
    { "EntryLengthWraps", TestEntryLengthWraps },
    { "CyclicDirectory", TestCyclicDirectory },
    { "IntegrityCountOverflow", TestIntegrityCountOverflow },
    { "IntegrityShortTable", TestIntegrityShortTable },
    { "IntegrityComplete", TestIntegrityComplete },
};

int main(int argc, char** argv)
{
    size_t Index;

    setvbuf(stdout, NULL, _IONBF, 0);
    signal(SIGALRM, OnAlarm);
    for (Index = 0; Index < sizeof(Tests) / sizeof(Tests[0]); Index++)
    {
        if (argc < 2 || strcmp(argv[1], Tests[Index].Name) == 0)
            Tests[Index].Run();
    }
    printf("wimcore hostile input: %d failure(s)\n", Failures);
    return Failures != 0;
}
