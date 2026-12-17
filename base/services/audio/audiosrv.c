/*
 * PROJECT:     LiberNT Audio Services
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Audio service
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "audioservice.h"

const WCHAR AudioServiceName[] = L"Audiosrv";

/* TODO: Host the sound engine here; until then mmdevapi runs it in every program that plays or records */
DWORD
AudioServiceStart(VOID)
{
    return NO_ERROR;
}

VOID
AudioServiceStop(VOID)
{
}
