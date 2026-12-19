/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the native processor architecture published in shared data
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "precomp.h"

START_TEST(NativeProcessorArchitecture)
{
    SYSTEM_PROCESSOR_INFORMATION Processor;
    NTSTATUS Status;
    USHORT SharedArchitecture;

    Status = RtlGetNativeSystemInformation(SystemProcessorInformation, &Processor,
                                           sizeof(Processor), NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    SharedArchitecture = SharedUserData->NativeProcessorArchitecture;
    trace("Native processor architecture %u, shared architecture %u\n",
          Processor.ProcessorArchitecture, SharedArchitecture);
    ok(SharedArchitecture == Processor.ProcessorArchitecture,
       "Shared architecture is %u, expected %u\n",
       SharedArchitecture, Processor.ProcessorArchitecture);
}
