/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Calls to undeclared interfaces by slot, with the convention of the architecture
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define TYPES0(Object)
#define TYPES1(Object, A) , __typeof__(A)
#define TYPES2(Object, A, B) TYPES1(Object, A), __typeof__(B)
#define TYPES3(Object, A, B, C) TYPES2(Object, A, B), __typeof__(C)
#define TYPES4(Object, A, B, C, D) TYPES3(Object, A, B, C), __typeof__(D)
#define TYPES5(Object, A, B, C, D, E) TYPES4(Object, A, B, C, D), __typeof__(E)
#define PICK_TYPES(Object, A, B, C, D, E, Types, ...) Types
#define CALL(Object, Slot, ...) \
    ((HRESULT (STDMETHODCALLTYPE *)(void * PICK_TYPES(Object, ##__VA_ARGS__, TYPES5, TYPES4, TYPES3, TYPES2, TYPES1, TYPES0)(Object, ##__VA_ARGS__)))\
     (*(void ***)(Object))[Slot])(Object, ##__VA_ARGS__)
