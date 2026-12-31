/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Call a method of a COM object by its place in the function table
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* A variadic function cannot be stdcall, so each call names the types of its arguments */
#define SLOT_TYPE(Value) __typeof__((void)0, (Value))
#define SLOT_FUNCTION(Object, Slot, ...) ((HRESULT (STDMETHODCALLTYPE *)(__VA_ARGS__))(*(void ***)(Object))[Slot])
#define CALL0(Object, Slot) \
    SLOT_FUNCTION(Object, Slot, void *)(Object)
#define CALL1(Object, Slot, A1) \
    SLOT_FUNCTION(Object, Slot, void *, SLOT_TYPE(A1))(Object, A1)
#define CALL2(Object, Slot, A1, A2) \
    SLOT_FUNCTION(Object, Slot, void *, SLOT_TYPE(A1), SLOT_TYPE(A2))(Object, A1, A2)
#define CALL3(Object, Slot, A1, A2, A3) \
    SLOT_FUNCTION(Object, Slot, void *, SLOT_TYPE(A1), SLOT_TYPE(A2), SLOT_TYPE(A3))(Object, A1, A2, A3)
#define CALL4(Object, Slot, A1, A2, A3, A4) \
    SLOT_FUNCTION(Object, Slot, void *, SLOT_TYPE(A1), SLOT_TYPE(A2), SLOT_TYPE(A3), SLOT_TYPE(A4))(Object, A1, A2, A3, A4)
#define CALL5(Object, Slot, A1, A2, A3, A4, A5) \
    SLOT_FUNCTION(Object, Slot, void *, SLOT_TYPE(A1), SLOT_TYPE(A2), SLOT_TYPE(A3), SLOT_TYPE(A4), SLOT_TYPE(A5))(Object, A1, A2, A3, A4, A5)
#define CALL_PICK(A0, A1, A2, A3, A4, A5, Name, ...) Name
#define CALL(Object, Slot, ...) \
    CALL_PICK(0, ##__VA_ARGS__, CALL5, CALL4, CALL3, CALL2, CALL1, CALL0)(Object, Slot, ##__VA_ARGS__)
