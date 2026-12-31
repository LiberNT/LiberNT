/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An evaluated coordinate makes a vertex only while a vertex map is enabled
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include "../../../dll/opengl/mesa/eval.c"

static GLcontext Context;
static GLfloat Points[3] = { 1.0f, 2.0f, 3.0f };
static GLfloat Emitted[4];
static int Vertices;
static int Checks;
static int Failures;

#define CHECK(Condition) \
    do { ++Checks; if (!(Condition)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #Condition); ++Failures; } } while (0)

void gl_error(GLcontext *Current, GLenum Error, const char *Text)
{
}

void gl_Begin(GLcontext *Current, GLenum Primitive)
{
}

void gl_End(GLcontext *Current)
{
}

void gl_eval_vertex(GLcontext *Current, const GLfloat Vertex[4], const GLfloat Normal[3], const GLubyte Color[4],
                    GLuint Index, const GLfloat Texture[4])
{
    Vertices++;
    memcpy(Emitted, Vertex, sizeof(Emitted));
}

static void Evaluate(void)
{
    Vertices = 0;
    memset(Emitted, 0, sizeof(Emitted));
    gl_EvalCoord1f(&Context, 0.5f);
    gl_EvalCoord2f(&Context, 0.5f, 0.5f);
}

static void SetMap1(struct gl_1d_map *Map)
{
    Map->Order = 1;
    Map->u1 = 0.0f;
    Map->u2 = 1.0f;
    Map->Points = Points;
}

static void SetMap2(struct gl_2d_map *Map)
{
    Map->Uorder = 1;
    Map->Vorder = 1;
    Map->u1 = 0.0f;
    Map->u2 = 1.0f;
    Map->v1 = 0.0f;
    Map->v2 = 1.0f;
    Map->Points = Points;
}

int main(void)
{
    SetMap1(&Context.EvalMap.Map1Vertex3);
    SetMap2(&Context.EvalMap.Map2Vertex3);
    SetMap1(&Context.EvalMap.Map1Normal);
    SetMap2(&Context.EvalMap.Map2Normal);

    Evaluate();
    CHECK(Vertices == 0);

    Context.Eval.Map1Normal = GL_TRUE;
    Context.Eval.Map2Normal = GL_TRUE;
    Evaluate();
    CHECK(Vertices == 0);
    Context.Eval.Map1Normal = GL_FALSE;
    Context.Eval.Map2Normal = GL_FALSE;

    Context.Eval.Map1Vertex3 = GL_TRUE;
    Evaluate();
    CHECK(Vertices == 1);
    CHECK(Emitted[0] == 1.0f && Emitted[1] == 2.0f && Emitted[2] == 3.0f && Emitted[3] == 1.0f);
    Context.Eval.Map1Vertex3 = GL_FALSE;

    Context.Eval.Map2Vertex3 = GL_TRUE;
    Evaluate();
    CHECK(Vertices == 1);
    CHECK(Emitted[0] == 1.0f && Emitted[1] == 2.0f && Emitted[2] == 3.0f && Emitted[3] == 1.0f);

    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
