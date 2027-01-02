/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Fill of a hole from its surroundings
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "image.h"

namespace Paint
{

bool Repair(Image *image, const Mask *hole, Box *filled);

}
