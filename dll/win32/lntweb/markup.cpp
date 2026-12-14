/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Markup pointers of the markup services
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "lntwebp.h"
#include "markup.h"

#include <ole2.h>
#include <mshtml.h>
#include <cassert>
#include <new>
#include <string>
#include <type_traits>

#include "bridges.h"

namespace lntweb
{

HRESULT
MarkupPointer::Create(IHTMLDocument2 *Document, IMarkupPointer **Created)
{
    MarkupPointer *Pointer;

    assert(Document);
    if (!Created)
        return E_POINTER;
    *Created = nullptr;
    Pointer = new (std::nothrow) MarkupPointer(Document);
    if (!Pointer)
        return E_OUTOFMEMORY;
    *Created = static_cast<IMarkupPointer *>(Pointer);
    return S_OK;
}

MarkupPointer::MarkupPointer(IHTMLDocument2 *Document) : m_Document(Document)
{
    assert(m_Document);
    m_Document->AddRef();
}

MarkupPointer::~MarkupPointer()
{
    assert(!m_Refs);
    m_Document->Release();
}

STDMETHODIMP
MarkupPointer::QueryInterface(REFIID Iid, void **Object)
{
    if (!Object)
        return E_POINTER;
    *Object = nullptr;
    if (IsEqualIID(Iid, IID_IUnknown) || IsEqualIID(Iid, IID_IMarkupPointer) || IsEqualIID(Iid, IID_IMarkupPointer2))
        *Object = static_cast<IMarkupPointer2 *>(this);
    else
        return E_NOINTERFACE;
    AddRef();
    return S_OK;
}

STDMETHODIMP_(ULONG)
MarkupPointer::AddRef()
{
    LONG Refs = InterlockedIncrement(&m_Refs);

    assert(Refs > 1);
    return Refs;
}

STDMETHODIMP_(ULONG)
MarkupPointer::Release()
{
    LONG Refs = InterlockedDecrement(&m_Refs);

    assert(Refs >= 0);
    if (!Refs)
        delete this;
    return Refs;
}

STDMETHODIMP
MarkupPointer::OwningDoc(IHTMLDocument2 **Document)
{
    if (!Document)
        return E_POINTER;
    *Document = m_Document;
    m_Document->AddRef();
    return S_OK;
}

STDMETHODIMP
MarkupPointer::Gravity(POINTER_GRAVITY *Value)
{
    if (!Value)
        return E_POINTER;
    *Value = m_Gravity;
    return S_OK;
}

STDMETHODIMP
MarkupPointer::SetGravity(POINTER_GRAVITY Value)
{
    if (Value != POINTER_GRAVITY_Left && Value != POINTER_GRAVITY_Right)
        return E_INVALIDARG;
    m_Gravity = Value;
    return S_OK;
}

STDMETHODIMP
MarkupPointer::Cling(BOOL *Value)
{
    if (!Value)
        return E_POINTER;
    *Value = m_Cling;
    return S_OK;
}

STDMETHODIMP
MarkupPointer::SetCling(BOOL Value)
{
    m_Cling = Value ? TRUE : FALSE;
    return S_OK;
}

STDMETHODIMP
MarkupPointer::UnPosition()
{
    return S_OK;
}

STDMETHODIMP
MarkupPointer::IsPositioned(BOOL *Positioned)
{
    if (!Positioned)
        return E_POINTER;
    *Positioned = FALSE;
    return S_OK;
}

STDMETHODIMP
MarkupPointer::GetContainer(IMarkupContainer **Container)
{
    if (!Container)
        return E_POINTER;
    *Container = nullptr;
    /* TODO: report the container once pointers can be positioned */
    return BridgeUnsupported("IMarkupPointer", "GetContainer");
}

STDMETHODIMP
MarkupPointer::MoveAdjacentToElement(IHTMLElement *, ELEMENT_ADJACENCY)
{
    /* TODO: position the pointer in the DOM tree next to an element */
    return BridgeUnsupported("IMarkupPointer", "MoveAdjacentToElement");
}

STDMETHODIMP
MarkupPointer::MoveToPointer(IMarkupPointer *)
{
    /* TODO: copy the position of another pointer */
    return BridgeUnsupported("IMarkupPointer", "MoveToPointer");
}

STDMETHODIMP
MarkupPointer::MoveToContainer(IMarkupContainer *, BOOL)
{
    /* TODO: position the pointer at the start or end of a markup container */
    return BridgeUnsupported("IMarkupPointer", "MoveToContainer");
}

STDMETHODIMP
MarkupPointer::Left(BOOL, MARKUP_CONTEXT_TYPE *, IHTMLElement **, LONG *, OLECHAR *)
{
    /* TODO: walk the content to the left of the pointer */
    return BridgeUnsupported("IMarkupPointer", "Left");
}

STDMETHODIMP
MarkupPointer::Right(BOOL, MARKUP_CONTEXT_TYPE *, IHTMLElement **, LONG *, OLECHAR *)
{
    /* TODO: walk the content to the right of the pointer */
    return BridgeUnsupported("IMarkupPointer", "Right");
}

STDMETHODIMP
MarkupPointer::CurrentScope(IHTMLElement **Element)
{
    if (!Element)
        return E_POINTER;
    *Element = nullptr;
    /* TODO: report the element enclosing the pointer */
    return BridgeUnsupported("IMarkupPointer", "CurrentScope");
}

STDMETHODIMP
MarkupPointer::IsLeftOf(IMarkupPointer *, BOOL *)
{
    /* TODO: compare pointer positions in document order */
    return BridgeUnsupported("IMarkupPointer", "IsLeftOf");
}

STDMETHODIMP
MarkupPointer::IsLeftOfOrEqualTo(IMarkupPointer *, BOOL *)
{
    /* TODO: compare pointer positions in document order */
    return BridgeUnsupported("IMarkupPointer", "IsLeftOfOrEqualTo");
}

STDMETHODIMP
MarkupPointer::IsRightOf(IMarkupPointer *, BOOL *)
{
    /* TODO: compare pointer positions in document order */
    return BridgeUnsupported("IMarkupPointer", "IsRightOf");
}

STDMETHODIMP
MarkupPointer::IsRightOfOrEqualTo(IMarkupPointer *, BOOL *)
{
    /* TODO: compare pointer positions in document order */
    return BridgeUnsupported("IMarkupPointer", "IsRightOfOrEqualTo");
}

STDMETHODIMP
MarkupPointer::IsEqualTo(IMarkupPointer *, BOOL *)
{
    /* TODO: compare pointer positions in document order */
    return BridgeUnsupported("IMarkupPointer", "IsEqualTo");
}

STDMETHODIMP
MarkupPointer::MoveUnit(MOVEUNIT_ACTION)
{
    /* TODO: move the pointer by characters, words, sentences and blocks */
    return BridgeUnsupported("IMarkupPointer", "MoveUnit");
}

STDMETHODIMP
MarkupPointer::FindText(OLECHAR *, DWORD, IMarkupPointer *, IMarkupPointer *)
{
    /* TODO: search the text that follows the pointer */
    return BridgeUnsupported("IMarkupPointer", "FindText");
}

STDMETHODIMP
MarkupPointer::IsAtWordBreak(BOOL *)
{
    /* TODO: report word breaks at the pointer */
    return BridgeUnsupported("IMarkupPointer2", "IsAtWordBreak");
}

STDMETHODIMP
MarkupPointer::GetMarkupPosition(LONG *)
{
    /* TODO: report the character position of the pointer in its container */
    return BridgeUnsupported("IMarkupPointer2", "GetMarkupPosition");
}

STDMETHODIMP
MarkupPointer::MoveToMarkupPosition(IMarkupContainer *, LONG)
{
    /* TODO: position the pointer at a character position of a container */
    return BridgeUnsupported("IMarkupPointer2", "MoveToMarkupPosition");
}

STDMETHODIMP
MarkupPointer::MoveUnitBounded(MOVEUNIT_ACTION, IMarkupPointer *)
{
    /* TODO: move the pointer by a unit without passing a boundary pointer */
    return BridgeUnsupported("IMarkupPointer2", "MoveUnitBounded");
}

STDMETHODIMP
MarkupPointer::IsInsideURL(IMarkupPointer *, BOOL *)
{
    /* TODO: detect URL text around the pointer */
    return BridgeUnsupported("IMarkupPointer2", "IsInsideURL");
}

STDMETHODIMP
MarkupPointer::MoveToContent(IHTMLElement *, BOOL)
{
    /* TODO: position the pointer at the start or end of an element's content */
    return BridgeUnsupported("IMarkupPointer2", "MoveToContent");
}

}
