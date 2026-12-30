/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Location objects of the HTML document
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "documentp.h"

namespace lntweb
{
HRESULT
CurrentLocation(BridgeImplIHTMLWindow2 *Source, IHTMLLocation **Current)
{
    Document *Owner = static_cast<Window *>(Source)->Owner();

    if (!Owner)
        return Source->BridgeImplIHTMLWindow2::get_location(Current);
    return Owner->BridgeImplIHTMLDocument2::get_location(Current);
}

}
