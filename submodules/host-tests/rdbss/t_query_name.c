/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The name of an open file has its server and share, as opened and as the server spells it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

/* The source casts to volatile long *, 64 bits wide here, for routines that take 32 bits */
#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#include "sdk/lib/drivers/rdbsslib/rdbss.c"
#include <hostrt.h>

#define NAME(Text) { sizeof(Text) - sizeof(WCHAR), sizeof(Text), (PWSTR)(Text) }

static int FcbHeld, Allocations;
static PCWSTR ServerName;
static NTSTATUS ServerStatus;
static ULONG ServerLength;

NTSTATUS __RxAcquireFcb(PFCB Fcb, PRX_CONTEXT RxContext, ULONG Mode, ULONG LineNumber, PCSTR FileName, ULONG SerialNumber)
{
    FcbHeld++;
    return STATUS_SUCCESS;
}

VOID __RxReleaseFcb(PRX_CONTEXT RxContext, PMRX_FCB MrxFcb, ULONG LineNumber, PCSTR FileName, ULONG SerialNumber)
{
    FcbHeld--;
}

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Size, ULONG Tag) { Allocations++; return malloc(Size); }
VOID NTAPI ExFreePoolWithTag(PVOID Memory, ULONG Tag) { Allocations--; free(Memory); }

PVOID RxMapSystemBuffer(PRX_CONTEXT RxContext, PIRP Irp) { return Irp->AssociatedIrp.SystemBuffer; }

static NTSTATUS NTAPI QueryServer(PRX_CONTEXT RxContext)
{
    PFILE_NAME_INFORMATION Info = RxContext->Info.Buffer;
    ULONG Bytes = (ULONG)wcslen(ServerName) * sizeof(WCHAR);

    if (RxContext->Info.FileInformationClass == FileInternalInformation)
        return STATUS_NOT_SUPPORTED;
    HOST_CHECK(RxContext->Info.FileInformationClass == FileNormalizedNameInformation);
    if (ServerStatus != STATUS_SUCCESS)
        return ServerStatus;
    if (RxContext->Info.Length < (LONG)(FIELD_OFFSET(FILE_NAME_INFORMATION, FileName) + Bytes))
        return STATUS_BUFFER_OVERFLOW;
    Info->FileNameLength = ServerLength != 0 ? ServerLength : Bytes;
    memcpy(Info->FileName, ServerName, Bytes);
    RxContext->Info.Length -= FIELD_OFFSET(FILE_NAME_INFORMATION, FileName) + Bytes;
    return STATUS_SUCCESS;
}

static ULONG Information;
static PVOID AskedFcb;
static PCWSTR Opened;                       /* where that differs from the path of the FCB */
static union { FILE_NAME_INFORMATION Name; UCHAR Bytes[512]; } Answer;

static NTSTATUS Query(FILE_INFORMATION_CLASS Class, PCWSTR Path, BOOLEAN Folder, BOOLEAN Drive, ULONG Room)
{
    static MINIRDR_DISPATCH Dispatch;
    static NET_ROOT NetRoot;
    static V_NET_ROOT VNetRoot;
    static FCB Fcb;
    static FOBX Fobx;
    static FILE_OBJECT FileObject;
    static IO_STACK_LOCATION Stack;
    static IRP Irp;
    static RX_CONTEXT Context;
    static const UNICODE_STRING Share = NAME(L"\\nas\\data"), Letter = NAME(L"\\;Z:000000000001abcd\\nas\\data\\sub"),
                                Prefix = NAME(L"\\sub");
    NTSTATUS Status;

    RtlZeroMemory(&Fcb, sizeof(Fcb));
    RtlZeroMemory(&Irp, sizeof(Irp));
    RtlZeroMemory(&Context, sizeof(Context));
    RtlZeroMemory(&VNetRoot, sizeof(VNetRoot));
    memset(&Answer, 0xCC, sizeof(Answer));
    AskedFcb = &Fcb;
    Dispatch.NodeTypeCode = RDBSS_NTC_MINIRDR_DISPATCH;
    Dispatch.MRxQueryFileInfo = (PMRX_CALLDOWN)QueryServer;
    NetRoot.PrefixEntry.Prefix = Share;
    VNetRoot.NodeTypeCode = RDBSS_NTC_V_NETROOT;
    VNetRoot.PrefixEntry.Prefix = Drive ? Letter : Share;
    if (Drive)
        VNetRoot.NamePrefix = Prefix;
    Fcb.Header.NodeTypeCode = Folder ? RDBSS_NTC_STORAGE_TYPE_DIRECTORY : RDBSS_NTC_STORAGE_TYPE_FILE;
    Fcb.MRxDispatch = &Dispatch;
    Fcb.pNetRoot = (PMRX_NET_ROOT)&NetRoot;
    Fcb.VNetRoot = &VNetRoot;
    RtlInitUnicodeString(&Fcb.PrivateAlreadyPrefixedName, Path);
    Fcb.FcbTableEntry.Path = Fcb.PrivateAlreadyPrefixedName;
    RtlInitUnicodeString(&FileObject.FileName, Opened != NULL ? Opened : Path);
    Stack.FileObject = &FileObject;
    Stack.Parameters.QueryFile.FileInformationClass = Class;
    Stack.Parameters.QueryFile.Length = FIELD_OFFSET(FILE_NAME_INFORMATION, FileName) + Room;
    Irp.AssociatedIrp.SystemBuffer = &Answer;
    Irp.Tail.Overlay.CurrentStackLocation = &Stack;
    Context.CurrentIrp = &Irp;
    Context.CurrentIrpSp = &Stack;
    Context.pFcb = (PMRX_FCB)&Fcb;
    Context.pFobx = (PMRX_FOBX)&Fobx;
    Status = RxCommonQueryInformation(&Context, &Irp);
    HOST_CHECK(FcbHeld == 0 && Allocations == 0);
    Information = (ULONG)Irp.IoStatus.Information;
    return Status;
}

static VOID Check(int Line, FILE_INFORMATION_CLASS Class, PCWSTR Path, BOOLEAN Folder, BOOLEAN Drive, PCWSTR Expected)
{
    ULONG Bytes = (ULONG)wcslen(Expected) * sizeof(WCHAR), Header = FIELD_OFFSET(FILE_NAME_INFORMATION, FileName);
    NTSTATUS Status = Query(Class, Path, Folder, Drive, 400);

    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Answer.Name.FileNameLength == Bytes && Information == Header + Bytes &&
                   memcmp(Answer.Name.FileName, Expected, Bytes) == 0, "line %d: %x, %u bytes, expected %u", Line,
                   (unsigned)Status, (unsigned)Answer.Name.FileNameLength, (unsigned)Bytes);
    /* a buffer that the name just fits, and one it does not */
    Status = Query(Class, Path, Folder, Drive, Bytes);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Information == Header + Bytes, "line %d: an exact buffer: %x", Line,
                   (unsigned)Status);
    Status = Query(Class, Path, Folder, Drive, Bytes - sizeof(WCHAR));
    HOST_CHECK_MSG(Status == STATUS_BUFFER_OVERFLOW && Answer.Name.FileNameLength == Bytes &&
                   Information == Header + Bytes - sizeof(WCHAR) &&
                   memcmp(Answer.Name.FileName, Expected, Bytes - sizeof(WCHAR)) == 0 &&
                   *(PWCHAR)((PUCHAR)Answer.Name.FileName + Bytes - sizeof(WCHAR)) == 0xCCCC,
                   "line %d: a small buffer: %x, %u bytes", Line, (unsigned)Status, (unsigned)Answer.Name.FileNameLength);
}

/* A server without file numbers: the same name has the same one in every handle, and none tells where the kernel keeps things */
static VOID TestNumbers(VOID)
{
    static const PCWSTR Paths[] = { L"\\a", L"\\b", L"\\ab", L"\\ba", L"\\a\\b", L"\\Sub\\file.txt", L"" };
    LONGLONG Numbers[RTL_NUMBER_OF(Paths)], Again;
    ULONG i, j;

    for (i = 0; i < RTL_NUMBER_OF(Paths); i++)
    {
        HOST_CHECK(Query(FileInternalInformation, Paths[i], FALSE, FALSE, 8) == STATUS_SUCCESS);
        Numbers[i] = ((PFILE_INTERNAL_INFORMATION)&Answer)->IndexNumber.QuadPart;
        HOST_CHECK_MSG(Numbers[i] != (LONGLONG)(ULONG_PTR)AskedFcb, "path %u: the number is a kernel address", (unsigned)i);
        for (j = 0; j < i; j++)
            HOST_CHECK_MSG(Numbers[i] != Numbers[j], "paths %u and %u have one number", (unsigned)i, (unsigned)j);
    }
    HOST_CHECK(Query(FileInternalInformation, L"\\SUB\\FILE.TXT", FALSE, FALSE, 8) == STATUS_SUCCESS);
    Again = ((PFILE_INTERNAL_INFORMATION)&Answer)->IndexNumber.QuadPart;
    HOST_CHECK(Again == Numbers[5]);
}

int main(void)
{
    Check(__LINE__, FileNameInformation, L"\\Sub\\file.txt", FALSE, FALSE, L"\\nas\\data\\Sub\\file.txt");
    Check(__LINE__, FileNameInformation, L"\\Sub", TRUE, FALSE, L"\\nas\\data\\Sub");
    Check(__LINE__, FileNameInformation, L"\\sub\\file.txt", FALSE, TRUE, L"\\nas\\data\\sub\\file.txt");

    Check(__LINE__, FileNameInformation, L"", TRUE, FALSE, L"\\nas\\data");
    Check(__LINE__, FileNameInformation, L"\\sub", TRUE, TRUE, L"\\nas\\data\\sub");
    /* a folder keeps the backslash that it was opened with */
    Opened = L"\\nas\\data\\Sub\\";
    Check(__LINE__, FileNameInformation, L"\\Sub", TRUE, FALSE, L"\\nas\\data\\Sub\\");
    Check(__LINE__, FileNameInformation, L"", TRUE, FALSE, L"\\nas\\data\\");
    ServerName = L"sub";
    Check(__LINE__, FileNormalizedNameInformation, L"\\Sub", TRUE, FALSE, L"\\nas\\data\\sub");
    Opened = NULL;

    ServerName = L"sub\\file.txt";
    Check(__LINE__, FileNormalizedNameInformation, L"\\SUB\\FILE.TXT", FALSE, FALSE, L"\\nas\\data\\sub\\file.txt");
    Check(__LINE__, FileNormalizedNameInformation, L"\\SUB\\FILE.TXT", FALSE, TRUE, L"\\nas\\data\\sub\\file.txt");
    ServerName = L"\\sub";
    Check(__LINE__, FileNormalizedNameInformation, L"\\SUB", TRUE, FALSE, L"\\nas\\data\\sub");
    ServerName = L"";
    Check(__LINE__, FileNormalizedNameInformation, L"", TRUE, FALSE, L"\\nas\\data");

    /* a server that says more than it sent, or half a character */
    ServerName = L"sub";
    ServerLength = 0x7FFFFFF0;
    HOST_CHECK(Query(FileNormalizedNameInformation, L"\\SUB", TRUE, FALSE, 400) == STATUS_INVALID_NETWORK_RESPONSE);
    ServerLength = 5;
    HOST_CHECK(Query(FileNormalizedNameInformation, L"\\SUB", TRUE, FALSE, 400) == STATUS_INVALID_NETWORK_RESPONSE);
    ServerLength = 0;
    /* one that does not know the question */
    ServerStatus = STATUS_NOT_SUPPORTED;
    HOST_CHECK(Query(FileNormalizedNameInformation, L"\\SUB", TRUE, FALSE, 400) == STATUS_NOT_SUPPORTED);
    TestNumbers();
    return HOST_CHECK_DONE();
}
