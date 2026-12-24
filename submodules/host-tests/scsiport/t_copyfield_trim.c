/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     CopyField trimming stays inside the field and returns zero for an all-default field
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/port/scsiport/pdo.c"
#include <hostrt.h>
#include <pseh/pseh2.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

typedef struct _GUARDED_BUFFER {
    PVOID Base;
    SIZE_T Size;
    SIZE_T PageSize;
    PCHAR Buffer;
} GUARDED_BUFFER, *PGUARDED_BUFFER;

static BOOLEAN OpenGuardedBuffer(PGUARDED_BUFFER Guard, CHAR DefaultCharacter)
{
    long PageSize = sysconf(_SC_PAGESIZE);

    if (PageSize <= 0)
        return FALSE;

    Guard->PageSize = (SIZE_T)PageSize;
    Guard->Size = (SIZE_T)0x100000000ULL + 2 * Guard->PageSize;
    Guard->Base = mmap(NULL,
                       Guard->Size,
                       PROT_NONE,
                       MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE,
                       -1,
                       0);
    if (Guard->Base == MAP_FAILED)
        return FALSE;

    if (mprotect(Guard->Base, Guard->PageSize, PROT_READ | PROT_WRITE) != 0)
    {
        munmap(Guard->Base, Guard->Size);
        return FALSE;
    }

    memset(Guard->Base, DefaultCharacter, Guard->PageSize);
    Guard->Buffer = (PCHAR)Guard->Base + 1;
    return TRUE;
}

static VOID CloseGuardedBuffer(PGUARDED_BUFFER Guard)
{
    munmap(Guard->Base, Guard->Size);
}

static ULONG CopyInGuardedBuffer(PUCHAR Name,
                                 ULONG MaxLength,
                                 CHAR DefaultCharacter,
                                 NTSTATUS *Exception)
{
    GUARDED_BUFFER Guard;
    volatile ULONG Result = 0xffffffff;

    *Exception = STATUS_SUCCESS;
    if (!OpenGuardedBuffer(&Guard, DefaultCharacter))
        HostFail("unable to reserve the guarded 4 GiB span");

    _SEH2_TRY
    {
        Result = CopyField(Name, Guard.Buffer, MaxLength, DefaultCharacter, TRUE);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        *Exception = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    CloseGuardedBuffer(&Guard);
    return Result;
}

static VOID CheckAllDefault(PUCHAR Name, ULONG MaxLength, CHAR DefaultCharacter, PCSTR Label)
{
    NTSTATUS Exception;
    ULONG Result = CopyInGuardedBuffer(Name, MaxLength, DefaultCharacter, &Exception);

    HOST_CHECK_MSG(Exception == STATUS_SUCCESS, "%s raised 0x%lx", Label, (unsigned long)Exception);
    HOST_CHECK_MSG(Result == 0, "%s returned %lu", Label, (unsigned long)Result);
}

int main(void)
{
    UCHAR VendorTrim[] = {'A', 'C', 'M', 'E', ' ', ' ', ' ', ' '};
    UCHAR ProductTrim[] = {'V', 'B', 'O', 'X', ' ', 'H', 'A', 'R', 'D', 'D', 'I', 'S', 'K', ' ', ' ', ' '};
    UCHAR RevisionTrim[] = {'1', '.', '0', ' '};
    UCHAR Special[] = {0x01, 0x20, ',', 0x7f, 0x80, 'A', 'z', '0'};
    UCHAR VendorBlank[] = {' ', ' ', ' ', ' ', ' ', ' ', ' ', ' '};
    UCHAR ProductBlank[] = {' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' '};
    UCHAR VendorNulls[] = {0, 0, 0, 0, 0, 0, 0, 0};
    CHAR Out[16];
    ULONG Result;

    HOST_CHECK_MSG(sizeof(ULONG) == 4, "ULONG size is %u", (unsigned int)sizeof(ULONG));

    memset(Out, 0xa5, sizeof(Out));
    Result = CopyField(VendorTrim, Out, 8, '_', TRUE);
    HOST_CHECK_MSG(Result == 4, "trimmed vendor length is %lu", (unsigned long)Result);
    HOST_CHECK_MSG(memcmp(Out, "ACME", 4) == 0, "trimmed vendor bytes are %.4s", Out);

    memset(Out, 0xa5, sizeof(Out));
    Result = CopyField(ProductTrim, Out, 16, '_', TRUE);
    HOST_CHECK_MSG(Result == 13, "trimmed product length is %lu", (unsigned long)Result);
    HOST_CHECK_MSG(memcmp(Out, "VBOX_HARDDISK", 13) == 0, "trimmed product bytes are %.13s", Out);

    memset(Out, 0xa5, sizeof(Out));
    Result = CopyField(RevisionTrim, Out, 4, '_', TRUE);
    HOST_CHECK_MSG(Result == 3, "trimmed revision length is %lu", (unsigned long)Result);
    HOST_CHECK_MSG(memcmp(Out, "1.0", 3) == 0, "trimmed revision bytes are %.3s", Out);

    memset(Out, 0xa5, sizeof(Out));
    Result = CopyField(Special, Out, 8, '_', FALSE);
    HOST_CHECK_MSG(Result == 8, "untrimmed special length is %lu", (unsigned long)Result);
    HOST_CHECK_MSG(memcmp(Out, "_____Az0", 8) == 0, "special bytes are %.8s", Out);

    memset(Out, 0xa5, sizeof(Out));
    Result = CopyField(ProductTrim, Out, 16, '_', FALSE);
    HOST_CHECK_MSG(Result == 16, "untrimmed product length is %lu", (unsigned long)Result);
    HOST_CHECK_MSG(Out[13] == '_' && Out[14] == '_' && Out[15] == '_',
                   "untrimmed padding is %02x %02x %02x", (UCHAR)Out[13], (UCHAR)Out[14], (UCHAR)Out[15]);

    CheckAllDefault(VendorBlank, 8, ' ', "all-space vendor");
    CheckAllDefault(ProductBlank, 16, '_', "all-space product");
    CheckAllDefault(VendorNulls, 8, '_', "all-null vendor");
    CheckAllDefault(VendorBlank, 0, '_', "zero-length field");

    {
        int CheckResult = HOST_CHECK_DONE();
        if (!CheckResult)
            puts("PASS: CopyField trimming stays inside the field and returns zero for an all-default field");
        return CheckResult;
    }
}
