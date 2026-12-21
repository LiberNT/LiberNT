/*
 * Copyright 2014 Henri Verbeet for CodeWeavers, 2026 Earzu Chan
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#ifndef LIBERNT_D2D1_PRIVATE_H
#define LIBERNT_D2D1_PRIVATE_H

#include "d2d1_common.h"
#include "d2d1_geometry.h"
#include "d2d1_compositor.h"
#include "d2d1_device.h"
#include "d2d1_resources.h"
#include "d2d1_effect.h"
#include "d2d1_factory.h"
#include "d2d1_command_list.h"

HRESULT d2d_svg_document_create(ID2D1Factory *factory, IStream *stream, D2D1_SIZE_F viewport,
        ID2D1SvgDocument **document);
void d2d_svg_document_draw(ID2D1SvgDocument *document, ID2D1DeviceContext *context);

#endif
