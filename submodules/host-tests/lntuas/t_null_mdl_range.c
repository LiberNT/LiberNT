/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The UAS data-MDL builder must range-check a null-VA original MDL without null-base pointer arithmetic
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * StorPort can hand down an SRB whose original MDL was built over locked
 * pages and carries a null virtual address. The containment test of the SRB
 * data buffer against the original MDL range then performs pointer arithmetic
 * on a null base, which is undefined behavior (ISO C 6.5.6) and which the
 * kernel UBSan instrumentation reports at uas.c. The comparison has to use
 * the address values. Built with -fsanitize=undefined: the run aborts on the
 * unfixed arithmetic.
 */

#include <stdarg.h>
#include "drivers/usb/lntuas/uas.c"
#include <hostrt.h>

static ULONG OriginalMdlBuffer[16];
static UCHAR TaskBuffer[4096];
static ULONG BuildNonPaged;
static ULONG BuildPartial;

ULONG NTAPI StorPortExtendedFunction(STORPORT_FUNCTION_CODE FunctionCode, PVOID Adapter, ...)
{
    va_list Arguments;
    PSCSI_REQUEST_BLOCK Srb;
    PMDL *Mdl;

    (void)Adapter;
    va_start(Arguments, Adapter);
    if (FunctionCode == ExtFunctionGetOriginalMdl)
    {
        Srb = va_arg(Arguments, PSCSI_REQUEST_BLOCK);
        Mdl = va_arg(Arguments, PMDL *);
        (void)Srb;
        *Mdl = (PMDL)OriginalMdlBuffer;
        va_end(Arguments);
        return STOR_STATUS_SUCCESS;
    }
    va_end(Arguments);
    return STOR_STATUS_NOT_IMPLEMENTED;
}

VOID NTAPI IoBuildPartialMdl(PMDL SourceMdl, PMDL TargetMdl, PVOID VirtualAddress, ULONG Length)
{
    (void)SourceMdl;
    (void)TargetMdl;
    (void)VirtualAddress;
    (void)Length;
    BuildPartial++;
}

VOID MmBuildMdlForNonPagedPool(PMDL Mdl)
{
    (void)Mdl;
    BuildNonPaged++;
}

int main(void)
{
    static UAS_TASK Task;
    static SCSI_REQUEST_BLOCK Srb;
    PMDL Mdl;
    BOOLEAN Owned;

    /* The original MDL over locked pages: null virtual address */
    MmInitializeMdl((PMDL)OriginalMdlBuffer, NULL, sizeof(TaskBuffer));

    RtlZeroMemory(&Task, sizeof(Task));
    RtlZeroMemory(&Srb, sizeof(Srb));
    Task.Srb = &Srb;
    Srb.DataBuffer = TaskBuffer;
    Srb.DataTransferLength = sizeof(TaskBuffer);

    /* A system-space buffer outside the null-based original range builds a private MDL */
    BuildNonPaged = 0;
    BuildPartial = 0;
    Mdl = UasBuildDataMdl(&Task, &Owned);
    HOST_CHECK(Mdl != NULL);
    HOST_CHECK(Owned == TRUE);
    HOST_CHECK(BuildNonPaged == 1 && BuildPartial == 0);

    /* A buffer matching the original start reuses the original MDL */
    Srb.DataBuffer = NULL;
    Mdl = UasBuildDataMdl(&Task, &Owned);
    HOST_CHECK(Mdl == (PMDL)OriginalMdlBuffer);
    HOST_CHECK(Owned == FALSE);

    return HOST_CHECK_DONE();
}
