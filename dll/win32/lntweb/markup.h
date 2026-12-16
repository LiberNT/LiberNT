/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Markup pointers of the markup services
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#include <ole2.h>
#include <mshtml.h>

namespace lntweb
{

class MarkupPointer final : public IMarkupPointer2
{
public:
    static HRESULT Create(IHTMLDocument2 *Document, IMarkupPointer **Created);

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;

    STDMETHODIMP OwningDoc(IHTMLDocument2 **Document) override;
    STDMETHODIMP Gravity(POINTER_GRAVITY *Value) override;
    STDMETHODIMP SetGravity(POINTER_GRAVITY Value) override;
    STDMETHODIMP Cling(BOOL *Value) override;
    STDMETHODIMP SetCling(BOOL Value) override;
    STDMETHODIMP UnPosition() override;
    STDMETHODIMP IsPositioned(BOOL *Positioned) override;
    STDMETHODIMP GetContainer(IMarkupContainer **Container) override;
    STDMETHODIMP MoveAdjacentToElement(IHTMLElement *Element, ELEMENT_ADJACENCY Adjacency) override;
    STDMETHODIMP MoveToPointer(IMarkupPointer *Pointer) override;
    STDMETHODIMP MoveToContainer(IMarkupContainer *Container, BOOL AtStart) override;
    STDMETHODIMP Left(BOOL Move, MARKUP_CONTEXT_TYPE *Context, IHTMLElement **Element, LONG *Count,
                      OLECHAR *Text) override;
    STDMETHODIMP Right(BOOL Move, MARKUP_CONTEXT_TYPE *Context, IHTMLElement **Element, LONG *Count,
                       OLECHAR *Text) override;
    STDMETHODIMP CurrentScope(IHTMLElement **Element) override;
    STDMETHODIMP IsLeftOf(IMarkupPointer *Other, BOOL *Result) override;
    STDMETHODIMP IsLeftOfOrEqualTo(IMarkupPointer *Other, BOOL *Result) override;
    STDMETHODIMP IsRightOf(IMarkupPointer *Other, BOOL *Result) override;
    STDMETHODIMP IsRightOfOrEqualTo(IMarkupPointer *Other, BOOL *Result) override;
    STDMETHODIMP IsEqualTo(IMarkupPointer *Other, BOOL *Equal) override;
    STDMETHODIMP MoveUnit(MOVEUNIT_ACTION Action) override;
    STDMETHODIMP FindText(OLECHAR *Text, DWORD Flags, IMarkupPointer *EndMatch, IMarkupPointer *EndSearch) override;

    STDMETHODIMP IsAtWordBreak(BOOL *AtBreak) override;
    STDMETHODIMP GetMarkupPosition(LONG *Position) override;
    STDMETHODIMP MoveToMarkupPosition(IMarkupContainer *Container, LONG Position) override;
    STDMETHODIMP MoveUnitBounded(MOVEUNIT_ACTION Action, IMarkupPointer *Boundary) override;
    STDMETHODIMP IsInsideURL(IMarkupPointer *Right, BOOL *Result) override;
    STDMETHODIMP MoveToContent(IHTMLElement *Element, BOOL AtStart) override;

private:
    explicit MarkupPointer(IHTMLDocument2 *Document);
    ~MarkupPointer();

    LONG m_Refs = 1;
    IHTMLDocument2 *m_Document;
    POINTER_GRAVITY m_Gravity = POINTER_GRAVITY_Left;
    BOOL m_Cling = FALSE;
};

}
