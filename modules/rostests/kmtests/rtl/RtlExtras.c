/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test counted string, integer, bitmap, correlation vector, hash table, placeholder, security descriptor and non-volatile memory routines
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

static
VOID
TestStrings(VOID)
{
    UNICODE_STRING Source = RTL_CONSTANT_STRING(L"Caf\x00e9");
    UNICODE_STRING Number;
    UTF8_STRING Utf8;
    STRING Ansi;
    CHAR Small[4];
    LONG64 Value;
    PWSTR End;
    NTSTATUS Status;

    ok_eq_hex(RtlInitStringEx(&Ansi, "abc"), STATUS_SUCCESS);
    ok_eq_uint(Ansi.Length, 3);
    ok_eq_uint(Ansi.MaximumLength, 4);
    ok_eq_hex(RtlInitStringEx(&Ansi, NULL), STATUS_SUCCESS);
    ok_eq_uint(Ansi.Length, 0);
    ok_eq_hex(RtlInitUTF8StringEx(&Utf8, "xy"), STATUS_SUCCESS);
    ok_eq_uint(Utf8.Length, 2);

    Status = RtlUnicodeStringToUTF8String(&Utf8, &Source, TRUE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_eq_uint(Utf8.Length, 5);
        ok(Utf8.Buffer[3] == (CHAR)0xC3 && Utf8.Buffer[4] == (CHAR)0xA9 && Utf8.Buffer[5] == 0, "bad UTF-8 bytes\n");
        RtlFreeUTF8String(&Utf8);
        ok(Utf8.Buffer == NULL, "RtlFreeUTF8String left a buffer\n");
    }
    Utf8.Buffer = Small;
    Utf8.MaximumLength = sizeof(Small);
    Utf8.Length = 0;
    ok_eq_hex(RtlUnicodeStringToUTF8String(&Utf8, &Source, FALSE), STATUS_BUFFER_TOO_SMALL);

    RtlInitUnicodeString(&Number, L"  -0x7fffffffffffffff");
    ok_eq_hex(RtlUnicodeStringToInt64(&Number, 0, &Value, NULL), STATUS_SUCCESS);
    ok(Value == -0x7fffffffffffffffLL, "value %I64d\n", Value);
    RtlInitUnicodeString(&Number, L"9223372036854775808");
    ok_eq_hex(RtlUnicodeStringToInt64(&Number, 10, &Value, NULL), STATUS_INTEGER_OVERFLOW);
    RtlInitUnicodeString(&Number, L"-9223372036854775808");
    ok_eq_hex(RtlUnicodeStringToInt64(&Number, 10, &Value, NULL), STATUS_SUCCESS);
    ok(Value == MINLONGLONG, "value %I64d\n", Value);
    RtlInitUnicodeString(&Number, L"1012z");
    ok_eq_hex(RtlUnicodeStringToInt64(&Number, 2, &Value, &End), STATUS_SUCCESS);
    ok(Value == 5 && End == Number.Buffer + 3, "value %I64d end %p (buffer %p)\n", Value, End, Number.Buffer);
    ok_eq_hex(RtlUnicodeStringToInt64(&Number, 7, &Value, NULL), STATUS_SUCCESS);
    ok(Value == 352, "base 7 value %I64d\n", Value);
    RtlInitUnicodeString(&Number, L"zz");
    Value = 1;
    ok_eq_hex(RtlUnicodeStringToInt64(&Number, 10, &Value, NULL), STATUS_SUCCESS);
    ok(Value == 0, "a string without digits gave %I64d\n", Value);
}

static
VOID
TestBitmaps(VOID)
{
    ULONG SourceBits[2] = { 0xF0F0F0F0, 0x1 }, TargetBits[2] = { 0 };
    RTL_BITMAP Source, Target;

    RtlInitializeBitMap(&Source, SourceBits, 40);
    RtlInitializeBitMap(&Target, TargetBits, 40);
    ok_eq_ulong(RtlNumberOfClearBitsInRange(&Source, 0, 8), 4UL);
    ok_eq_ulong(RtlNumberOfClearBitsInRange(&Source, 28, 8), 3UL);
    RtlExtractBitMap(&Source, &Target, 4, 8);
    ok_eq_hex(TargetBits[0], 0x0FUL);
    RtlExtractBitMap(&Source, &Target, 28, 5);
    ok_eq_hex(TargetBits[0] & 0x1F, 0x1FUL);
}

static
VOID
TestCorrelationVector(VOID)
{
    static const GUID Guid = { 0x01234567, 0x89AB, 0xCDEF, { 0, 1, 2, 3, 4, 5, 6, 7 } };
    CORRELATION_VECTOR Vector;
    ULONG Index;

    ok_eq_hex(RtlInitializeCorrelationVector(&Vector, 3, NULL), STATUS_INVALID_PARAMETER);
    ok_eq_hex(RtlInitializeCorrelationVector(&Vector, RTL_CORRELATION_VECTOR_VERSION_2, &Guid), STATUS_SUCCESS);
    ok_eq_int(Vector.Version, RTL_CORRELATION_VECTOR_VERSION_2);
    ok_eq_size(strlen(Vector.Vector), (SIZE_T)RTL_CORRELATION_VECTOR_V2_PREFIX_LENGTH + 2);
    ok(strcmp(Vector.Vector + RTL_CORRELATION_VECTOR_V2_PREFIX_LENGTH, ".0") == 0, "vector %s\n", Vector.Vector);
    ok_eq_hex(RtlValidateCorrelationVector(&Vector), STATUS_SUCCESS);
    ok_eq_hex(RtlIncrementCorrelationVector(&Vector), STATUS_SUCCESS);
    ok(strcmp(Vector.Vector + RTL_CORRELATION_VECTOR_V2_PREFIX_LENGTH, ".1") == 0, "vector %s\n", Vector.Vector);
    ok_eq_hex(RtlExtendCorrelationVector(&Vector), STATUS_SUCCESS);
    ok(strcmp(Vector.Vector + RTL_CORRELATION_VECTOR_V2_PREFIX_LENGTH, ".1.0") == 0, "vector %s\n", Vector.Vector);
    for (Index = 0; Index < 9; Index++)
        RtlIncrementCorrelationVector(&Vector);
    ok(strcmp(Vector.Vector + RTL_CORRELATION_VECTOR_V2_PREFIX_LENGTH, ".1.9") == 0, "vector %s\n", Vector.Vector);
    ok_eq_hex(RtlIncrementCorrelationVector(&Vector), STATUS_SUCCESS);
    ok(strcmp(Vector.Vector + RTL_CORRELATION_VECTOR_V2_PREFIX_LENGTH, ".1.10") == 0, "vector %s\n", Vector.Vector);

    ok_eq_hex(RtlInitializeCorrelationVector(&Vector, RTL_CORRELATION_VECTOR_VERSION_1, NULL), STATUS_INVALID_PARAMETER);
    ok_eq_hex(RtlInitializeCorrelationVector(&Vector, RTL_CORRELATION_VECTOR_VERSION_1, &Guid), STATUS_SUCCESS);
    ok_eq_size(strlen(Vector.Vector), (SIZE_T)RTL_CORRELATION_VECTOR_V1_PREFIX_LENGTH + 2);
    while (NT_SUCCESS(RtlExtendCorrelationVector(&Vector)))
        ;
    ok(strlen(Vector.Vector) <= RTL_CORRELATION_VECTOR_V1_LENGTH - 1, "vector grew to %Iu\n", strlen(Vector.Vector));
    ok_eq_hex(RtlExtendCorrelationVector(&Vector), STATUS_BUFFER_OVERFLOW);

    Vector.Vector[0] = '!';
    ok_eq_hex(RtlValidateCorrelationVector(&Vector), STATUS_INVALID_PARAMETER);
}

static
VOID
TestHashTable(VOID)
{
    PRTL_DYNAMIC_HASH_TABLE Table = NULL;
    RTL_DYNAMIC_HASH_TABLE_ENTRY Entries[3];
    RTL_DYNAMIC_HASH_TABLE_ENUMERATOR Enumerator;
    RTL_DYNAMIC_HASH_TABLE_CONTEXT Context;
    ULONG Index, Seen = 0;

    ok(RtlCreateHashTableEx(&Table, 256, 0, 0), "RtlCreateHashTableEx failed\n");
    if (Table == NULL) return;
    ok(Table->TableSize >= 128, "table size %lu\n", Table->TableSize);
    for (Index = 0; Index < 3; Index++)
    {
        RtlInitHashTableContext(&Context);
        RtlInsertEntryHashTable(Table, &Entries[Index], Index * 7, &Context);
        RtlReleaseHashTableContext(&Context);
    }
    ok(RtlInitStrongEnumerationHashTable(Table, &Enumerator), "strong enumeration init failed\n");
    while (RtlStronglyEnumerateEntryHashTable(Table, &Enumerator) != NULL)
        Seen++;
    RtlEndStrongEnumerationHashTable(Table, &Enumerator);
    ok(Seen == 2, "strong enumeration saw %lu of 3 entries, the one with signature 0 included\n", Seen);
    for (Index = 0; Index < 3; Index++)
        RtlRemoveEntryHashTable(Table, &Entries[Index], NULL);
    RtlDeleteHashTable(Table);
}

static RTL_GENERIC_COMPARE_RESULTS NTAPI AvlCompare(PRTL_AVL_TABLE T, PVOID A, PVOID B)
{
    UNREFERENCED_PARAMETER(T);
    return *(PULONG)A < *(PULONG)B ? GenericLessThan : *(PULONG)A > *(PULONG)B ? GenericGreaterThan : GenericEqual;
}
static PVOID NTAPI AvlAllocate(PRTL_AVL_TABLE T, CLONG Size)
{
    UNREFERENCED_PARAMETER(T);
    return ExAllocatePoolWithTag(NonPagedPoolNx, Size, 'lvAT');
}
static VOID NTAPI AvlFree(PRTL_AVL_TABLE T, PVOID Buffer)
{
    UNREFERENCED_PARAMETER(T);
    ExFreePoolWithTag(Buffer, 'lvAT');
}

static
VOID
TestAvlEx(VOID)
{
    RTL_AVL_TABLE Table;
    ULONG Key = 5, Other = 9;
    PVOID NodeOrParent;
    TABLE_SEARCH_RESULT Result;

    RtlInitializeGenericTableAvl(&Table, AvlCompare, AvlAllocate, AvlFree, NULL);
    RtlInsertElementGenericTableAvl(&Table, &Key, sizeof(Key), NULL);
    RtlInsertElementGenericTableAvl(&Table, &Other, sizeof(Other), NULL);
    ok(RtlLookupElementGenericTableFullAvl(&Table, &Key, &NodeOrParent, &Result) != NULL, "key not found\n");
    ok_eq_int(Result, TableFoundNode);
    RtlDeleteElementGenericTableAvlEx(&Table, NodeOrParent);
    ok_eq_ulong(RtlNumberGenericTableElementsAvl(&Table), 1UL);
    ok(RtlLookupElementGenericTableAvl(&Table, &Key) == NULL, "key survived deletion\n");
    ok(RtlLookupElementGenericTableAvl(&Table, &Other) != NULL, "the other key was deleted\n");
    RtlDeleteElementGenericTableAvl(&Table, &Other);
}

static
VOID
TestDecompress(VOID)
{
    static UCHAR Compressed[] = { 0x04, 0xB0, 0x00, 'a', 'b', 'c', 'd' };
    UCHAR Out[16];
    ULONG Final = 0;

    ok_eq_hex(RtlDecompressBufferEx2(COMPRESSION_FORMAT_LZNT1, Out, sizeof(Out), Compressed, sizeof(Compressed), 100, &Final, NULL),
              STATUS_SUCCESS);
    ok_eq_hex(RtlDecompressBufferEx(COMPRESSION_FORMAT_LZNT1, Out, sizeof(Out), Compressed, sizeof(Compressed), &Final, NULL),
              STATUS_SUCCESS);
    ok_eq_ulong(Final, 4UL);
    ok(RtlEqualMemory(Out, "abcd", 4), "bad output\n");
}

static
VOID
TestPlaceholders(VOID)
{
    FILE_ATTRIBUTE_TAG_INFORMATION Info;
    BOOLEAN Partial = TRUE;

    ok(RtlIsCloudFilesPlaceholder(FILE_ATTRIBUTE_REPARSE_POINT, IO_REPARSE_TAG_CLOUD_3), "cloud tag not recognized\n");
    ok(!RtlIsCloudFilesPlaceholder(0, IO_REPARSE_TAG_CLOUD_3), "a placeholder without the reparse attribute\n");
    ok(!RtlIsCloudFilesPlaceholder(FILE_ATTRIBUTE_REPARSE_POINT, IO_REPARSE_TAG_SYMLINK), "symlinks are placeholders\n");
    ok(RtlIsPartialPlaceholder(FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS, IO_REPARSE_TAG_CLOUD),
       "partial placeholder not recognized\n");
    ok(!RtlIsPartialPlaceholder(FILE_ATTRIBUTE_REPARSE_POINT, IO_REPARSE_TAG_CLOUD), "a full placeholder is partial\n");
    Info.FileAttributes = FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_RECALL_ON_OPEN;
    Info.ReparseTag = IO_REPARSE_TAG_CLOUD_1;
    ok_eq_hex(RtlIsPartialPlaceholderFileInfo(&Info, FileAttributeTagInformation, &Partial), STATUS_SUCCESS);
    ok(Partial, "the attribute tag information is not partial\n");
    ok_eq_hex(RtlIsPartialPlaceholderFileInfo(&Info, FileBasicInformation, &Partial), STATUS_NOT_SUPPORTED);
    ok(RtlIsNonEmptyDirectoryReparsePointAllowed(IO_REPARSE_TAG_CLOUD), "cloud directories may not be non-empty\n");
    ok(!RtlIsNonEmptyDirectoryReparsePointAllowed(IO_REPARSE_TAG_MOUNT_POINT), "mount points may be non-empty\n");
}

static
VOID
TestReplaceSid(VOID)
{
    UCHAR Buffer[256];
    UCHAR AclBuffer[128];
    PSECURITY_DESCRIPTOR Sd = (PSECURITY_DESCRIPTOR)Buffer;
    PACL Acl = (PACL)AclBuffer;
    SID_IDENTIFIER_AUTHORITY World = { SECURITY_WORLD_SID_AUTHORITY }, Nt = { SECURITY_NT_AUTHORITY };
    UCHAR OldSid[SECURITY_MAX_SID_SIZE], NewSid[SECURITY_MAX_SID_SIZE], LongSid[SECURITY_MAX_SID_SIZE];
    UCHAR OwnerSid[SECURITY_MAX_SID_SIZE];
    ULONG Changes = 99;

    RtlInitializeSid(OldSid, &World, 1);
    *RtlSubAuthoritySid(OldSid, 0) = SECURITY_WORLD_RID;
    RtlInitializeSid(NewSid, &Nt, 1);
    *RtlSubAuthoritySid(NewSid, 0) = SECURITY_LOCAL_SYSTEM_RID;
    RtlInitializeSid(LongSid, &Nt, 2);
    *RtlSubAuthoritySid(LongSid, 0) = SECURITY_BUILTIN_DOMAIN_RID;
    *RtlSubAuthoritySid(LongSid, 1) = DOMAIN_ALIAS_RID_ADMINS;

    RtlCreateSecurityDescriptor(Sd, SECURITY_DESCRIPTOR_REVISION);
    RtlCreateAcl(Acl, sizeof(AclBuffer), ACL_REVISION);
    RtlAddAccessAllowedAce(Acl, ACL_REVISION, GENERIC_READ, OldSid);
    RtlAddAccessAllowedAce(Acl, ACL_REVISION, GENERIC_WRITE, NewSid);
    RtlAddAccessAllowedAce(Acl, ACL_REVISION, GENERIC_ALL, OldSid);
    RtlSetDaclSecurityDescriptor(Sd, TRUE, Acl, FALSE);
    RtlCopyMemory(OwnerSid, OldSid, RtlLengthSid(OldSid));
    RtlSetOwnerSecurityDescriptor(Sd, OwnerSid, FALSE);

    ok_eq_hex(RtlReplaceSidInSd(Sd, OldSid, NewSid, &Changes), STATUS_SUCCESS);
    ok_eq_ulong(Changes, 3UL);
    {
        PSID Owner = NULL;
        BOOLEAN Defaulted;

        RtlGetOwnerSecurityDescriptor(Sd, &Owner, &Defaulted);
        trace("owner after the replacement: %s\n", Owner == NULL ? "none" : RtlEqualSid(Owner, NewSid) ? "new" : RtlEqualSid(Owner, OldSid) ? "old" : "other");
    }
    ok_eq_hex(RtlReplaceSidInSd(Sd, OldSid, NewSid, &Changes), STATUS_SUCCESS);
    ok_eq_ulong(Changes, 0UL);
    Changes = 99;
    ok_eq_hex(RtlReplaceSidInSd(Sd, NewSid, LongSid, &Changes), STATUS_SUCCESS);
    ok_eq_ulong(Changes, 1UL);
}

static
VOID
TestNonVolatile(VOID)
{
    UCHAR Region[64], Source[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    NV_MEMORY_RANGE Ranges[2];
    PVOID Token = NULL;

    if (skip(sizeof(PVOID) == sizeof(ULONG64), "Non-volatile memory routines are 64-bit only\n"))
        return;

    ok_eq_hex(RtlGetNonVolatileToken(Region, sizeof(Region), &Token), STATUS_SUCCESS);
    if (Token == NULL) return;
    ok_eq_hex(RtlFillNonVolatileMemory(Token, Region, sizeof(Region), 0x5A, 0), STATUS_SUCCESS);
    ok_eq_int(Region[63], 0x5A);
    ok_eq_hex(RtlFillNonVolatileMemory(Token, Region, 4, 0x11, 0x8000), STATUS_SUCCESS);
    ok_eq_int(Region[3], 0x11);
    ok_eq_hex(RtlWriteNonVolatileMemory(Token, Region + 8, Source, sizeof(Source), WRITE_NV_MEMORY_FLAG_FLUSH), STATUS_SUCCESS);
    ok(RtlEqualMemory(Region + 8, Source, sizeof(Source)), "bad copy\n");
    ok_eq_hex(RtlFlushNonVolatileMemory(Token, Region, sizeof(Region), 0), STATUS_SUCCESS);
    Ranges[0].BaseAddress = Region;
    Ranges[0].Length = 8;
    Ranges[1].BaseAddress = Region + 56;
    Ranges[1].Length = 8;
    ok_eq_hex(RtlFlushNonVolatileMemoryRanges(Token, Ranges, 2, 0), STATUS_SUCCESS);
    ok_eq_hex(RtlDrainNonVolatileFlush(Token), STATUS_SUCCESS);
    ok_eq_hex(RtlFlushNonVolatileMemory((PVOID)FLUSH_NV_MEMORY_DEFAULT_TOKEN, Region, sizeof(Region), 0), STATUS_SUCCESS);
    ok_eq_hex(RtlFreeNonVolatileToken(Token), STATUS_SUCCESS);
}

static
VOID
TestMisc(VOID)
{
    WCHAR Path[64];
    ULONG Needed = 0;
    WCHAR Normal[8];
    LONG Length = 0;
    BOOLEAN Normalized = FALSE;
    CUSTOM_SYSTEM_EVENT_TRIGGER_CONFIG Trigger = { 0 };
    ULONG Tick = SharedUserData->LastSystemRITEventTickCount;

    ok_eq_hex(RtlGetPersistedStateLocation(L"Id", NULL, L"\\Registry\\Machine\\X", LocationTypeRegistry, NULL, 0, &Needed),
              STATUS_BUFFER_OVERFLOW);
    ok_eq_ulong(Needed, (ULONG)sizeof(L"\\Registry\\Machine\\X"));
    ok_eq_hex(RtlGetPersistedStateLocation(L"Id", L"C:\\Custom", L"C:\\Default", LocationTypeFileSystem, Path, sizeof(Path), &Needed),
              STATUS_SUCCESS);
    ok(wcscmp(Path, L"C:\\Default") == 0, "path %ls\n", Path);
    ok_eq_hex(RtlGetPersistedStateLocation(NULL, NULL, L"X", LocationTypeRegistry, Path, sizeof(Path), NULL), STATUS_SUCCESS);
    ok_eq_int(RtlOsDeploymentState(0), OS_DEPLOYMENT_STANDARD);

    ok_eq_hex(RtlNormalizeString(1, L"abc", 3, NULL, &Length), STATUS_SUCCESS);
    ok_eq_long(Length, 9L);
    Length = 2;
    ok_eq_hex(RtlNormalizeString(1, L"abc", 3, Normal, &Length), STATUS_BUFFER_TOO_SMALL);
    ok_eq_hex(RtlNormalizeString(3, L"abc", 3, Normal, &Length), STATUS_OBJECT_NAME_NOT_FOUND);
    ok_eq_hex(RtlIsNormalizedString(2, L"abc", -1, &Normalized), STATUS_SUCCESS);
    ok(Normalized, "ASCII text is not normalized\n");

    ok_eq_hex(RtlRaiseCustomSystemEventTrigger(&Trigger), STATUS_INVALID_PARAMETER);
    ok_eq_hex(RtlSetSystemGlobalData(GlobalDataIdUnknown, &Tick, sizeof(Tick)), STATUS_INVALID_PARAMETER);
    ok_eq_hex(RtlSetSystemGlobalData(GlobalDataIdLastSystemRITEventTickCount, &Tick, sizeof(USHORT)), STATUS_INVALID_BUFFER_SIZE);
    ok_eq_hex(RtlSetSystemGlobalData(GlobalDataIdLastSystemRITEventTickCount, &Tick, sizeof(Tick)), STATUS_SUCCESS);
    ok_eq_ulong(SharedUserData->LastSystemRITEventTickCount, Tick);

    ok(!RtlIsSandboxedToken(NULL, KernelMode), "kernel mode callers are sandboxed\n");
    ok_eq_int(RtlIsMultiUsersInSessionSku(), SharedUserData->DbgMultiUsersInSessionSku != 0);
    ok_eq_int(RtlSetThreadPlaceholderCompatibilityMode(7), PHCM_ERROR_INVALID_PARAMETER);
    ok_eq_int(RtlSetProcessPlaceholderCompatibilityMode(-5), PHCM_ERROR_INVALID_PARAMETER);
}

static
VOID
TestRegistryFallback(VOID)
{
    UNICODE_STRING KeyName = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Control");
    UNICODE_STRING Missing = RTL_CONSTANT_STRING(L"LiberNTNoSuchValue");
    UNICODE_STRING Present = RTL_CONSTANT_STRING(L"SystemStartOptions");
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Key;
    UCHAR Data[512];
    ULONG Type = 0, Result = 0;

    InitializeObjectAttributes(&Attributes, &KeyName, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (!NT_SUCCESS(ZwOpenKey(&Key, KEY_QUERY_VALUE, &Attributes)))
        return;
    ok_eq_hex(RtlQueryRegistryValueWithFallback(NULL, NULL, &Present, sizeof(Data), &Type, Data, &Result), STATUS_INVALID_PARAMETER);
    ok_eq_hex(RtlQueryRegistryValueWithFallback(Key, NULL, &Missing, sizeof(Data), &Type, Data, &Result), STATUS_OBJECT_NAME_NOT_FOUND);
    ok_eq_hex(RtlQueryRegistryValueWithFallback(Key, Key, &Present, sizeof(Data), &Type, Data, &Result), STATUS_SUCCESS);
    ok_eq_ulong(Type, (ULONG)REG_SZ);
    ok(Result >= sizeof(WCHAR), "result %lu\n", Result);
    ok_eq_hex(RtlQueryRegistryValueWithFallback(NULL, Key, &Present, 1, &Type, Data, &Result), STATUS_BUFFER_OVERFLOW);
    ZwClose(Key);
}

START_TEST(RtlExtras)
{
    TestStrings();
    TestBitmaps();
    TestCorrelationVector();
    TestHashTable();
    TestAvlEx();
    TestDecompress();
    TestPlaceholders();
    TestReplaceSid();
    TestNonVolatile();
    TestMisc();
    TestRegistryFallback();
}
