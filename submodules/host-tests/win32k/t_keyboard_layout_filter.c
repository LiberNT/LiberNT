/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify layout cycling includes same-language and different-language layouts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/user/ntuser/keyboard.c"
#include <hostrt.h>

int main(void)
{
    KL Layouts[4] = {0};
    UINT Index;
    PKL US = &Layouts[0], Dvorak = &Layouts[1], Unloaded = &Layouts[2], French = &Layouts[3];

    US->hkl = (HKL)(ULONG_PTR)0x04090409;
    Dvorak->hkl = (HKL)(ULONG_PTR)0xf0020409;
    Unloaded->hkl = (HKL)(ULONG_PTR)0x04070407;
    Unloaded->dwKL_Flags = KL_UNLOAD;
    French->hkl = (HKL)(ULONG_PTR)0x040c040c;
    for (Index = 0; Index < ARRAYSIZE(Layouts); ++Index)
    {
        Layouts[Index].pklNext = &Layouts[(Index + 1) % ARRAYSIZE(Layouts)];
        Layouts[Index].pklPrev = &Layouts[(Index + ARRAYSIZE(Layouts) - 1) % ARRAYSIZE(Layouts)];
    }

    HOST_CHECK_MSG(IntGetNextKL(US, TRUE, KeyboardLayoutAnyLanguage) == Dvorak,
                   "forward cycling skipped a different layout of the current language");
    HOST_CHECK_MSG(IntGetNextKL(Dvorak, FALSE, KeyboardLayoutAnyLanguage) == US,
                   "backward cycling skipped a different layout of the current language");
    HOST_CHECK_MSG(IntGetNextKL(Dvorak, TRUE, KeyboardLayoutAnyLanguage) == French,
                   "forward cycling did not skip the unloaded layout");
    HOST_CHECK_MSG(IntGetNextKL(US, FALSE, KeyboardLayoutAnyLanguage) == French,
                   "backward cycling did not wrap to the last active layout");
    HOST_CHECK_MSG(IntGetNextKL(US, TRUE, KeyboardLayoutOtherLanguages) == French,
                   "language-only cycling selected a layout of the current language");
    HOST_CHECK_MSG(IntGetNextKL(US, TRUE, KeyboardLayoutSameLanguage) == Dvorak,
                   "same-language cycling did not reach the other English layout");
    return HOST_CHECK_DONE();
}
