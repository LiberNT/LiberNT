/*
 * PROJECT:     LiberNT Management Infrastructure
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Helpers shared by the parts of the client
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "mi_private.h"

MI_Type MiTypeFromCim(CIMTYPE Type);
MI_Instance *MiCreateInstance(const MI_Char *ClassName);

MI_Char *MiStatusText(HRESULT Status);
MI_Instance *MiCreateClientError(HRESULT Status, MI_Result Result, const MI_Char *Message);
MI_Instance *MiCreateServerError(HRESULT Status, MI_Result Result, const MI_Char *NameSpace, const MI_Char *Call,
                                 const MI_Char *Parameter);
