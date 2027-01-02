/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Separation of a subject from its background
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "image.h"

namespace Paint
{

Mask *SubjectMask(const Image *image, const Mask *room);

}
