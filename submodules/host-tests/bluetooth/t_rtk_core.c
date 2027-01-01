/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Select the Bluetooth firmware section by ROM revision and retain legacy patches
 */

#undef NDEBUG
#include "sdk/lib/drivers/rtkbtfw/rtkbtfw.c"
#include <hostrt.h>

/* Two revisions with independent payloads and an empty end section. */
static UCHAR Core[] = {'R', 'T', 'B', 'T', 'C', 'o', 'r', 'e', 0,  1,  2, 3,  4, 5, 6, 7, 2,
                       0,   0,   0,   1,   0,   0,   0,   29,  0,  0,  0, 2,  0, 0, 0, 1, 15,
                       0,   0,   4,   0,   0,   0,   10,  11,  12, 13, 2, 15, 0, 0, 5, 0, 0,
                       0,   20,  21,  22,  23,  24,  8,   0,   0,  0,  0, 0,  0, 0};
static void Reject(const UCHAR *Data, ULONG Size, UCHAR Rom, NTSTATUS Expected)
{
    PUCHAR Patch = Core;
    ULONG Length = 55;
    HOST_CHECK(RtkBtBuildPatch(Data, Size, NULL, 0, Rom, RtkBtBusUsb, &Patch, &Length) == Expected);
    HOST_CHECK(Patch == NULL && Length == 0);
}
int main(void)
{
    UCHAR Legacy[] = {'R', 'e', 'a', 'l', 't', 'e', 'c', 'h', 1, 2, 3, 4, 1, 0,
                      2,   0,   5,   0,   22,  0,   0,   0,   9, 0, 0, 0, 0};
    UCHAR Config[] = {31, 32}, Expected[] = {20, 21, 22, 23, 24, 31, 32};
    UCHAR OldExpected[] = {9, 1, 2, 3, 4, 31, 32};
    PUCHAR Patch;
    ULONG Size;

    HOST_CHECK(RtkBtBuildPatch(Legacy, sizeof(Legacy), Config, 2, 1, RtkBtBusUsb, &Patch, &Size) ==
           STATUS_SUCCESS);
    HOST_CHECK(Size == sizeof(OldExpected) && !memcmp(Patch, OldExpected, Size));
    ExFreePool(Patch);
    HOST_CHECK(RtkBtBuildPatch(Core, sizeof(Core), Config, 2, 1, RtkBtBusUsb, &Patch, &Size) == STATUS_SUCCESS);
    HOST_CHECK(Size == sizeof(Expected) && !memcmp(Patch, Expected, Size));
    ExFreePool(Patch);
    HOST_CHECK(RtkBtBuildPatch(Core, sizeof(Core), NULL, 0, 0, RtkBtBusUsb, &Patch, &Size) == STATUS_SUCCESS);
    HOST_CHECK(Size == 4 && !memcmp(Patch, Core + 40, 4));
    ExFreePool(Patch);
    Reject(Core, sizeof(Core), 2, STATUS_NOT_FOUND);
    for (ULONG i = 0; i < sizeof(Core); ++i)
        Reject(Core, i, 1, STATUS_INVALID_IMAGE_FORMAT);
    Core[24] = 0xff;
    Reject(Core, sizeof(Core), 1, STATUS_INVALID_IMAGE_FORMAT);
    Core[24] = 29;
    Core[51] = 0xff;
    Reject(Core, sizeof(Core), 1, STATUS_INVALID_IMAGE_FORMAT);
    Core[51] = 0;
    Core[44] = 1;
    Reject(Core, sizeof(Core), 0, STATUS_NOT_SUPPORTED);
    Core[44] = 2;
    Core[20] = 3;
    Reject(Core, sizeof(Core), 1, STATUS_NOT_SUPPORTED);
    return HOST_CHECK_DONE();
}
