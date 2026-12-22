/*
 * PROJECT:     LiberNT DDK
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     COM objects of kernel streaming drivers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef _KCOM_
#define _KCOM_

#ifndef _KS_
#error ks.h has to be included in front of this header
#endif

#define KOSTRING_CreateObject L"{72CF721C-525A-11D1-9AA1-00A0C9223196}"
#define STATIC_KoCreateObject \
    0x72CF721CL, 0x525A, 0x11D1, { 0x9A, 0xA1, 0x00, 0xA0, 0xC9, 0x22, 0x31, 0x96 }
DEFINE_GUIDSTRUCT("72CF721C-525A-11D1-9AA1-00A0C9223196", KoCreateObject);

#define STATIC_IID_IKoInitializeParentDeviceObject \
    0x21B36996L, 0x8DE3, 0x11D1, { 0x8A, 0xE0, 0x00, 0xA0, 0xC9, 0x22, 0x31, 0x96 }
DEFINE_GUIDEX(IID_IKoInitializeParentDeviceObject);

#ifndef CLSCTX_KERNEL_SERVER
#define CLSCTX_KERNEL_SERVER 0x200
#endif

#ifdef _COMDDK_
#define COMDDKAPI
#else
#define COMDDKAPI DECLSPEC_IMPORT
#endif

#ifndef COMDDKMETHOD
#define COMDDKMETHOD COMDDKAPI
#endif

#undef INTERFACE
#define INTERFACE INonDelegatedUnknown
DECLARE_INTERFACE(INonDelegatedUnknown)
{
    STDMETHOD(NonDelegatedQueryInterface)(THIS_ _In_ REFIID InterfaceId, _Outptr_result_maybenull_ PVOID *Interface) PURE;
    STDMETHOD_(ULONG, NonDelegatedAddRef)(THIS) PURE;
    STDMETHOD_(ULONG, NonDelegatedRelease)(THIS) PURE;
};

#undef INTERFACE
#define INTERFACE IIndirectedUnknown
DECLARE_INTERFACE(IIndirectedUnknown)
{
    STDMETHOD(IndirectedQueryInterface)(THIS_ _In_ REFIID InterfaceId, _Outptr_result_maybenull_ PVOID *Interface) PURE;
    STDMETHOD_(ULONG, IndirectedAddRef)(THIS) PURE;
    STDMETHOD_(ULONG, IndirectedRelease)(THIS) PURE;
};

#undef INTERFACE
#define INTERFACE IKoInitializeParentDeviceObject
DECLARE_INTERFACE_(IKoInitializeParentDeviceObject, IUnknown)
{
    STDMETHOD(QueryInterface)(THIS_ _In_ REFIID InterfaceId, _Outptr_ PVOID *Interface) PURE;
    STDMETHOD_(ULONG, AddRef)(THIS) PURE;
    STDMETHOD_(ULONG, Release)(THIS) PURE;
    STDMETHOD(SetParentDeviceObject)(THIS_ _In_ PDEVICE_OBJECT ParentDeviceObject) PURE;
};
#undef INTERFACE

#ifdef __cplusplus

/* Its methods are in ks.sys, so the order of the members and of the bases belongs to the binary interface */
class CBaseUnknown : public INonDelegatedUnknown, public IIndirectedUnknown
{
protected:
    LONG m_RefCount;

private:
    BOOLEAN m_UsingClassId;
    CLSID m_ClassId;

protected:
    IUnknown *m_UnknownOuter;

public:
    COMDDKMETHOD CBaseUnknown(_In_ REFCLSID ClassId, _In_opt_ IUnknown *UnknownOuter = NULL);
    COMDDKMETHOD CBaseUnknown(_In_opt_ IUnknown *UnknownOuter = NULL);
    COMDDKMETHOD virtual ~CBaseUnknown();

    COMDDKMETHOD STDMETHODIMP_(ULONG) NonDelegatedAddRef();
    COMDDKMETHOD STDMETHODIMP_(ULONG) NonDelegatedRelease();
    COMDDKMETHOD STDMETHODIMP NonDelegatedQueryInterface(_In_ REFIID InterfaceId, _Outptr_result_maybenull_ PVOID *Interface);

    COMDDKMETHOD STDMETHODIMP_(ULONG) IndirectedAddRef();
    COMDDKMETHOD STDMETHODIMP_(ULONG) IndirectedRelease();
    COMDDKMETHOD STDMETHODIMP IndirectedQueryInterface(_In_ REFIID InterfaceId, _Outptr_result_maybenull_ PVOID *Interface);
};

#ifndef DEFINE_ABSTRACT_UNKNOWN
#define DEFINE_ABSTRACT_UNKNOWN() \
    STDMETHOD(QueryInterface)(THIS_ _In_ REFIID InterfaceId, _COM_Outptr_ PVOID *Interface) PURE; \
    STDMETHOD_(ULONG, AddRef)(THIS) PURE; \
    STDMETHOD_(ULONG, Release)(THIS) PURE;
#endif

#define DEFINE_STD_UNKNOWN() \
    STDMETHODIMP NonDelegatedQueryInterface(_In_ REFIID InterfaceId, _Outptr_result_maybenull_ PVOID *Interface); \
    STDMETHODIMP QueryInterface(_In_ REFIID InterfaceId, _Outptr_result_maybenull_ PVOID *Interface); \
    STDMETHODIMP_(ULONG) AddRef(); \
    STDMETHODIMP_(ULONG) Release();

#define IMPLEMENT_STD_UNKNOWN(Class) \
    STDMETHODIMP Class::QueryInterface(_In_ REFIID InterfaceId, _Outptr_result_maybenull_ PVOID *Interface) \
    { \
        return m_UnknownOuter->QueryInterface(InterfaceId, Interface); \
    } \
    STDMETHODIMP_(ULONG) Class::AddRef() \
    { \
        return m_UnknownOuter->AddRef(); \
    } \
    STDMETHODIMP_(ULONG) Class::Release() \
    { \
        return m_UnknownOuter->Release(); \
    }

extern "C"
{
#endif

typedef NTSTATUS
(NTAPI *KoCreateObjectHandler)(
    _In_ REFCLSID ClassId,
    _In_opt_ IUnknown *UnkOuter,
    _In_ REFIID InterfaceId,
    _Outptr_ PVOID *Interface);

#ifndef __cplusplus
_IRQL_requires_max_(PASSIVE_LEVEL)
COMDDKAPI
void
NTAPI
KoRelease(
    _In_ REFCLSID ClassId);
#endif

_IRQL_requires_max_(PASSIVE_LEVEL)
COMDDKAPI
NTSTATUS
NTAPI
KoCreateInstance(
    _In_ REFCLSID ClassId,
    _In_opt_ IUnknown *UnkOuter,
    _In_ ULONG ClsContext,
    _In_ REFIID InterfaceId,
    _Outptr_ PVOID *Interface);

_IRQL_requires_max_(PASSIVE_LEVEL)
COMDDKAPI
NTSTATUS
NTAPI
KoDriverInitialize(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPathName,
    _In_ KoCreateObjectHandler CreateObjectHandler);

_IRQL_requires_max_(PASSIVE_LEVEL)
COMDDKAPI
NTSTATUS
NTAPI
KoDeviceInitialize(
    _In_ PDEVICE_OBJECT DeviceObject);

#ifdef __cplusplus
}

#ifndef _NEW_DELETE_OPERATORS_
#define _NEW_DELETE_OPERATORS_

/* The memory of a new object is zero */
inline PVOID operator new(size_t Size, POOL_TYPE PoolType, ULONG Tag) noexcept
{
    PVOID Memory = ExAllocatePoolWithTag(PoolType, Size, Tag);

    if (Memory != NULL)
        RtlZeroMemory(Memory, Size);
    return Memory;
}

inline PVOID operator new(size_t Size, POOL_TYPE PoolType) noexcept
{
    return operator new(Size, PoolType, 'wNCK');
}

inline void __cdecl operator delete(PVOID Memory) noexcept
{
    if (Memory != NULL)
        ExFreePool(Memory);
}

#endif /* _NEW_DELETE_OPERATORS_ */
#endif /* __cplusplus */

#endif /* _KCOM_ */
