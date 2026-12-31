/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later
 * PURPOSE:     Check alignment after an odd number of 32-bit WFP conditions
 */

#include "drivers/network/netio/wfp/wfp.h"
#include <hostrt.h>

/* Windows SDK fwpmtypes.h and fwptypes.h. On i386 the largest member
 * of the condition value union is a 32-bit scalar or pointer. */
typedef struct
{
    GUID FieldKey;
    FWP_MATCH_TYPE MatchType;
    FWP_DATA_TYPE Type;
    UINT32 Value;
} CONDITION32;

/* Only the size of the output condition changes. The input is native. */
#define FWPM_FILTER_CONDITION0 CONDITION32
#include "wfp_copy_size.h"
#undef FWPM_FILTER_CONDITION0

int main(void)
{
    WFP_FILTER Filter = {0};
    FWPS_FILTER_CONDITION0 Conditions[3] = {0};
    SIZE_T Base, Expected;
    ULONG Count;

    Filter.Runtime.filterCondition = Conditions;
    Base = WfpFilterCopySize(&Filter);
    HOST_CHECK(Base % sizeof(UINT64) == 0);
    for (Count = 1; Count <= RTL_NUMBER_OF(Conditions); Count++)
    {
        Filter.Runtime.numFilterConditions = Count;
        Conditions[Count - 1].conditionValue.type = FWP_UINT16;
        Expected = Base + ALIGN_UP_BY(Count * sizeof(CONDITION32), sizeof(UINT64));
        HOST_CHECK_MSG(WfpFilterCopySize(&Filter) == Expected, "%lu conditions", (unsigned long)Count);
    }
    Filter.ProviderData.size = 1;
    HOST_CHECK(WfpFilterCopySize(&Filter) == Expected + sizeof(UINT64));
    return HOST_CHECK_DONE();
}
