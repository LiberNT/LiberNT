/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Calls of undocumented interface methods by their place in the function table
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define METHOD(Object, Slot, ...) \
    ((HRESULT (STDMETHODCALLTYPE *)(void *, ##__VA_ARGS__))(*(void ***)(Object))[Slot])
#define TYPE(Value) __typeof__(Value)

#define CALL0(Object, Slot) METHOD(Object, Slot)(Object)
#define CALL1(Object, Slot, A) METHOD(Object, Slot, TYPE(A))(Object, A)
#define CALL2(Object, Slot, A, B) METHOD(Object, Slot, TYPE(A), TYPE(B))(Object, A, B)
#define CALL3(Object, Slot, A, B, C) METHOD(Object, Slot, TYPE(A), TYPE(B), TYPE(C))(Object, A, B, C)
#define CALL4(Object, Slot, A, B, C, D) \
    METHOD(Object, Slot, TYPE(A), TYPE(B), TYPE(C), TYPE(D))(Object, A, B, C, D)
#define CALL5(Object, Slot, A, B, C, D, E) \
    METHOD(Object, Slot, TYPE(A), TYPE(B), TYPE(C), TYPE(D), TYPE(E))(Object, A, B, C, D, E)

#define SELECT_CALL(Slot, A, B, C, D, E, Name, ...) Name
#define CALL(Object, Slot, ...) \
    SELECT_CALL(Slot, ##__VA_ARGS__, CALL5, CALL4, CALL3, CALL2, CALL1, CALL0)(Object, Slot, ##__VA_ARGS__)
