/*
 * PROJECT:     LiberNT plutovg extensions
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Stroke outlines from parallel offsets, offset control polygons, joins and caps
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "plutovg-private.h"
#include "plutovg-utils.h"
#include "plutovg-stroker.h"

#include <assert.h>

#define STROKE_PI 3.14159265358979323846
#define STROKE_EPSILON 1e-9
#define STROKE_MAX_DEPTH 10

typedef struct {
    double x;
    double y;
} dpoint_t;

typedef struct {
    int cubic;
    dpoint_t p[4];
} segment_t;

typedef struct {
    struct {
        segment_t* data;
        int size;
        int capacity;
    } segments;
    int closed;
} subpath_t;

typedef struct {
    plutovg_path_t* out;
    const plutovg_matrix_t* matrix;
    double half;
    double tolerance;
    plutovg_line_cap_t cap;
    plutovg_line_join_t join;
    double miter_limit;
    dpoint_t current;
} stroker_t;

static dpoint_t dp(double x, double y)
{
    dpoint_t p = { x, y };
    return p;
}

static dpoint_t dsub(dpoint_t a, dpoint_t b)
{
    return dp(a.x - b.x, a.y - b.y);
}

static dpoint_t dadd(dpoint_t a, dpoint_t b)
{
    return dp(a.x + b.x, a.y + b.y);
}

static dpoint_t dscale(dpoint_t a, double s)
{
    return dp(a.x * s, a.y * s);
}

static double ddot(dpoint_t a, dpoint_t b)
{
    return a.x * b.x + a.y * b.y;
}

static double dcross(dpoint_t a, dpoint_t b)
{
    return a.x * b.y - a.y * b.x;
}

static double dlength(dpoint_t a)
{
    return sqrt(a.x * a.x + a.y * a.y);
}

static int dsame(dpoint_t a, dpoint_t b)
{
    return fabs(a.x - b.x) < STROKE_EPSILON && fabs(a.y - b.y) < STROKE_EPSILON;
}

static dpoint_t dnormalize(dpoint_t a)
{
    double length = dlength(a);
    assert(length > 0.0);
    return dp(a.x / length, a.y / length);
}

static dpoint_t dnormal(dpoint_t tangent)
{
    return dp(tangent.y, -tangent.x);
}

static void emit_point(stroker_t* stroker, dpoint_t p, float* x, float* y)
{
    const plutovg_matrix_t* m = stroker->matrix;
    *x = (float)(m->a * p.x + m->c * p.y + m->e);
    *y = (float)(m->b * p.x + m->d * p.y + m->f);
}

static void out_move_to(stroker_t* stroker, dpoint_t p)
{
    float x, y;
    emit_point(stroker, p, &x, &y);
    plutovg_path_move_to(stroker->out, x, y);
    stroker->current = p;
}

static void out_line_to(stroker_t* stroker, dpoint_t p)
{
    float x, y;
    if(dsame(p, stroker->current))
        return;
    emit_point(stroker, p, &x, &y);
    plutovg_path_line_to(stroker->out, x, y);
    stroker->current = p;
}

static void out_cubic_to(stroker_t* stroker, dpoint_t c1, dpoint_t c2, dpoint_t p)
{
    float x1, y1, x2, y2, x3, y3;
    emit_point(stroker, c1, &x1, &y1);
    emit_point(stroker, c2, &x2, &y2);
    emit_point(stroker, p, &x3, &y3);
    plutovg_path_cubic_to(stroker->out, x1, y1, x2, y2, x3, y3);
    stroker->current = p;
}

static dpoint_t segment_start_tangent(const segment_t* s)
{
    if(!s->cubic)
        return dnormalize(dsub(s->p[1], s->p[0]));
    for(int i = 1; i < 4; i++) {
        if(!dsame(s->p[i], s->p[0])) {
            return dnormalize(dsub(s->p[i], s->p[0]));
        }
    }

    assert(0);
    return dp(1.0, 0.0);
}

static dpoint_t segment_end_tangent(const segment_t* s)
{
    if(!s->cubic)
        return dnormalize(dsub(s->p[1], s->p[0]));
    for(int i = 2; i >= 0; i--) {
        if(!dsame(s->p[3], s->p[i])) {
            return dnormalize(dsub(s->p[3], s->p[i]));
        }
    }

    assert(0);
    return dp(1.0, 0.0);
}

static dpoint_t segment_end(const segment_t* s)
{
    return s->cubic ? s->p[3] : s->p[1];
}

static void segment_reverse(const segment_t* s, segment_t* r)
{
    r->cubic = s->cubic;
    if(s->cubic) {
        r->p[0] = s->p[3];
        r->p[1] = s->p[2];
        r->p[2] = s->p[1];
        r->p[3] = s->p[0];
    } else {
        r->p[0] = s->p[1];
        r->p[1] = s->p[0];
    }
}

static int line_intersection(dpoint_t a, dpoint_t da, dpoint_t b, dpoint_t db, dpoint_t* result)
{
    double denominator = dcross(da, db);
    if(fabs(denominator) < 1e-12)
        return 0;
    double t = dcross(dsub(b, a), db) / denominator;
    *result = dadd(a, dscale(da, t));
    return 1;
}

static void offset_control_polygon(const dpoint_t p[4], double d, dpoint_t q[4])
{
    dpoint_t t0, t3, t12, n12;
    int leg01 = !dsame(p[0], p[1]);
    int leg12 = !dsame(p[1], p[2]);
    int leg23 = !dsame(p[2], p[3]);

    segment_t s;
    s.cubic = 1;
    memcpy(s.p, p, sizeof(s.p));
    t0 = segment_start_tangent(&s);
    t3 = segment_end_tangent(&s);
    q[0] = dadd(p[0], dscale(dnormal(t0), d));
    q[3] = dadd(p[3], dscale(dnormal(t3), d));
    if(!leg12) {
        q[1] = leg01 ? dadd(p[1], dscale(dnormal(t0), d)) : q[0];
        q[2] = leg23 ? dadd(p[2], dscale(dnormal(t3), d)) : q[3];
        return;
    }

    t12 = dnormalize(dsub(p[2], p[1]));
    n12 = dnormal(t12);
    if(!leg01 || !line_intersection(q[0], t0, dadd(p[1], dscale(n12, d)), t12, &q[1]))
        q[1] = leg01 ? dadd(p[1], dscale(n12, d)) : q[0];
    if(!leg23 || !line_intersection(dadd(p[2], dscale(n12, d)), t12, q[3], t3, &q[2]))
        q[2] = leg23 ? dadd(p[2], dscale(n12, d)) : q[3];
}

static dpoint_t cubic_point(const dpoint_t p[4], double t)
{
    double mt = 1.0 - t;
    double a = mt * mt * mt, b = 3.0 * mt * mt * t, c = 3.0 * mt * t * t, e = t * t * t;
    return dp(a * p[0].x + b * p[1].x + c * p[2].x + e * p[3].x, a * p[0].y + b * p[1].y + c * p[2].y + e * p[3].y);
}

static dpoint_t cubic_derivative(const dpoint_t p[4], double t)
{
    double mt = 1.0 - t;
    dpoint_t a = dsub(p[1], p[0]), b = dsub(p[2], p[1]), c = dsub(p[3], p[2]);
    return dp(3.0 * (mt * mt * a.x + 2.0 * mt * t * b.x + t * t * c.x), 3.0 * (mt * mt * a.y + 2.0 * mt * t * b.y + t * t * c.y));
}

static void cubic_split(const dpoint_t p[4], dpoint_t left[4], dpoint_t right[4])
{
    dpoint_t ab = dscale(dadd(p[0], p[1]), 0.5);
    dpoint_t bc = dscale(dadd(p[1], p[2]), 0.5);
    dpoint_t cd = dscale(dadd(p[2], p[3]), 0.5);
    dpoint_t abc = dscale(dadd(ab, bc), 0.5);
    dpoint_t bcd = dscale(dadd(bc, cd), 0.5);
    dpoint_t m = dscale(dadd(abc, bcd), 0.5);

    left[0] = p[0];
    left[1] = ab;
    left[2] = abc;
    left[3] = m;
    right[0] = m;
    right[1] = bcd;
    right[2] = cd;
    right[3] = p[3];
}

static double turn_degrees(dpoint_t a, dpoint_t b)
{
    return atan2(dcross(a, b), ddot(a, b)) * 180.0 / STROKE_PI;
}

static int cubic_shape_needs_split(const dpoint_t p[4])
{
    int leg01 = !dsame(p[0], p[1]);
    int leg12 = !dsame(p[1], p[2]);
    int leg23 = !dsame(p[2], p[3]);
    double a1 = 0.0, a2 = 0.0, m1, m2;

    if(!leg12)
        return leg01 && leg23;
    if(leg01)
        a1 = turn_degrees(dsub(p[1], p[0]), dsub(p[2], p[1]));
    if(leg23)
        a2 = turn_degrees(dsub(p[2], p[1]), dsub(p[3], p[2]));
    m1 = fabs(a1);
    m2 = fabs(a2);
    if(plutovg_max(m1, m2) > 112.5)
        return 1;
    if(a1 * a2 >= 0.0)
        return m1 + m2 > 124.7 + 0.25 * fabs(m1 - m2);
    return plutovg_min(m1, m2) > 15.0 && m1 + m2 > 135.0;
}

static double offset_error(const dpoint_t p[4], double d)
{
    dpoint_t q[4], derivative, expected;
    double length;

    offset_control_polygon(p, d, q);
    derivative = cubic_derivative(p, 0.5);
    length = dlength(derivative);
    if(length < STROKE_EPSILON)
        return 0.0;
    expected = dadd(cubic_point(p, 0.5), dscale(dnormal(dscale(derivative, 1.0 / length)), d));
    return dlength(dsub(cubic_point(q, 0.5), expected));
}

static void add_segment(subpath_t* subpath, const segment_t* segment)
{
    if(!plutovg_array_ensure(subpath->segments, 1))
        return;
    subpath->segments.data[subpath->segments.size++] = *segment;
}

static void add_cubic_pieces(stroker_t* stroker, subpath_t* subpath, const dpoint_t p[4], int depth)
{
    dpoint_t left[4], right[4];

    if(depth < STROKE_MAX_DEPTH && (cubic_shape_needs_split(p) ||
                                    plutovg_max(offset_error(p, stroker->half), offset_error(p, -stroker->half)) > stroker->tolerance)) {
        cubic_split(p, left, right);
        add_cubic_pieces(stroker, subpath, left, depth + 1);
        add_cubic_pieces(stroker, subpath, right, depth + 1);
        return;
    }

    segment_t segment;
    segment.cubic = 1;
    memcpy(segment.p, p, sizeof(segment.p));
    add_segment(subpath, &segment);
}

static void emit_arc_piece(stroker_t* stroker, dpoint_t center, double radius, double a0, double a1)
{
    double k = 4.0 / 3.0 * tan((a1 - a0) / 4.0) * radius;
    dpoint_t p0 = dadd(center, dp(cos(a0) * radius, sin(a0) * radius));
    dpoint_t p3 = dadd(center, dp(cos(a1) * radius, sin(a1) * radius));
    dpoint_t c1 = dadd(p0, dp(-sin(a0) * k, cos(a0) * k));
    dpoint_t c2 = dadd(p3, dp(sin(a1) * k, -cos(a1) * k));
    out_cubic_to(stroker, c1, c2, p3);
}

static void emit_arc(stroker_t* stroker, dpoint_t center, double radius, double from, double sweep)
{
    const double quarter = STROKE_PI / 2.0;
    double to = from + sweep, a0 = from;
    while(to - a0 > 1e-9) {
        double a1 = (floor(a0 / quarter + 1e-9) + 1.0) * quarter;
        if(a1 > to - 1e-9)
            a1 = to;
        emit_arc_piece(stroker, center, radius, a0, a1);
        a0 = a1;
    }
}

static void emit_join(stroker_t* stroker, dpoint_t vertex, dpoint_t t1, dpoint_t t2)
{
    double d = stroker->half;
    double cross = dcross(t1, t2), dot = ddot(t1, t2);
    dpoint_t n1 = dnormal(t1), n2 = dnormal(t2);
    dpoint_t start = dadd(vertex, dscale(n2, d));

    if(fabs(cross) < 1e-9 && dot > 0.0) {
        out_line_to(stroker, start);
        return;
    }

    if(cross < 0.0) {
        out_line_to(stroker, vertex);
        out_line_to(stroker, start);
        return;
    }

    switch(stroker->join) {
    case PLUTOVG_LINE_JOIN_MITER: {
        double half_cos = sqrt(plutovg_max(0.0, (1.0 + dot) * 0.5));
        if(half_cos > STROKE_EPSILON && 1.0 / half_cos <= stroker->miter_limit) {
            dpoint_t miter = dadd(vertex, dscale(dadd(n1, n2), d / (1.0 + dot)));
            out_line_to(stroker, miter);
        }

        out_line_to(stroker, start);
        break;
    }

    case PLUTOVG_LINE_JOIN_ROUND: {
        double quarter = STROKE_PI / 2.0;
        double from = atan2(n1.y, n1.x);
        double end = from + atan2(fabs(cross), dot);
        while(from < end) {
            double to = plutovg_min(end, (floor(from / quarter + STROKE_EPSILON) + 1.0) * quarter);
            emit_arc(stroker, vertex, d, from, to - from);
            from = to;
        }
        out_line_to(stroker, start);
        break;
    }

    default:
        out_line_to(stroker, start);
        break;
    }
}

static void emit_offset_segment(stroker_t* stroker, const segment_t* s)
{
    if(!s->cubic) {
        dpoint_t n = dnormal(segment_start_tangent(s));
        out_line_to(stroker, dadd(s->p[1], dscale(n, stroker->half)));
        return;
    }

    dpoint_t q[4];
    offset_control_polygon(s->p, stroker->half, q);
    out_line_to(stroker, q[0]);
    out_cubic_to(stroker, q[1], q[2], q[3]);
}

static void emit_side(stroker_t* stroker, const segment_t* segments, int count, int closed)
{
    for(int i = 0; i < count; i++) {
        if(i > 0)
            emit_join(stroker, segments[i].p[0], segment_end_tangent(&segments[i - 1]), segment_start_tangent(&segments[i]));
        emit_offset_segment(stroker, &segments[i]);
    }

    if(closed) {
        emit_join(stroker, segments[0].p[0], segment_end_tangent(&segments[count - 1]), segment_start_tangent(&segments[0]));
    }
}

static void emit_cap(stroker_t* stroker, dpoint_t end, dpoint_t tangent)
{
    double d = stroker->half;
    dpoint_t n = dnormal(tangent);
    dpoint_t other = dsub(end, dscale(n, d));
    double from;

    switch(stroker->cap) {
    case PLUTOVG_LINE_CAP_SQUARE: {
        dpoint_t ahead = dscale(tangent, d);
        out_line_to(stroker, dadd(dadd(end, dscale(n, d)), ahead));
        out_line_to(stroker, dadd(other, ahead));
        out_line_to(stroker, other);
        break;
    }

    case PLUTOVG_LINE_CAP_ROUND:
        from = atan2(n.y, n.x);
        emit_arc_piece(stroker, end, d, from, from + STROKE_PI / 2.0);
        emit_arc_piece(stroker, end, d, from + STROKE_PI / 2.0, from + STROKE_PI);
        break;

    default:
        out_line_to(stroker, other);
        break;
    }
}

static void stroke_subpath(stroker_t* stroker, subpath_t* subpath)
{
    int count = subpath->segments.size;
    segment_t* segments = subpath->segments.data;

    if(count == 0)
        return;
    segment_t* reversed = malloc(count * sizeof(segment_t));
    if(reversed == NULL)
        return;
    for(int i = 0; i < count; i++)
        segment_reverse(&segments[count - 1 - i], &reversed[i]);

    dpoint_t first = dadd(segments[0].p[0], dscale(dnormal(segment_start_tangent(&segments[0])), stroker->half));
    out_move_to(stroker, first);
    emit_side(stroker, segments, count, subpath->closed);
    if(subpath->closed) {
        plutovg_path_close(stroker->out);
        dpoint_t back = dadd(reversed[0].p[0], dscale(dnormal(segment_start_tangent(&reversed[0])), stroker->half));
        out_move_to(stroker, back);
        emit_side(stroker, reversed, count, 1);
        plutovg_path_close(stroker->out);
    } else {
        emit_cap(stroker, segment_end(&segments[count - 1]), segment_end_tangent(&segments[count - 1]));
        emit_side(stroker, reversed, count, 0);
        emit_cap(stroker, segment_end(&reversed[count - 1]), segment_end_tangent(&reversed[count - 1]));
        plutovg_path_close(stroker->out);
    }

    free(reversed);
}

static void add_line(subpath_t* subpath, dpoint_t a, dpoint_t b)
{
    if(dsame(a, b))
        return;
    segment_t segment;
    segment.cubic = 0;
    segment.p[0] = a;
    segment.p[1] = b;
    add_segment(subpath, &segment);
}

double plutovg_stroker_device_scale(const plutovg_matrix_t* matrix)
{
    double square_x = (double)matrix->a * matrix->a + (double)matrix->b * matrix->b;
    double square_y = (double)matrix->c * matrix->c + (double)matrix->d * matrix->d;
    return sqrt((square_x + square_y) * 0.5);
}

plutovg_path_t* plutovg_stroker_outline(const plutovg_path_t* path, const plutovg_matrix_t* matrix, const plutovg_stroke_style_t* style)
{
    plutovg_path_t* out = plutovg_path_create();
    if(out == NULL)
        return NULL;
    double scale = plutovg_stroker_device_scale(matrix);
    if(style->width <= 0.f || scale <= 0.0)
        return out;

    stroker_t stroker;
    stroker.out = out;
    stroker.matrix = matrix;
    stroker.half = style->width * 0.5;
    stroker.tolerance = 0.25 / scale;
    stroker.cap = style->cap;
    stroker.join = style->join;
    stroker.miter_limit = style->miter_limit;
    stroker.current = dp(0.0, 0.0);

    subpath_t subpath;
    plutovg_array_init(subpath.segments);
    subpath.closed = 0;

    plutovg_path_iterator_t it;
    plutovg_path_iterator_init(&it, path);
    plutovg_point_t points[3];
    dpoint_t start = dp(0.0, 0.0), current = dp(0.0, 0.0);
    while(plutovg_path_iterator_has_next(&it)) {
        switch(plutovg_path_iterator_next(&it, points)) {
        case PLUTOVG_PATH_COMMAND_MOVE_TO:
            stroke_subpath(&stroker, &subpath);
            plutovg_array_clear(subpath.segments);
            subpath.closed = 0;
            start = current = dp(points[0].x, points[0].y);
            break;
        case PLUTOVG_PATH_COMMAND_LINE_TO: {
            dpoint_t p = dp(points[0].x, points[0].y);
            add_line(&subpath, current, p);
            current = p;
            break;
        }

        case PLUTOVG_PATH_COMMAND_CUBIC_TO: {
            dpoint_t p[4] = { current, dp(points[0].x, points[0].y), dp(points[1].x, points[1].y), dp(points[2].x, points[2].y) };
            if(dsame(p[0], p[1]) && dsame(p[1], p[2]) && dsame(p[2], p[3]))
                break;
            add_cubic_pieces(&stroker, &subpath, p, 0);
            current = p[3];
            break;
        }

        case PLUTOVG_PATH_COMMAND_CLOSE:
            add_line(&subpath, current, start);
            subpath.closed = 1;
            stroke_subpath(&stroker, &subpath);
            plutovg_array_clear(subpath.segments);
            subpath.closed = 0;
            current = start;
            break;
        }
    }

    stroke_subpath(&stroker, &subpath);
    plutovg_array_destroy(subpath.segments);
    return out;
}

typedef struct {
    double x1;
    double y1;
    double x2;
    double y2;
    int empty;
} bounds_t;

static void bounds_add(bounds_t* bounds, double x, double y)
{
    if(bounds->empty) {
        bounds->x1 = bounds->x2 = x;
        bounds->y1 = bounds->y2 = y;
        bounds->empty = 0;
        return;
    }

    bounds->x1 = plutovg_min(bounds->x1, x);
    bounds->y1 = plutovg_min(bounds->y1, y);
    bounds->x2 = plutovg_max(bounds->x2, x);
    bounds->y2 = plutovg_max(bounds->y2, y);
}

static void cubic_axis_roots(double p0, double p1, double p2, double p3, double roots[2], int* count)
{
    double a = -p0 + 3.0 * p1 - 3.0 * p2 + p3;
    double b = 2.0 * (p0 - 2.0 * p1 + p2);
    double c = p1 - p0;

    *count = 0;
    if(fabs(a) < 1e-12) {
        if(fabs(b) > 1e-12)
            roots[(*count)++] = -c / b;
        return;
    }

    double discriminant = b * b - 4.0 * a * c;
    if(discriminant < 0.0)
        return;
    double root = sqrt(discriminant);
    roots[(*count)++] = (-b + root) / (2.0 * a);
    roots[(*count)++] = (-b - root) / (2.0 * a);
}

static void bounds_add_cubic(bounds_t* bounds, const dpoint_t p[4])
{
    double roots[4];
    int count_x, count_y;

    bounds_add(bounds, p[3].x, p[3].y);
    cubic_axis_roots(p[0].x, p[1].x, p[2].x, p[3].x, roots, &count_x);
    cubic_axis_roots(p[0].y, p[1].y, p[2].y, p[3].y, roots + count_x, &count_y);
    for(int i = 0; i < count_x + count_y; i++) {
        if(roots[i] > 0.0 && roots[i] < 1.0) {
            dpoint_t q = cubic_point(p, roots[i]);
            bounds_add(bounds, q.x, q.y);
        }
    }
}

static dpoint_t bounds_point(const plutovg_matrix_t* m, const plutovg_point_t* p)
{
    if(m == NULL)
        return dp(p->x, p->y);
    return dp((double)m->a * p->x + (double)m->c * p->y + m->e, (double)m->b * p->x + (double)m->d * p->y + m->f);
}

static void path_bounds(const plutovg_path_t* path, const plutovg_matrix_t* matrix, plutovg_rect_t* extents)
{
    bounds_t bounds = { 0.0, 0.0, 0.0, 0.0, 1 };
    plutovg_path_iterator_t it;
    plutovg_point_t points[3];
    dpoint_t current = dp(0.0, 0.0), start = dp(0.0, 0.0);

    plutovg_path_iterator_init(&it, path);
    while(plutovg_path_iterator_has_next(&it)) {
        switch(plutovg_path_iterator_next(&it, points)) {
        case PLUTOVG_PATH_COMMAND_MOVE_TO:
            start = current = bounds_point(matrix, &points[0]);
            bounds_add(&bounds, current.x, current.y);
            break;
        case PLUTOVG_PATH_COMMAND_LINE_TO:
            current = bounds_point(matrix, &points[0]);
            bounds_add(&bounds, current.x, current.y);
            break;
        case PLUTOVG_PATH_COMMAND_CUBIC_TO: {
            dpoint_t p[4] = { current, bounds_point(matrix, &points[0]), bounds_point(matrix, &points[1]), bounds_point(matrix, &points[2]) };
            bounds_add_cubic(&bounds, p);
            current = p[3];
            break;
        }

        case PLUTOVG_PATH_COMMAND_CLOSE:
            current = start;
            break;
        }
    }

    extents->x = (float)bounds.x1;
    extents->y = (float)bounds.y1;
    extents->w = (float)(bounds.x2 - bounds.x1);
    extents->h = (float)(bounds.y2 - bounds.y1);
}

void plutovg_path_tight_extents(const plutovg_path_t* path, const plutovg_matrix_t* matrix, plutovg_rect_t* extents)
{
    path_bounds(path, matrix, extents);
}

void plutovg_path_stroke_extents(const plutovg_path_t* path, float width, const plutovg_matrix_t* matrix, plutovg_rect_t* extents)
{
    plutovg_stroke_style_t style;
    plutovg_matrix_t identity;

    style.width = width;
    style.cap = PLUTOVG_LINE_CAP_SQUARE;
    style.join = PLUTOVG_LINE_JOIN_BEVEL;
    style.miter_limit = 4.f;
    plutovg_matrix_init_identity(&identity);
    plutovg_path_t* outline = plutovg_stroker_outline(path, matrix ? matrix : &identity, &style);
    if(outline == NULL) {
        path_bounds(path, matrix, extents);
        return;
    }

    path_bounds(outline, NULL, extents);
    plutovg_path_destroy(outline);
}

#define FILL_FLATNESS 0.25
#define FILL_SHORT_CHORD 1.0
#define FILL_MIN_CHORD 0.25

static int fill_cubic_needs_split(const dpoint_t p[4], double scale)
{
    double dx = p[3].x - p[0].x;
    double dy = p[3].y - p[0].y;
    double chord = fabs(dx) + fabs(dy);
    double area = fabs(dy * (p[1].x - p[0].x) - dx * (p[1].y - p[0].y)) + fabs(dy * (p[2].x - p[0].x) - dx * (p[2].y - p[0].y));

    if(area * scale >= chord * FILL_FLATNESS)
        return !(dsame(p[0], p[1]) && dsame(p[0], p[2]) && dsame(p[0], p[3]));
    return chord <= FILL_SHORT_CHORD && chord * scale >= FILL_MIN_CHORD;
}

static dpoint_t map_point(const plutovg_matrix_t* m, double x, double y)
{
    return dp((double)m->a * x + (double)m->c * y + m->e, (double)m->b * x + (double)m->d * y + m->f);
}

static double matrix_max_scale(const plutovg_matrix_t* m)
{
    double sum = (double)m->a * m->a + (double)m->b * m->b + (double)m->c * m->c + (double)m->d * m->d;
    double det = (double)m->a * m->d - (double)m->b * m->c;
    double disc = sum * sum - 4.0 * det * det;

    return sqrt((sum + sqrt(plutovg_max(disc, 0.0))) / 2.0);
}

static void flatten_fill_cubic(plutovg_path_t* out, const plutovg_matrix_t* matrix, double scale, const dpoint_t p[4], int depth)
{
    dpoint_t left[4], right[4];

    if(depth < 16 && fill_cubic_needs_split(p, scale)) {
        cubic_split(p, left, right);
        flatten_fill_cubic(out, matrix, scale, left, depth + 1);
        flatten_fill_cubic(out, matrix, scale, right, depth + 1);
        return;
    }

    dpoint_t q = map_point(matrix, p[3].x, p[3].y);
    plutovg_path_line_to(out, q.x, q.y);
}

plutovg_path_t* plutovg_stroker_flatten(const plutovg_path_t* path, const plutovg_matrix_t* matrix)
{
    plutovg_path_t* out = plutovg_path_create();
    plutovg_path_iterator_t it;
    plutovg_point_t points[3];
    dpoint_t current = dp(0.0, 0.0);
    double scale = matrix_max_scale(matrix);

    if(out == NULL)
        return NULL;
    plutovg_path_iterator_init(&it, path);
    while(plutovg_path_iterator_has_next(&it)) {
        switch(plutovg_path_iterator_next(&it, points)) {
        case PLUTOVG_PATH_COMMAND_MOVE_TO: {
            current = dp(points[0].x, points[0].y);
            dpoint_t q = map_point(matrix, current.x, current.y);
            plutovg_path_move_to(out, q.x, q.y);
            break;
        }

        case PLUTOVG_PATH_COMMAND_LINE_TO: {
            current = dp(points[0].x, points[0].y);
            dpoint_t q = map_point(matrix, current.x, current.y);
            plutovg_path_line_to(out, q.x, q.y);
            break;
        }

        case PLUTOVG_PATH_COMMAND_CUBIC_TO: {
            dpoint_t p[4] = { current, dp(points[0].x, points[0].y), dp(points[1].x, points[1].y), dp(points[2].x, points[2].y) };
            flatten_fill_cubic(out, matrix, scale, p, 0);
            current = p[3];
            break;
        }

        case PLUTOVG_PATH_COMMAND_CLOSE:
            current = dp(points[0].x, points[0].y);
            plutovg_path_close(out);
            break;
        }
    }

    return out;
}

plutovg_path_t* plutovg_stroker_flatten_outline(const plutovg_path_t* outline, const plutovg_matrix_t* matrix)
{
    double det = (double)matrix->a * matrix->d - (double)matrix->b * matrix->c;
    plutovg_matrix_t identity;

    plutovg_matrix_init_identity(&identity);
    if(det == 0.0)
        return plutovg_stroker_flatten(outline, &identity);

    plutovg_path_t* user = plutovg_path_clone(outline);
    if(user == NULL)
        return NULL;
    for(int i = 0; i < user->elements.size; i += user->elements.data[i].header.length) {
        plutovg_path_element_t* element = user->elements.data + i;
        for(int j = 1; j < element->header.length; j++) {
            double x = element[j].point.x - matrix->e;
            double y = element[j].point.y - matrix->f;
            element[j].point.x = (matrix->d * x - matrix->c * y) / det;
            element[j].point.y = (matrix->a * y - matrix->b * x) / det;
        }
    }

    plutovg_path_t* flat = plutovg_stroker_flatten(user, matrix);
    plutovg_path_destroy(user);
    return flat;
}
