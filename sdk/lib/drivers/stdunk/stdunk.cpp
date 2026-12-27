/*
 * PROJECT:     LiberNT Driver Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reference counting and interface lookup of aggregatable kernel-mode COM objects
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <stdunk.h>

CUnknown::CUnknown(
    _In_opt_ PUNKNOWN OuterUnknown)
    : m_ReferenceCount(0),
      m_OuterUnknown(OuterUnknown)
{
    if (m_OuterUnknown == NULL)
        m_OuterUnknown = PUNKNOWN(static_cast<PNONDELEGATINGUNKNOWN>(this));
}

CUnknown::~CUnknown()
{
    ASSERT(m_ReferenceCount == 0);
}

STDMETHODIMP_(ULONG)
CUnknown::NonDelegatingAddRef()
{
    LONG References = InterlockedIncrement(&m_ReferenceCount);

    ASSERT(References > 0);
    return (ULONG)References;
}

STDMETHODIMP_(ULONG)
CUnknown::NonDelegatingRelease()
{
    LONG References = InterlockedDecrement(&m_ReferenceCount);

    ASSERT(References >= 0);
    if (References == 0)
        delete this;
    return (ULONG)References;
}

STDMETHODIMP_(NTSTATUS)
CUnknown::NonDelegatingQueryInterface(
    _In_ REFIID InterfaceId,
    _COM_Outptr_ PVOID *Interface)
{
    ASSERT(Interface != NULL);

    if (!IsEqualGUIDAligned(InterfaceId, IID_IUnknown))
    {
        *Interface = NULL;
        return STATUS_INVALID_PARAMETER;
    }

    NonDelegatingAddRef();
    *Interface = PUNKNOWN(static_cast<PNONDELEGATINGUNKNOWN>(this));
    return STATUS_SUCCESS;
}
