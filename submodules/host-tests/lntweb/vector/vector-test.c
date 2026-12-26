/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drawing in plutovg when memory runs out and with many dashes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <float.h>
#include <plutovg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#undef malloc
#undef calloc
#undef realloc

static int Failures;
static long Allocations;
static long FailFrom;
static long FailCount;

#define CHECK(Condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(Condition))                                                                                              \
        {                                                                                                              \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #Condition);                                            \
            Failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

void *
LimitedAlloc(void *Old, size_t Size, int Clear)
{
    long Index = ++Allocations;

    if (FailFrom && Index >= FailFrom && Index < FailFrom + FailCount)
        return NULL;
    return Clear ? calloc(1, Size) : realloc(Old, Size);
}

static void
DrawShape(plutovg_canvas_t *Canvas)
{
    int i;

    plutovg_canvas_move_to(Canvas, 5, 5);
    for (i = 0; i < 12; i++)
        plutovg_canvas_cubic_to(Canvas, 60 - i, 5 + i, 5 + i, 60 - i, 60 - 3 * i, 55 - 2 * i);
    plutovg_canvas_line_to(Canvas, 10, 40);
    plutovg_canvas_close_path(Canvas);
}

static void
DrawFill(plutovg_canvas_t *Canvas)
{
    DrawShape(Canvas);
    plutovg_canvas_fill(Canvas);
}

static void
DrawStroke(plutovg_canvas_t *Canvas)
{
    DrawShape(Canvas);
    plutovg_canvas_set_line_width(Canvas, 4);
    plutovg_canvas_set_line_join(Canvas, PLUTOVG_LINE_JOIN_ROUND);
    plutovg_canvas_stroke(Canvas);
}

static void
DrawHairline(plutovg_canvas_t *Canvas)
{
    DrawShape(Canvas);
    plutovg_canvas_set_line_width(Canvas, 1);
    plutovg_canvas_stroke(Canvas);
}

static void
DrawDashedStroke(plutovg_canvas_t *Canvas)
{
    static const float Dashes[] = {3, 2, 1};

    DrawShape(Canvas);
    plutovg_canvas_set_line_width(Canvas, 4);
    plutovg_canvas_set_line_cap(Canvas, PLUTOVG_LINE_CAP_ROUND);
    plutovg_canvas_set_dash(Canvas, 1, Dashes, 3);
    plutovg_canvas_stroke(Canvas);
}

static void
DrawDashedHairline(plutovg_canvas_t *Canvas)
{
    static const float Dashes[] = {3, 2, 1};

    DrawShape(Canvas);
    plutovg_canvas_set_line_width(Canvas, 1);
    plutovg_canvas_set_dash(Canvas, 1, Dashes, 3);
    plutovg_canvas_stroke(Canvas);
}

static void
DrawClipped(plutovg_canvas_t *Canvas)
{
    plutovg_canvas_arc(Canvas, 30, 30, 20, 0, 6, 0);
    plutovg_canvas_clip(Canvas);
    plutovg_canvas_rect(Canvas, 10, 10, 30, 30);
    plutovg_canvas_clip(Canvas);
    DrawShape(Canvas);
    plutovg_canvas_fill_preserve(Canvas);
    plutovg_canvas_set_line_width(Canvas, 1);
    plutovg_canvas_stroke(Canvas);
    plutovg_canvas_paint(Canvas);
}

static void
DrawCopies(plutovg_canvas_t *Canvas)
{
    plutovg_matrix_t Matrix;
    plutovg_path_t *Path;

    DrawShape(Canvas);
    Path = plutovg_path_clone(plutovg_canvas_get_path(Canvas));
    if (!Path)
        return;
    plutovg_canvas_add_path(Canvas, Path);
    plutovg_matrix_init_rotate(&Matrix, 1);
    plutovg_path_add_path(Path, plutovg_canvas_get_path(Canvas), &Matrix);
    plutovg_path_quad_to(Path, 1, 2, 3, 4);
    plutovg_canvas_add_path(Canvas, Path);
    plutovg_path_destroy(Path);
    plutovg_canvas_fill(Canvas);
}

static long
Draw(void (*Function)(plutovg_canvas_t *), long From, long Count)
{
    plutovg_surface_t *Surface = plutovg_surface_create(64, 64);
    plutovg_canvas_t *Canvas = plutovg_canvas_create(Surface);
    long Used;

    Allocations = 0;
    FailFrom = From;
    FailCount = Count;
    Function(Canvas);
    Used = Allocations;
    FailFrom = 0;
    plutovg_canvas_destroy(Canvas);
    plutovg_surface_destroy(Surface);
    return Used;
}

static void
Allocation(void)
{
    static void (*const Functions[])(plutovg_canvas_t *) = {DrawFill,         DrawStroke,         DrawHairline,
                                                            DrawDashedStroke, DrawDashedHairline, DrawClipped,
                                                            DrawCopies};
    size_t i;
    long Used, n;

    for (i = 0; i < sizeof(Functions) / sizeof(Functions[0]); i++)
    {
        Used = Draw(Functions[i], 0, 0);
        CHECK(Used > 5);
        for (n = 1; n <= Used; n++)
        {
            Draw(Functions[i], n, 1);
            Draw(Functions[i], n, 1000000);
        }
    }
}

static void
CountCommand(void *Closure, plutovg_path_command_t Command, const plutovg_point_t *Points, int Count)
{
    (void)Command;
    (void)Points;
    (void)Count;
    if (++*(int *)Closure > 1000000)
    {
        fprintf(stderr, "%s:%d: too many dashes\n", __FILE__, __LINE__);
        exit(1);
    }
}

static int
CountDashes(float Length, float Dash, float Gap)
{
    plutovg_path_t *Path = plutovg_path_create();
    float Dashes[2] = {Dash, Gap};
    int Count = 0;

    plutovg_path_move_to(Path, 0, 0);
    plutovg_path_line_to(Path, Length, 0);
    plutovg_path_traverse_dashed(Path, 0, Dashes, 2, CountCommand, &Count);
    plutovg_path_destroy(Path);
    return Count;
}

static void
DashCount(void)
{
    static const float Lengths[] = {200000, 16777216, 33554432, 1e30f, FLT_MAX};
    static const float Widths[] = {1, 4};
    static const float Dashes[] = {1, 1};
    size_t i, j;

    CHECK(CountDashes(10, 1, 1) == 10);
    CHECK(CountDashes(10, 0, 0) == 2);
    CHECK(CountDashes(90000, 1, 1) == 90000);
    CHECK(CountDashes(90000, 1.5f, 0.5f) == 90000);
    CHECK(CountDashes(1, 1e-20f, 1e-20f) == 2);
    CHECK(CountDashes(10, FLT_MAX, FLT_MAX) == 2);
    for (i = 0; i < sizeof(Lengths) / sizeof(Lengths[0]); i++)
    {
        CHECK(CountDashes(Lengths[i], 1, 1) == 2);
        for (j = 0; j < sizeof(Widths) / sizeof(Widths[0]); j++)
        {
            plutovg_surface_t *Surface = plutovg_surface_create(16, 16);
            plutovg_canvas_t *Canvas = plutovg_canvas_create(Surface);

            plutovg_canvas_set_line_width(Canvas, Widths[j]);
            plutovg_canvas_set_dash(Canvas, 0, Dashes, 2);
            plutovg_canvas_move_to(Canvas, 0, 8);
            plutovg_canvas_line_to(Canvas, Lengths[i], 8);
            plutovg_canvas_stroke(Canvas);
            plutovg_canvas_destroy(Canvas);
            plutovg_surface_destroy(Surface);
        }
    }
}

int
main(int argc, char **argv)
{
    static const struct
    {
        const char *Name;
        void (*Run)(void);
    } Tests[] = {{"Allocation", Allocation}, {"DashCount", DashCount}};
    size_t i;

    for (i = 0; i < sizeof(Tests) / sizeof(Tests[0]); i++)
    {
        if (argc == 2 && !strcmp(argv[1], Tests[i].Name))
        {
            Tests[i].Run();
            return Failures != 0;
        }
    }
    return 2;
}
