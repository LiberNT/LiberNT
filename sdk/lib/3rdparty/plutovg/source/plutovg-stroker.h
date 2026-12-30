/*
 * PROJECT:     LiberNT plutovg extensions
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Stroke outlines and hairlines
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#ifndef PLUTOVG_STROKER_H
#define PLUTOVG_STROKER_H

#include "plutovg-private.h"

double plutovg_stroker_device_scale(const plutovg_matrix_t* matrix);
plutovg_path_t* plutovg_stroker_outline(const plutovg_path_t* path, const plutovg_matrix_t* matrix, const plutovg_stroke_style_t* style);
bool plutovg_hairline_stroke(plutovg_canvas_t* canvas, const plutovg_path_t* path);
plutovg_path_t* plutovg_stroker_flatten(const plutovg_path_t* path, const plutovg_matrix_t* matrix);
plutovg_path_t* plutovg_stroker_flatten_outline(const plutovg_path_t* outline, const plutovg_matrix_t* matrix);

#endif
