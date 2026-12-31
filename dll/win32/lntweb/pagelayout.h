/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Lays out a page only when something changed since the last time
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <litehtml.h>

namespace lntweb
{

/* The viewport of the container has to be set before */
inline void
LayOut(litehtml::document &Document, int Width)
{
    Document.media_changed();
    Document.render_if_needed((litehtml::pixel_t)Width);
}

}
