/*
 * PROJECT:     LiberNT DDK
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Base class and macros for aggregatable kernel-mode COM objects
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef _STDUNK_H_
#define _STDUNK_H_

#include <punknown.h>

DECLARE_INTERFACE(INonDelegatingUnknown)
{
    STDMETHOD_(NTSTATUS, NonDelegatingQueryInterface)(THIS_ _In_ REFIID InterfaceId, _COM_Outptr_ PVOID *Interface) PURE;
    STDMETHOD_(ULONG, NonDelegatingAddRef)(THIS) PURE;
    STDMETHOD_(ULONG, NonDelegatingRelease)(THIS) PURE;
};

typedef INonDelegatingUnknown *PNONDELEGATINGUNKNOWN;

#ifdef __cplusplus

/* The object's own unknown has the layout of IUnknown: it is the outer unknown of an object nobody aggregates */
class CUnknown : public INonDelegatingUnknown
{
private:
    LONG m_ReferenceCount;
    PUNKNOWN m_OuterUnknown;

public:
    CUnknown(_In_opt_ PUNKNOWN OuterUnknown);
    virtual ~CUnknown();

    PUNKNOWN GetOuterUnknown()
    {
        return m_OuterUnknown;
    }

    STDMETHODIMP_(NTSTATUS) NonDelegatingQueryInterface(_In_ REFIID InterfaceId, _COM_Outptr_ PVOID *Interface);
    STDMETHODIMP_(ULONG) NonDelegatingAddRef();
    STDMETHODIMP_(ULONG) NonDelegatingRelease();
};

#define DECLARE_STD_UNKNOWN() \
    STDMETHODIMP_(NTSTATUS) NonDelegatingQueryInterface(_In_ REFIID InterfaceId, _COM_Outptr_ PVOID *Interface); \
    STDMETHODIMP_(NTSTATUS) QueryInterface(_In_ REFIID InterfaceId, _COM_Outptr_ PVOID *Interface) \
    { \
        return GetOuterUnknown()->QueryInterface(InterfaceId, Interface); \
    } \
    STDMETHODIMP_(ULONG) AddRef() \
    { \
        return GetOuterUnknown()->AddRef(); \
    } \
    STDMETHODIMP_(ULONG) Release() \
    { \
        return GetOuterUnknown()->Release(); \
    }

#define DEFINE_STD_CONSTRUCTOR(Class) \
    Class(_In_opt_ PUNKNOWN OuterUnknown) : CUnknown(OuterUnknown) \
    { \
    }

#define QICAST(Type) PVOID((Type)(this))
#define QICASTUNKNOWN(Type) PVOID(PUNKNOWN((Type)(this)))

/* These end a creation function: they return its status */
#define STD_CREATE_BODY_WITH_TAG_(Class, Unknown, OuterUnknown, PoolType, Tag, Base) \
    Class *NewObject = new(PoolType, Tag) Class(OuterUnknown); \
    if (NewObject == NULL) \
        return STATUS_INSUFFICIENT_RESOURCES; \
    *(Unknown) = PUNKNOWN((Base)(NewObject)); \
    (*(Unknown))->AddRef(); \
    return STATUS_SUCCESS

#define STD_CREATE_BODY_WITH_TAG(Class, Unknown, OuterUnknown, PoolType, Tag) \
    STD_CREATE_BODY_WITH_TAG_(Class, Unknown, OuterUnknown, PoolType, Tag, PUNKNOWN)

#define STD_CREATE_BODY_(Class, Unknown, OuterUnknown, PoolType, Base) \
    STD_CREATE_BODY_WITH_TAG_(Class, Unknown, OuterUnknown, PoolType, 'rCcP', Base)

#define STD_CREATE_BODY(Class, Unknown, OuterUnknown, PoolType) \
    STD_CREATE_BODY_(Class, Unknown, OuterUnknown, PoolType, PUNKNOWN)

#ifndef _NEW_DELETE_OPERATORS_
#define _NEW_DELETE_OPERATORS_

#define STDUNK_POOL_TAG 'wNcP'

_When_((PoolType & NonPagedPoolMustSucceed) != 0, __drv_reportError("Must succeed pool allocations are forbidden"))
inline PVOID __cdecl operator new(size_t Size, POOL_TYPE PoolType, ULONG Tag) noexcept
{
    PVOID Memory = ExAllocatePoolWithTag(PoolType, Size, Tag);

    if (Memory != NULL)
        RtlZeroMemory(Memory, Size);
    return Memory;
}

inline PVOID __cdecl operator new(size_t Size, POOL_TYPE PoolType) noexcept
{
    return operator new(Size, PoolType, STDUNK_POOL_TAG);
}

inline void __cdecl operator delete(PVOID Memory) noexcept
{
    if (Memory != NULL)
        ExFreePool(Memory);
}

inline void __cdecl operator delete(PVOID Memory, ULONG Tag) noexcept
{
    if (Memory != NULL)
        ExFreePoolWithTag(Memory, Tag);
}

inline void __cdecl operator delete(PVOID Memory, size_t Size) noexcept
{
    UNREFERENCED_PARAMETER(Size);
    operator delete(Memory);
}

inline void __cdecl operator delete[](PVOID Memory) noexcept
{
    operator delete(Memory);
}

inline void __cdecl operator delete[](PVOID Memory, size_t Size) noexcept
{
    UNREFERENCED_PARAMETER(Size);
    operator delete(Memory);
}

#endif /* _NEW_DELETE_OPERATORS_ */

#endif /* __cplusplus */

#endif /* _STDUNK_H_ */
