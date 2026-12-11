/*
 * PROJECT:     LiberNT plutovg extensions
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Gaussian blur approximated by three box blurs, as the SVG filter specification describes
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "plutovg-private.h"
#include "plutovg-utils.h"

#include <assert.h>
#include <string.h>

typedef struct {
    int size;
    int before;
} box_t;

static int blur_boxes(float deviation, box_t boxes[3])
{
    int d = (int)floor(deviation * 3.0 * sqrt(2.0 * 3.14159265358979323846) / 4.0 + 0.5);

    if(d <= 1)
        return 0;
    if(d % 2) {
        for(int i = 0; i < 3; i++) {
            boxes[i].size = d;
            boxes[i].before = d / 2;
        }
    } else {
        boxes[0].size = d;
        boxes[0].before = d / 2;
        boxes[1].size = d;
        boxes[1].before = d / 2 - 1;
        boxes[2].size = d + 1;
        boxes[2].before = d / 2;
    }

    return 3;
}

static void blur_clear_edges(uint32_t* origin, int stride, int width, int height)
{
    memset(origin, 0, width * sizeof(uint32_t));
    for(int row = 0; row < height; row++) {
        origin[row * stride] = 0;
    }
}

static void blur_box_pass(uint32_t* origin, int stride, int width, int height, const box_t* box_x, const box_t* box_y, int* sums)
{
    int size_x = box_x ? box_x->size : 1;
    int before_x = box_x ? box_x->before : 0;
    int size_y = box_y ? box_y->size : 1;
    int before_y = box_y ? box_y->before : 0;
    int after_x = size_x - 1 - before_x;
    int after_y = size_y - 1 - before_y;
    int divisor = size_x * size_y;

    assert(before_x >= 0 && after_x >= 0 && before_y >= 0 && after_y >= 0);
    for(int row = 0; row < height; row++) {
        const uint32_t* line = origin + row * stride;
        int* out = sums + (size_t)row * width * 4;
        int acc[4] = { 0, 0, 0, 0 };
        for(int k = -before_x; k <= after_x; k++) {
            if(k >= 0 && k < width) {
                for(int c = 0; c < 4; c++) {
                    acc[c] += (line[k] >> (8 * c)) & 0xff;
                }
            }
        }

        for(int column = 0; column < width; column++) {
            int leaving = column - before_x;
            int entering = column + after_x + 1;
            for(int c = 0; c < 4; c++)
                out[column * 4 + c] = acc[c];
            if(leaving >= 0 && leaving < width) {
                for(int c = 0; c < 4; c++) {
                    acc[c] -= (line[leaving] >> (8 * c)) & 0xff;
                }
            }

            if(entering >= 0 && entering < width) {
                for(int c = 0; c < 4; c++) {
                    acc[c] += (line[entering] >> (8 * c)) & 0xff;
                }
            }
        }
    }

    for(int column = 0; column < width; column++) {
        int acc[4] = { 0, 0, 0, 0 };
        for(int k = -before_y; k <= after_y; k++) {
            if(k >= 0 && k < height) {
                for(int c = 0; c < 4; c++) {
                    acc[c] += sums[((size_t)k * width + column) * 4 + c];
                }
            }
        }

        for(int row = 0; row < height; row++) {
            int leaving = row - before_y;
            int entering = row + after_y + 1;
            uint32_t value = 0;
            for(int c = 0; c < 4; c++)
                value |= (uint32_t)(acc[c] / divisor) << (8 * c);
            origin[row * stride + column] = value;
            if(leaving >= 0 && leaving < height) {
                for(int c = 0; c < 4; c++) {
                    acc[c] -= sums[((size_t)leaving * width + column) * 4 + c];
                }
            }

            if(entering >= 0 && entering < height) {
                for(int c = 0; c < 4; c++) {
                    acc[c] += sums[((size_t)entering * width + column) * 4 + c];
                }
            }
        }
    }
}

void plutovg_surface_blur(plutovg_surface_t* surface, int x, int y, int width, int height, float deviation_x, float deviation_y)
{
    box_t boxes_x[3], boxes_y[3];
    int count_x, count_y, passes;

    if(surface == NULL)
        return;
    if(x < 0) {
        width += x;
        x = 0;
    }

    if(y < 0) {
        height += y;
        y = 0;
    }

    width = plutovg_min(width, surface->width - x);
    height = plutovg_min(height, surface->height - y);
    if(width <= 0 || height <= 0)
        return;
    if(deviation_x <= 0.f && deviation_y <= 0.f)
        return;
    count_x = blur_boxes(deviation_x, boxes_x);
    count_y = blur_boxes(deviation_y, boxes_y);
    passes = plutovg_max(count_x, count_y);
    int stride = surface->stride / 4;
    uint32_t* origin = (uint32_t*)(surface->data) + y * stride + x;
    blur_clear_edges(origin, stride, width, height);
    if(passes == 0)
        return;
    int* sums = malloc((size_t)width * height * 4 * sizeof(int));
    if(sums == NULL)
        return;
    for(int pass = 0; pass < passes; pass++) {
        if(pass > 0)
            blur_clear_edges(origin, stride, width, height);
        blur_box_pass(origin, stride, width, height, pass < count_x ? &boxes_x[pass] : NULL, pass < count_y ? &boxes_y[pass] : NULL, sums);
    }

    free(sums);
}
