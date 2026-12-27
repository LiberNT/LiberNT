/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     COM objects of ks.sys, and clients that an AVStream object aggregates
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <punknown.h>
#include "KsAv.h"
#include <stdunk.h>

static const GUID OwnClass = { 0x1a5b7c21, 0x6d40, 0x4f0e, { 0x8b, 0x33, 0x5d, 0x2a, 0x91, 0xc7, 0x06, 0xe8 } };
static const GUID OwnInterface = { 0x1a5b7c22, 0x6d40, 0x4f0e, { 0x8b, 0x33, 0x5d, 0x2a, 0x91, 0xc7, 0x06, 0xe8 } };
static const GUID UnknownId = { 0x00000000, 0x0000, 0x0000, { 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };

PVOID
__cdecl
operator new(
    size_t Size,
    POOL_TYPE PoolType,
    ULONG Tag) noexcept;

/* ---- CBaseUnknown, as a driver from a compiler with the C++ conventions of Windows sees it ---- */

#ifdef _M_IX86
#define BASE_CALL __thiscall
#define BASE_CONSTRUCT       "??0CBaseUnknown@@QAE@PAUIUnknown@@@Z"
#define BASE_CONSTRUCT_CLASS "??0CBaseUnknown@@QAE@ABU_GUID@@PAUIUnknown@@@Z"
#elif defined(_M_ARM)
#define BASE_CALL
#define BASE_CONSTRUCT       "??0CBaseUnknown@@QAA@PAUIUnknown@@@Z"
#define BASE_CONSTRUCT_CLASS "??0CBaseUnknown@@QAA@ABU_GUID@@PAUIUnknown@@@Z"
#else
#define BASE_CALL
#define BASE_CONSTRUCT       "??0CBaseUnknown@@QEAA@PEAUIUnknown@@@Z"
#define BASE_CONSTRUCT_CLASS "??0CBaseUnknown@@QEAA@AEBU_GUID@@PEAUIUnknown@@@Z"
#endif

struct IUnknownShape
{
    virtual NTSTATUS STDMETHODCALLTYPE Query(const GUID &InterfaceId, PVOID *Interface) = 0;
    virtual ULONG STDMETHODCALLTYPE Add() = 0;
    virtual ULONG STDMETHODCALLTYPE Drop() = 0;
};

struct BASE_UNKNOWN
{
    PVOID NonDelegated;
    PVOID Indirected;
    LONG References;
    BOOLEAN UsingClassId;
    CLSID ClassId;
    PVOID Outer;
};

#if defined(__GNUC__) && !defined(__clang__)
#ifdef _M_IX86
#define IMPORT_PREFIX "__imp__"
#else
#define IMPORT_PREFIX "__imp_"
#endif
__asm__(".set " IMPORT_PREFIX "BaseConstruct, \"__imp_" BASE_CONSTRUCT "\"");
__asm__(".set " IMPORT_PREFIX "BaseConstructClass, \"__imp_" BASE_CONSTRUCT_CLASS "\"");
#undef BASE_CONSTRUCT
#undef BASE_CONSTRUCT_CLASS
#define BASE_CONSTRUCT "BaseConstruct"
#define BASE_CONSTRUCT_CLASS "BaseConstructClass"
#endif

extern "C" DECLSPEC_IMPORT PVOID BASE_CALL BaseConstruct(PVOID Object, PVOID Outer) __asm__(BASE_CONSTRUCT);
extern "C" DECLSPEC_IMPORT PVOID BASE_CALL BaseConstructClass(PVOID Object, const GUID *ClassId, PVOID Outer) __asm__(BASE_CONSTRUCT_CLASS);

static
IUnknownShape *
Own(
    _In_ BASE_UNKNOWN *Object)
{
    return reinterpret_cast<IUnknownShape *>(&Object->NonDelegated);
}

static
IUnknownShape *
Shared(
    _In_ BASE_UNKNOWN *Object)
{
    return reinterpret_cast<IUnknownShape *>(&Object->Indirected);
}

static
BASE_UNKNOWN *
NewBase(VOID)
{
    BASE_UNKNOWN *Object = static_cast<BASE_UNKNOWN *>(ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(BASE_UNKNOWN), 'wNCK'));

    if (Object != NULL)
        RtlFillMemory(Object, sizeof(*Object), 0xAA);
    return Object;
}

START_TEST(KsUnknown)
{
    BASE_UNKNOWN *Plain = NewBase(), *Class = NewBase(), *Inner = NewBase();
    PVOID Interface;

    if (skip(Plain != NULL && Class != NULL && Inner != NULL, "There is no memory\n"))
        return;

    /* An object without an owner is its own owner, and starts without a reference */
    ok_eq_pointer(BaseConstruct(Plain, NULL), Plain);
    ok_eq_long(Plain->References, 0L);
    ok_eq_int(Plain->UsingClassId, FALSE);
    ok_eq_pointer(Plain->Outer, static_cast<PVOID>(Plain));
    ok_eq_ulong(Shared(Plain)->Add(), 1UL);
    Interface = NULL;
    ok_eq_hex(Shared(Plain)->Query(UnknownId, &Interface), STATUS_SUCCESS);
    ok_eq_pointer(Interface, static_cast<PVOID>(&Plain->Indirected));
    ok_eq_long(Plain->References, 2L);
    Interface = NULL;
    ok_eq_hex(Own(Plain)->Query(UnknownId, &Interface), STATUS_SUCCESS);
    ok_eq_pointer(Interface, static_cast<PVOID>(&Plain->Indirected));
    ok_eq_long(Plain->References, 3L);
    Interface = reinterpret_cast<PVOID>(1);
    ok_eq_hex(Own(Plain)->Query(OwnClass, &Interface), STATUS_NOINTERFACE);
    ok_eq_pointer(Interface, NULL);
    ok_eq_long(Plain->References, 3L);

    /* The class identifier is kept, but it is no interface */
    ok_eq_pointer(BaseConstructClass(Class, &OwnClass, NULL), Class);
    ok_eq_int(Class->UsingClassId, TRUE);
    ok(IsEqualGUIDAligned(Class->ClassId, OwnClass), "Not the class\n");
    ok_eq_ulong(Own(Class)->Add(), 1UL);
    Interface = reinterpret_cast<PVOID>(1);
    ok_eq_hex(Own(Class)->Query(OwnClass, &Interface), STATUS_NOINTERFACE);
    ok_eq_pointer(Interface, NULL);
    ok_eq_ulong(Own(Class)->Drop(), 0UL);

    /* An owned object has an owner and references of its own */
    ok_eq_pointer(BaseConstruct(Inner, &Plain->Indirected), Inner);
    ok_eq_pointer(Inner->Outer, static_cast<PVOID>(&Plain->Indirected));
    ok_eq_ulong(Own(Inner)->Add(), 1UL);
    ok_eq_long(Plain->References, 3L);
    ok_eq_ulong(Own(Inner)->Drop(), 0UL);
    ok_eq_ulong(Shared(Plain)->Drop(), 2UL);
    ok_eq_ulong(Own(Plain)->Drop(), 1UL);
    ok_eq_ulong(Shared(Plain)->Drop(), 0UL);
}

/* ---- Clients that a filter aggregates ---- */

static LONG Alive;

class CClient : public IUnknown, public CUnknown
{
public:
    DECLARE_STD_UNKNOWN();

    CClient(_In_opt_ PUNKNOWN Outer) : CUnknown(Outer)
    {
        Alive++;
    }

    ~CClient()
    {
        Alive--;
    }
};

STDMETHODIMP_(NTSTATUS)
CClient::NonDelegatingQueryInterface(
    _In_ REFIID InterfaceId,
    _COM_Outptr_ PVOID *Interface)
{
    if (!IsEqualGUIDAligned(InterfaceId, OwnInterface))
        return CUnknown::NonDelegatingQueryInterface(InterfaceId, Interface);
    *Interface = static_cast<IUnknown *>(this);
    AddRef();
    return STATUS_SUCCESS;
}

static const KSFILTER_DESCRIPTOR Filter =
{
    &KavPlainFilter, NULL, KSFILTER_DESCRIPTOR_VERSION, 0, &KavReference, 0, sizeof(KSPIN_DESCRIPTOR_EX), NULL,
    0, NULL, 0, sizeof(KSNODE_DESCRIPTOR), NULL, 0, NULL, NULL
};

START_TEST(KsAggregate)
{
    CClient *Client;
    PUNKNOWN Outer, Unknown;
    KAV_FILE File;
    PVOID Interface;

    Alive = 0;
    if (!KavBegin(&Filter))
        return;
    ok_eq_hex(KavOpenFilter(&KavReference, &File), STATUS_SUCCESS);
    if (!skip(File.Object != NULL, "There is no filter\n"))
    {
        Outer = KsGetOuterUnknown(KavFilter);
        ok(Outer != NULL, "The filter has no owner\n");
        if (Outer != NULL)
        {
            /* What the filter does not know, its client is asked for */
            Interface = NULL;
            ok(!NT_SUCCESS(Outer->QueryInterface(OwnInterface, &Interface)), "The filter knows the interface\n");
            Client = new(NonPagedPoolNx, 'UsvK') CClient(Outer);
            if (Client != NULL)
            {
                Client->NonDelegatingAddRef();
                Unknown = KsRegisterAggregatedClientUnknown(KavFilter, reinterpret_cast<PUNKNOWN>(static_cast<PNONDELEGATINGUNKNOWN>(Client)));
                trace("Registered %p, owner %p, client %p, filter %p\n", Unknown, Outer, static_cast<PVOID>(Client), KavFilter);
                Interface = NULL;
                ok_eq_hex(Outer->QueryInterface(OwnInterface, reinterpret_cast<PVOID *>(&Interface)), STATUS_SUCCESS);
                ok_eq_pointer(Interface, static_cast<PVOID>(static_cast<IUnknown *>(Client)));
                if (Interface != NULL)
                    static_cast<IUnknown *>(Interface)->Release();
                ok_eq_ulong(Client->NonDelegatingRelease(), 1UL);
                ok_eq_long(Alive, 1L);
            }
        }
        KavClose(&File);
        ok_eq_long(Alive, 0L);
    }
    KavDelete();
}
