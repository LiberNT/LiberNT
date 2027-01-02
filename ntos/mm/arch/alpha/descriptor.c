/* SPDX-License-Identifier: GPL-3.0-only */
#include "hardware.h"
#include <mm/include/miarchcheck.h>

MI_ARCH_DESCRIPTOR MiAlphaDescriptor =
{
    .ArchId = MI_ARCH_ID_VALUE, .Name = MI_ARCH_NAME,
    .PagingLevels = 3, .VirtualAddressBits = 43, .PhysicalAddressBits = 41, .PteBytes = 8,
    .PageSize = 8192, .PageShift = 13, .LargePageSize = 0, .LargePageLevel = 1,
    .Level = {{13, 10, 1023, 1024, 1}, {23, 10, 1023, 1024, 1}, {33, 10, 1023, 1024, 1}},
    .UserAddressStart = 0x10000ULL, .UserAddressEnd = (1ULL << 42) - 1,
    /* ntinit derives MmSystemRangeStart from this value. Include KSEG in
     * kernel classification, but reserve it from translated allocation. */
    .SystemAddressStart = MI_ALPHA_KSEG, .SystemAddressEnd = MI_ALPHA_VPTB - 1,
    .HasRecursiveMap = TRUE, .HasHardwareDirtyBit = FALSE, .HasHardwareAccessedBit = FALSE,
    .RequiresBreakBeforeMake = FALSE, .RequiresExplicitIcacheSync = TRUE,
    .HasCoherentDcache = TRUE, .HasAsidTagging = FALSE, .HasExecuteNever = TRUE,
    .HasGlobalPages = TRUE, .SupportsLargePages = FALSE,
    .SystemReservedEnd = ALPHA_SHARED_DATA_VA + 8192, .SharedUserDataReadOnly = TRUE,
    .SupportsEcCode = FALSE, .DirectFrameCount = MI_ALPHA_DIRECT_RAM_BYTES >> 13,
    .PrefersRegionRotation = FALSE
};

const MI_ARCH_DESCRIPTOR *MiArchDescribe(VOID)
{
    return &MiAlphaDescriptor;
}
