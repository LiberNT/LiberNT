/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the busy retry windows and spread among simultaneous jobs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include "../../../subsystems/win/win32k/printing/monitors/ippmon/retry.h"

int main(void)
{
    unsigned int Attempt, Request, Delay;
    for (Attempt = 0; Attempt < 32; ++Attempt)
    {
        unsigned int Minimum = Attempt == 0 ? 1000 : Attempt == 1 ? 2000 : 4000;
        unsigned int Seen[8000] = {0};
        unsigned int Distinct = 0;

        for (Request = 1; Request <= 128; ++Request)
        {
            Delay = IppMonBusyDelay(Attempt, 1234u ^ (Request * 2654435761u));
            if (Delay < Minimum || Delay >= 2 * Minimum)
                return 1;
            if (!Seen[Delay]++)
                ++Distinct;
        }
        if (Distinct < 100)
            return 2;
    }
    return 0;
}
