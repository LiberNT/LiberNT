/*
 * PROJECT:     LiberNT OLE Automation
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Marshal Automation arguments for the LoongArch64 LP64D calling convention
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>
#include <string.h>
#include "../precomp.h"

extern void invoke_method(void *func, DWORD_PTR *slots, SIZE_T count, DWORD_PTR *fp);

HRESULT WINAPI DispCallFunc(void *instance, ULONG_PTR offset, CALLCONV cc, VARTYPE ret_type,
                            UINT count, VARTYPE *types, VARIANTARG **vargs, VARIANT *result)
{
    DWORD_PTR fp[8] = {0}, *slots;
    SIZE_T used = 0, floats = 0, capacity;
    VARIANT *copies;
    void *func;
    UINT i;

    if ((cc != CC_STDCALL && cc != CC_CDECL) || ret_type == VT_HRESULT)
        return E_INVALIDARG;

    capacity = max(8, 2 + 2 * (SIZE_T)count);
    slots = calloc(1, capacity * sizeof(*slots) + count * sizeof(*copies));
    if (!slots) return E_OUTOFMEMORY;
    copies = (VARIANT *)(slots + capacity);

    if (ret_type == VT_VARIANT) slots[used++] = (DWORD_PTR)result;
    if (instance)
    {
        func = (*(void ***)instance)[offset / sizeof(void *)];
        slots[used++] = (DWORD_PTR)instance;
    }
    else func = (void *)offset;

    for (i = 0; i < count; i++)
    {
        VARIANT *arg = vargs[i];
        DWORD_PTR value;

        switch (types[i])
        {
        case VT_I1: value = (LONG_PTR)V_I1(arg); break;
        case VT_UI1: value = V_UI1(arg); break;
        case VT_I2: value = (LONG_PTR)V_I2(arg); break;
        case VT_UI2: value = V_UI2(arg); break;
        case VT_BOOL: value = (LONG_PTR)V_BOOL(arg); break;
        case VT_I4:
        case VT_UI4:
        case VT_INT:
        case VT_UINT:
        case VT_ERROR:
        case VT_HRESULT:
            value = (LONG_PTR)V_I4(arg);
            break;
        case VT_R4:
        case VT_R8:
        case VT_DATE:
            value = types[i] == VT_R4 ? V_UI4(arg) : V_UI8(arg);
            if (floats < 8)
            {
                fp[floats++] = value;
                continue;
            }
            break;
        case VT_DECIMAL:
            memcpy(slots + used, &V_DECIMAL(arg), sizeof(DECIMAL));
            used += 2;
            continue;
        case VT_VARIANT:
            *copies = *arg;
            value = (DWORD_PTR)copies++;
            break;
        default:
            value = V_UI8(arg);
            break;
        }
        slots[used++] = value;
    }

    invoke_method(func, slots, used, fp);
    switch (ret_type)
    {
    case VT_VARIANT:
        break;
    case VT_DECIMAL:
        memcpy(&V_DECIMAL(result), slots, sizeof(DECIMAL));
        break;
    case VT_R4:
        V_UI4(result) = (DWORD)fp[0];
        break;
    case VT_R8:
    case VT_DATE:
        V_UI8(result) = fp[0];
        break;
    default:
        V_UI8(result) = slots[0];
        break;
    }
    if (ret_type != VT_VARIANT) V_VT(result) = ret_type;
    free(slots);
    return S_OK;
}
