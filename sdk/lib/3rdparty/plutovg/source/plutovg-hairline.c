/*
 * PROJECT:     LiberNT plutovg extensions
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Hairlines: strokes of one device pixel or less drawn as one-pixel lines faded by their width
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "plutovg-private.h"
#include "plutovg-utils.h"
#include "plutovg-stroker.h"

#include <assert.h>

#define HAIRLINE_FLATNESS 0.5
#define HAIRLINE_MAX_DEPTH 16
#define HAIRLINE_SCALE_EPSILON 1e-5

typedef struct {
    int x;
    int y;
    int coverage;
} hairline_pixel_t;

typedef struct {
    plutovg_canvas_t* canvas;
    int intensity;
    int cap;
    struct {
        hairline_pixel_t* data;
        int size;
        int capacity;
    } pixels;
} hairline_t;

static double snap(double value)
{
    return floor(value * 64.0) / 64.0;
}

static void add_pixel(hairline_t* hairline, int major, int minor, int xmajor, int coverage)
{
    if(coverage <= 0)
        return;
    if(!plutovg_array_ensure(hairline->pixels, 1))
        return;
    hairline_pixel_t* pixel = hairline->pixels.data + hairline->pixels.size++;
    pixel->x = xmajor ? major : minor;
    pixel->y = xmajor ? minor : major;
    pixel->coverage = coverage;
}

static int compare_pixels(const void* a, const void* b)
{
    const hairline_pixel_t* p = a;
    const hairline_pixel_t* q = b;
    if(p->y != q->y)
        return p->y < q->y ? -1 : 1;
    if(p->x != q->x)
        return p->x < q->x ? -1 : 1;
    return 0;
}

static void blend_pixels(hairline_t* hairline)
{
    plutovg_canvas_t* canvas = hairline->canvas;
    plutovg_span_buffer_t* spans = &canvas->fill_spans;
    int width = canvas->surface->width;
    int height = canvas->surface->height;

    if(hairline->pixels.size == 0)
        return;
    qsort(hairline->pixels.data, hairline->pixels.size, sizeof(hairline_pixel_t), compare_pixels);
    plutovg_span_buffer_reset(spans);
    for(int i = 0; i < hairline->pixels.size; i++) {
        const hairline_pixel_t* pixel = &hairline->pixels.data[i];
        if(pixel->x < 0 || pixel->y < 0 || pixel->x >= width || pixel->y >= height)
            continue;
        int coverage = plutovg_min(pixel->coverage, 255);
        if(spans->spans.size > 0) {
            plutovg_span_t* last = &spans->spans.data[spans->spans.size - 1];
            assert(last->y < pixel->y || (last->y == pixel->y && last->x + last->len <= pixel->x));
            if(last->y == pixel->y && last->x + last->len == pixel->x && last->coverage == coverage) {
                last->len++;
                continue;
            }
        }

        if(!plutovg_array_ensure(spans->spans, 1))
            break;
        plutovg_span_t* span = spans->spans.data + spans->spans.size++;
        span->x = pixel->x;
        span->y = pixel->y;
        span->len = 1;
        span->coverage = (unsigned char)coverage;
    }

    hairline->pixels.size = 0;
    if(spans->spans.size == 0)
        return;
    if(canvas->state->clipping) {
        plutovg_span_buffer_intersect(&canvas->clip_spans, spans, &canvas->state->clip_spans);
        plutovg_blend(canvas, &canvas->clip_spans);
    } else {
        plutovg_blend(canvas, spans);
    }
}

static void draw_segment(hairline_t* hairline, double x0, double y0, double x1, double y1, int cap_start, int cap_end)
{
    double dx, dy, slope;
    int xmajor;

    x0 = snap(x0);
    y0 = snap(y0);
    x1 = snap(x1);
    y1 = snap(y1);
    dx = x1 - x0;
    dy = y1 - y0;
    xmajor = fabs(dx) >= fabs(dy);
    if(!xmajor) {
        double t;
        t = x0; x0 = y0; y0 = t;
        t = x1; x1 = y1; y1 = t;
        t = dx; dx = dy; dy = t;
    }

    if(dx < 0.0) {
        double t;
        int c;
        t = x0; x0 = x1; x1 = t;
        t = y0; y0 = y1; y1 = t;
        c = cap_start; cap_start = cap_end; cap_end = c;
        dx = -dx;
        dy = -dy;
    }

    if(dx <= 0.0)
        return;
    slope = dy / dx;
    if(cap_start) {
        x0 -= 0.5;
        y0 -= 0.5 * slope;
    }

    if(cap_end) {
        x1 += 0.5;
        y1 += 0.5 * slope;
    }

    int major_size = xmajor ? hairline->canvas->surface->width : hairline->canvas->surface->height;
    double first = plutovg_max(floor(x0), -1.0);
    double last = plutovg_min(x1, (double)major_size + 1.0);
    for(int column = (int)first; column < last; column++) {
        double covered = plutovg_min(x1, column + 1.0) - plutovg_max(x0, (double)column);
        int intensity = (255 * (int)(covered * 256.0)) >> 8;
        intensity = (intensity * hairline->intensity) >> 8;

        double y = y0 + (column + 0.5 - x0) * slope;
        double top = y - 0.5;
        double row = floor(top);
        int first = (int)((row + 1.0 - top) * 256.0);
        int upper = (intensity * first) >> 8;

        add_pixel(hairline, column, (int)row, xmajor, upper);
        add_pixel(hairline, column, (int)row + 1, xmajor, intensity - upper);
    }

    blend_pixels(hairline);
}

static int needs_split(const double p[8])
{
    double dx = p[6] - p[0], dy = p[7] - p[1];
    double chord = fabs(dx) + fabs(dy);
    double area = fabs(dy * (p[2] - p[0]) - dx * (p[3] - p[1])) + fabs(dy * (p[4] - p[0]) - dx * (p[5] - p[1]));

    if(area < chord * HAIRLINE_FLATNESS)
        return 0;
    return p[0] != p[2] || p[1] != p[3] || p[0] != p[4] || p[1] != p[5] || p[0] != p[6] || p[1] != p[7];
}

typedef struct {
    double x;
    double y;
} hairline_point_t;

typedef struct {
    struct {
        hairline_point_t* data;
        int size;
        int capacity;
    } points;
} polyline_t;

static void add_point(polyline_t* line, double x, double y)
{
    if(!plutovg_array_ensure(line->points, 1))
        return;
    line->points.data[line->points.size].x = x;
    line->points.data[line->points.size].y = y;
    line->points.size++;
}

static void flatten_cubic(polyline_t* line, const double p[8], int depth)
{
    if(depth >= HAIRLINE_MAX_DEPTH || !needs_split(p)) {
        add_point(line, p[6], p[7]);
        return;
    }

    double ab[2] = { (p[0] + p[2]) / 2, (p[1] + p[3]) / 2 };
    double bc[2] = { (p[2] + p[4]) / 2, (p[3] + p[5]) / 2 };
    double cd[2] = { (p[4] + p[6]) / 2, (p[5] + p[7]) / 2 };
    double abc[2] = { (ab[0] + bc[0]) / 2, (ab[1] + bc[1]) / 2 };
    double bcd[2] = { (bc[0] + cd[0]) / 2, (bc[1] + cd[1]) / 2 };
    double m[2] = { (abc[0] + bcd[0]) / 2, (abc[1] + bcd[1]) / 2 };
    double left[8] = { p[0], p[1], ab[0], ab[1], abc[0], abc[1], m[0], m[1] };
    double right[8] = { m[0], m[1], bcd[0], bcd[1], cd[0], cd[1], p[6], p[7] };
    flatten_cubic(line, left, depth + 1);
    flatten_cubic(line, right, depth + 1);
}

static void draw_polyline(hairline_t* hairline, const polyline_t* line, int closed)
{
    int count = line->points.size;
    const hairline_point_t* p = line->points.data;
    int last = count - 1;

    while(last > 0 && p[last].x == p[last - 1].x && p[last].y == p[last - 1].y)
        last--;
    for(int i = 0; i < last; i++) {
        if(p[i].x == p[i + 1].x && p[i].y == p[i + 1].y)
            continue;
        draw_segment(hairline, p[i].x, p[i].y, p[i + 1].x, p[i + 1].y, !closed && hairline->cap && i == 0,
                     !closed && hairline->cap && i == last - 1);
    }
}

static void map(const plutovg_matrix_t* m, double x, double y, double* ox, double* oy)
{
    *ox = m->a * x + m->c * y + m->e;
    *oy = m->b * x + m->d * y + m->f;
}

static bool is_similarity(const plutovg_matrix_t* m)
{
    double column_x = (double)m->a * m->a + (double)m->b * m->b;
    double column_y = (double)m->c * m->c + (double)m->d * m->d;
    double dot = (double)m->a * m->c + (double)m->b * m->d;
    double tolerance = 1e-4 * plutovg_max(column_x, column_y);

    return fabs(column_x - column_y) <= tolerance && fabs(dot) <= tolerance;
}

bool plutovg_hairline_stroke(plutovg_canvas_t* canvas, const plutovg_path_t* path)
{
    plutovg_state_t* state = canvas->state;
    const plutovg_matrix_t* matrix = &state->matrix;
    double width = state->stroke.style.width * plutovg_stroker_device_scale(matrix);

    if(width <= 0.0 || width > 1.0 + HAIRLINE_SCALE_EPSILON || !is_similarity(matrix))
        return false;
    if(width > 1.0)
        width = 1.0;

    plutovg_path_t* dashed = NULL;
    if(state->stroke.dash.array.size > 0) {
        dashed = plutovg_path_clone_dashed(path, state->stroke.dash.offset, state->stroke.dash.array.data, state->stroke.dash.array.size);
        if(dashed == NULL)
            return true;
        path = dashed;
    }

    hairline_t hairline;
    hairline.canvas = canvas;
    hairline.intensity = (int)(width * 256.0);
    hairline.cap = state->stroke.style.cap != PLUTOVG_LINE_CAP_BUTT;
    plutovg_array_init(hairline.pixels);

    polyline_t line;
    plutovg_array_init(line.points);

    plutovg_path_iterator_t it;
    plutovg_path_iterator_init(&it, path);
    plutovg_point_t points[3];
    double sx = 0.0, sy = 0.0, cx = 0.0, cy = 0.0;
    while(plutovg_path_iterator_has_next(&it)) {
        switch(plutovg_path_iterator_next(&it, points)) {
        case PLUTOVG_PATH_COMMAND_MOVE_TO:
            draw_polyline(&hairline, &line, 0);
            line.points.size = 0;
            map(matrix, points[0].x, points[0].y, &cx, &cy);
            sx = cx;
            sy = cy;
            add_point(&line, cx, cy);
            break;
        case PLUTOVG_PATH_COMMAND_LINE_TO:
            map(matrix, points[0].x, points[0].y, &cx, &cy);
            add_point(&line, cx, cy);
            break;
        case PLUTOVG_PATH_COMMAND_CUBIC_TO: {
            double p[8];
            p[0] = cx;
            p[1] = cy;
            map(matrix, points[0].x, points[0].y, &p[2], &p[3]);
            map(matrix, points[1].x, points[1].y, &p[4], &p[5]);
            map(matrix, points[2].x, points[2].y, &p[6], &p[7]);
            flatten_cubic(&line, p, 0);
            cx = p[6];
            cy = p[7];
            break;
        }

        case PLUTOVG_PATH_COMMAND_CLOSE:
            add_point(&line, sx, sy);
            draw_polyline(&hairline, &line, 1);
            line.points.size = 0;
            cx = sx;
            cy = sy;
            add_point(&line, cx, cy);
            break;
        }
    }

    draw_polyline(&hairline, &line, 0);
    plutovg_array_destroy(line.points);
    plutovg_array_destroy(hairline.pixels);
    if(dashed)
        plutovg_path_destroy(dashed);
    return true;
}
