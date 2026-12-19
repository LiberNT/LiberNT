/*
 * PROJECT:     LiberNT OpenGL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The OpenGL installable client driver interface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define OPENGL_VERSION_110_ENTRIES 336

struct __GLdispatchTableRec
{
    void (GLAPIENTRY * NewList)(GLuint list, GLenum mode);
    void (GLAPIENTRY * EndList)(void);
    void (GLAPIENTRY * CallList)(GLuint list);
    void (GLAPIENTRY * CallLists)(GLsizei n, GLenum type, const void *lists);
    void (GLAPIENTRY * DeleteLists)(GLuint list, GLsizei range);
    GLuint (GLAPIENTRY * GenLists)(GLsizei range);
    void (GLAPIENTRY * ListBase)(GLuint base);
    void (GLAPIENTRY * Begin)(GLenum mode);
    void (GLAPIENTRY * Bitmap)(GLsizei width, GLsizei height, GLfloat xorig, GLfloat yorig, GLfloat xmove, GLfloat ymove, const GLubyte *bitmap);
    void (GLAPIENTRY * Color3b)(GLbyte red, GLbyte green, GLbyte blue);
    void (GLAPIENTRY * Color3bv)(const GLbyte *v);
    void (GLAPIENTRY * Color3d)(GLdouble red, GLdouble green, GLdouble blue);
    void (GLAPIENTRY * Color3dv)(const GLdouble *v);
    void (GLAPIENTRY * Color3f)(GLfloat red, GLfloat green, GLfloat blue);
    void (GLAPIENTRY * Color3fv)(const GLfloat *v);
    void (GLAPIENTRY * Color3i)(GLint red, GLint green, GLint blue);
    void (GLAPIENTRY * Color3iv)(const GLint *v);
    void (GLAPIENTRY * Color3s)(GLshort red, GLshort green, GLshort blue);
    void (GLAPIENTRY * Color3sv)(const GLshort *v);
    void (GLAPIENTRY * Color3ub)(GLubyte red, GLubyte green, GLubyte blue);
    void (GLAPIENTRY * Color3ubv)(const GLubyte *v);
    void (GLAPIENTRY * Color3ui)(GLuint red, GLuint green, GLuint blue);
    void (GLAPIENTRY * Color3uiv)(const GLuint *v);
    void (GLAPIENTRY * Color3us)(GLushort red, GLushort green, GLushort blue);
    void (GLAPIENTRY * Color3usv)(const GLushort *v);
    void (GLAPIENTRY * Color4b)(GLbyte red, GLbyte green, GLbyte blue, GLbyte alpha);
    void (GLAPIENTRY * Color4bv)(const GLbyte *v);
    void (GLAPIENTRY * Color4d)(GLdouble red, GLdouble green, GLdouble blue, GLdouble alpha);
    void (GLAPIENTRY * Color4dv)(const GLdouble *v);
    void (GLAPIENTRY * Color4f)(GLfloat red, GLfloat green, GLfloat blue, GLfloat alpha);
    void (GLAPIENTRY * Color4fv)(const GLfloat *v);
    void (GLAPIENTRY * Color4i)(GLint red, GLint green, GLint blue, GLint alpha);
    void (GLAPIENTRY * Color4iv)(const GLint *v);
    void (GLAPIENTRY * Color4s)(GLshort red, GLshort green, GLshort blue, GLshort alpha);
    void (GLAPIENTRY * Color4sv)(const GLshort *v);
    void (GLAPIENTRY * Color4ub)(GLubyte red, GLubyte green, GLubyte blue, GLubyte alpha);
    void (GLAPIENTRY * Color4ubv)(const GLubyte *v);
    void (GLAPIENTRY * Color4ui)(GLuint red, GLuint green, GLuint blue, GLuint alpha);
    void (GLAPIENTRY * Color4uiv)(const GLuint *v);
    void (GLAPIENTRY * Color4us)(GLushort red, GLushort green, GLushort blue, GLushort alpha);
    void (GLAPIENTRY * Color4usv)(const GLushort *v);
    void (GLAPIENTRY * EdgeFlag)(GLboolean flag);
    void (GLAPIENTRY * EdgeFlagv)(const GLboolean *flag);
    void (GLAPIENTRY * End)(void);
    void (GLAPIENTRY * Indexd)(GLdouble c);
    void (GLAPIENTRY * Indexdv)(const GLdouble *c);
    void (GLAPIENTRY * Indexf)(GLfloat c);
    void (GLAPIENTRY * Indexfv)(const GLfloat *c);
    void (GLAPIENTRY * Indexi)(GLint c);
    void (GLAPIENTRY * Indexiv)(const GLint *c);
    void (GLAPIENTRY * Indexs)(GLshort c);
    void (GLAPIENTRY * Indexsv)(const GLshort *c);
    void (GLAPIENTRY * Normal3b)(GLbyte nx, GLbyte ny, GLbyte nz);
    void (GLAPIENTRY * Normal3bv)(const GLbyte *v);
    void (GLAPIENTRY * Normal3d)(GLdouble nx, GLdouble ny, GLdouble nz);
    void (GLAPIENTRY * Normal3dv)(const GLdouble *v);
    void (GLAPIENTRY * Normal3f)(GLfloat nx, GLfloat ny, GLfloat nz);
    void (GLAPIENTRY * Normal3fv)(const GLfloat *v);
    void (GLAPIENTRY * Normal3i)(GLint nx, GLint ny, GLint nz);
    void (GLAPIENTRY * Normal3iv)(const GLint *v);
    void (GLAPIENTRY * Normal3s)(GLshort nx, GLshort ny, GLshort nz);
    void (GLAPIENTRY * Normal3sv)(const GLshort *v);
    void (GLAPIENTRY * RasterPos2d)(GLdouble x, GLdouble y);
    void (GLAPIENTRY * RasterPos2dv)(const GLdouble *v);
    void (GLAPIENTRY * RasterPos2f)(GLfloat x, GLfloat y);
    void (GLAPIENTRY * RasterPos2fv)(const GLfloat *v);
    void (GLAPIENTRY * RasterPos2i)(GLint x, GLint y);
    void (GLAPIENTRY * RasterPos2iv)(const GLint *v);
    void (GLAPIENTRY * RasterPos2s)(GLshort x, GLshort y);
    void (GLAPIENTRY * RasterPos2sv)(const GLshort *v);
    void (GLAPIENTRY * RasterPos3d)(GLdouble x, GLdouble y, GLdouble z);
    void (GLAPIENTRY * RasterPos3dv)(const GLdouble *v);
    void (GLAPIENTRY * RasterPos3f)(GLfloat x, GLfloat y, GLfloat z);
    void (GLAPIENTRY * RasterPos3fv)(const GLfloat *v);
    void (GLAPIENTRY * RasterPos3i)(GLint x, GLint y, GLint z);
    void (GLAPIENTRY * RasterPos3iv)(const GLint *v);
    void (GLAPIENTRY * RasterPos3s)(GLshort x, GLshort y, GLshort z);
    void (GLAPIENTRY * RasterPos3sv)(const GLshort *v);
    void (GLAPIENTRY * RasterPos4d)(GLdouble x, GLdouble y, GLdouble z, GLdouble w);
    void (GLAPIENTRY * RasterPos4dv)(const GLdouble *v);
    void (GLAPIENTRY * RasterPos4f)(GLfloat x, GLfloat y, GLfloat z, GLfloat w);
    void (GLAPIENTRY * RasterPos4fv)(const GLfloat *v);
    void (GLAPIENTRY * RasterPos4i)(GLint x, GLint y, GLint z, GLint w);
    void (GLAPIENTRY * RasterPos4iv)(const GLint *v);
    void (GLAPIENTRY * RasterPos4s)(GLshort x, GLshort y, GLshort z, GLshort w);
    void (GLAPIENTRY * RasterPos4sv)(const GLshort *v);
    void (GLAPIENTRY * Rectd)(GLdouble x1, GLdouble y1, GLdouble x2, GLdouble y2);
    void (GLAPIENTRY * Rectdv)(const GLdouble *v1, const GLdouble *v2);
    void (GLAPIENTRY * Rectf)(GLfloat x1, GLfloat y1, GLfloat x2, GLfloat y2);
    void (GLAPIENTRY * Rectfv)(const GLfloat *v1, const GLfloat *v2);
    void (GLAPIENTRY * Recti)(GLint x1, GLint y1, GLint x2, GLint y2);
    void (GLAPIENTRY * Rectiv)(const GLint *v1, const GLint *v2);
    void (GLAPIENTRY * Rects)(GLshort x1, GLshort y1, GLshort x2, GLshort y2);
    void (GLAPIENTRY * Rectsv)(const GLshort *v1, const GLshort *v2);
    void (GLAPIENTRY * TexCoord1d)(GLdouble s);
    void (GLAPIENTRY * TexCoord1dv)(const GLdouble *v);
    void (GLAPIENTRY * TexCoord1f)(GLfloat s);
    void (GLAPIENTRY * TexCoord1fv)(const GLfloat *v);
    void (GLAPIENTRY * TexCoord1i)(GLint s);
    void (GLAPIENTRY * TexCoord1iv)(const GLint *v);
    void (GLAPIENTRY * TexCoord1s)(GLshort s);
    void (GLAPIENTRY * TexCoord1sv)(const GLshort *v);
    void (GLAPIENTRY * TexCoord2d)(GLdouble s, GLdouble t);
    void (GLAPIENTRY * TexCoord2dv)(const GLdouble *v);
    void (GLAPIENTRY * TexCoord2f)(GLfloat s, GLfloat t);
    void (GLAPIENTRY * TexCoord2fv)(const GLfloat *v);
    void (GLAPIENTRY * TexCoord2i)(GLint s, GLint t);
    void (GLAPIENTRY * TexCoord2iv)(const GLint *v);
    void (GLAPIENTRY * TexCoord2s)(GLshort s, GLshort t);
    void (GLAPIENTRY * TexCoord2sv)(const GLshort *v);
    void (GLAPIENTRY * TexCoord3d)(GLdouble s, GLdouble t, GLdouble r);
    void (GLAPIENTRY * TexCoord3dv)(const GLdouble *v);
    void (GLAPIENTRY * TexCoord3f)(GLfloat s, GLfloat t, GLfloat r);
    void (GLAPIENTRY * TexCoord3fv)(const GLfloat *v);
    void (GLAPIENTRY * TexCoord3i)(GLint s, GLint t, GLint r);
    void (GLAPIENTRY * TexCoord3iv)(const GLint *v);
    void (GLAPIENTRY * TexCoord3s)(GLshort s, GLshort t, GLshort r);
    void (GLAPIENTRY * TexCoord3sv)(const GLshort *v);
    void (GLAPIENTRY * TexCoord4d)(GLdouble s, GLdouble t, GLdouble r, GLdouble q);
    void (GLAPIENTRY * TexCoord4dv)(const GLdouble *v);
    void (GLAPIENTRY * TexCoord4f)(GLfloat s, GLfloat t, GLfloat r, GLfloat q);
    void (GLAPIENTRY * TexCoord4fv)(const GLfloat *v);
    void (GLAPIENTRY * TexCoord4i)(GLint s, GLint t, GLint r, GLint q);
    void (GLAPIENTRY * TexCoord4iv)(const GLint *v);
    void (GLAPIENTRY * TexCoord4s)(GLshort s, GLshort t, GLshort r, GLshort q);
    void (GLAPIENTRY * TexCoord4sv)(const GLshort *v);
    void (GLAPIENTRY * Vertex2d)(GLdouble x, GLdouble y);
    void (GLAPIENTRY * Vertex2dv)(const GLdouble *v);
    void (GLAPIENTRY * Vertex2f)(GLfloat x, GLfloat y);
    void (GLAPIENTRY * Vertex2fv)(const GLfloat *v);
    void (GLAPIENTRY * Vertex2i)(GLint x, GLint y);
    void (GLAPIENTRY * Vertex2iv)(const GLint *v);
    void (GLAPIENTRY * Vertex2s)(GLshort x, GLshort y);
    void (GLAPIENTRY * Vertex2sv)(const GLshort *v);
    void (GLAPIENTRY * Vertex3d)(GLdouble x, GLdouble y, GLdouble z);
    void (GLAPIENTRY * Vertex3dv)(const GLdouble *v);
    void (GLAPIENTRY * Vertex3f)(GLfloat x, GLfloat y, GLfloat z);
    void (GLAPIENTRY * Vertex3fv)(const GLfloat *v);
    void (GLAPIENTRY * Vertex3i)(GLint x, GLint y, GLint z);
    void (GLAPIENTRY * Vertex3iv)(const GLint *v);
    void (GLAPIENTRY * Vertex3s)(GLshort x, GLshort y, GLshort z);
    void (GLAPIENTRY * Vertex3sv)(const GLshort *v);
    void (GLAPIENTRY * Vertex4d)(GLdouble x, GLdouble y, GLdouble z, GLdouble w);
    void (GLAPIENTRY * Vertex4dv)(const GLdouble *v);
    void (GLAPIENTRY * Vertex4f)(GLfloat x, GLfloat y, GLfloat z, GLfloat w);
    void (GLAPIENTRY * Vertex4fv)(const GLfloat *v);
    void (GLAPIENTRY * Vertex4i)(GLint x, GLint y, GLint z, GLint w);
    void (GLAPIENTRY * Vertex4iv)(const GLint *v);
    void (GLAPIENTRY * Vertex4s)(GLshort x, GLshort y, GLshort z, GLshort w);
    void (GLAPIENTRY * Vertex4sv)(const GLshort *v);
    void (GLAPIENTRY * ClipPlane)(GLenum plane, const GLdouble *equation);
    void (GLAPIENTRY * ColorMaterial)(GLenum face, GLenum mode);
    void (GLAPIENTRY * CullFace)(GLenum mode);
    void (GLAPIENTRY * Fogf)(GLenum pname, GLfloat param);
    void (GLAPIENTRY * Fogfv)(GLenum pname, const GLfloat *params);
    void (GLAPIENTRY * Fogi)(GLenum pname, GLint param);
    void (GLAPIENTRY * Fogiv)(GLenum pname, const GLint *params);
    void (GLAPIENTRY * FrontFace)(GLenum mode);
    void (GLAPIENTRY * Hint)(GLenum target, GLenum mode);
    void (GLAPIENTRY * Lightf)(GLenum light, GLenum pname, GLfloat param);
    void (GLAPIENTRY * Lightfv)(GLenum light, GLenum pname, const GLfloat *params);
    void (GLAPIENTRY * Lighti)(GLenum light, GLenum pname, GLint param);
    void (GLAPIENTRY * Lightiv)(GLenum light, GLenum pname, const GLint *params);
    void (GLAPIENTRY * LightModelf)(GLenum pname, GLfloat param);
    void (GLAPIENTRY * LightModelfv)(GLenum pname, const GLfloat *params);
    void (GLAPIENTRY * LightModeli)(GLenum pname, GLint param);
    void (GLAPIENTRY * LightModeliv)(GLenum pname, const GLint *params);
    void (GLAPIENTRY * LineStipple)(GLint factor, GLushort pattern);
    void (GLAPIENTRY * LineWidth)(GLfloat width);
    void (GLAPIENTRY * Materialf)(GLenum face, GLenum pname, GLfloat param);
    void (GLAPIENTRY * Materialfv)(GLenum face, GLenum pname, const GLfloat *params);
    void (GLAPIENTRY * Materiali)(GLenum face, GLenum pname, GLint param);
    void (GLAPIENTRY * Materialiv)(GLenum face, GLenum pname, const GLint *params);
    void (GLAPIENTRY * PointSize)(GLfloat size);
    void (GLAPIENTRY * PolygonMode)(GLenum face, GLenum mode);
    void (GLAPIENTRY * PolygonStipple)(const GLubyte *mask);
    void (GLAPIENTRY * Scissor)(GLint x, GLint y, GLsizei width, GLsizei height);
    void (GLAPIENTRY * ShadeModel)(GLenum mode);
    void (GLAPIENTRY * TexParameterf)(GLenum target, GLenum pname, GLfloat param);
    void (GLAPIENTRY * TexParameterfv)(GLenum target, GLenum pname, const GLfloat *params);
    void (GLAPIENTRY * TexParameteri)(GLenum target, GLenum pname, GLint param);
    void (GLAPIENTRY * TexParameteriv)(GLenum target, GLenum pname, const GLint *params);
    void (GLAPIENTRY * TexImage1D)(GLenum target, GLint level, GLint internalformat, GLsizei width, GLint border, GLenum format, GLenum type, const void *pixels);
    void (GLAPIENTRY * TexImage2D)(GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height, GLint border, GLenum format, GLenum type, const void *pixels);
    void (GLAPIENTRY * TexEnvf)(GLenum target, GLenum pname, GLfloat param);
    void (GLAPIENTRY * TexEnvfv)(GLenum target, GLenum pname, const GLfloat *params);
    void (GLAPIENTRY * TexEnvi)(GLenum target, GLenum pname, GLint param);
    void (GLAPIENTRY * TexEnviv)(GLenum target, GLenum pname, const GLint *params);
    void (GLAPIENTRY * TexGend)(GLenum coord, GLenum pname, GLdouble param);
    void (GLAPIENTRY * TexGendv)(GLenum coord, GLenum pname, const GLdouble *params);
    void (GLAPIENTRY * TexGenf)(GLenum coord, GLenum pname, GLfloat param);
    void (GLAPIENTRY * TexGenfv)(GLenum coord, GLenum pname, const GLfloat *params);
    void (GLAPIENTRY * TexGeni)(GLenum coord, GLenum pname, GLint param);
    void (GLAPIENTRY * TexGeniv)(GLenum coord, GLenum pname, const GLint *params);
    void (GLAPIENTRY * FeedbackBuffer)(GLsizei size, GLenum type, GLfloat *buffer);
    void (GLAPIENTRY * SelectBuffer)(GLsizei size, GLuint *buffer);
    GLint (GLAPIENTRY * RenderMode)(GLenum mode);
    void (GLAPIENTRY * InitNames)(void);
    void (GLAPIENTRY * LoadName)(GLuint name);
    void (GLAPIENTRY * PassThrough)(GLfloat token);
    void (GLAPIENTRY * PopName)(void);
    void (GLAPIENTRY * PushName)(GLuint name);
    void (GLAPIENTRY * DrawBuffer)(GLenum buf);
    void (GLAPIENTRY * Clear)(GLbitfield mask);
    void (GLAPIENTRY * ClearAccum)(GLfloat red, GLfloat green, GLfloat blue, GLfloat alpha);
    void (GLAPIENTRY * ClearIndex)(GLfloat c);
    void (GLAPIENTRY * ClearColor)(GLfloat red, GLfloat green, GLfloat blue, GLfloat alpha);
    void (GLAPIENTRY * ClearStencil)(GLint s);
    void (GLAPIENTRY * ClearDepth)(GLdouble depth);
    void (GLAPIENTRY * StencilMask)(GLuint mask);
    void (GLAPIENTRY * ColorMask)(GLboolean red, GLboolean green, GLboolean blue, GLboolean alpha);
    void (GLAPIENTRY * DepthMask)(GLboolean flag);
    void (GLAPIENTRY * IndexMask)(GLuint mask);
    void (GLAPIENTRY * Accum)(GLenum op, GLfloat value);
    void (GLAPIENTRY * Disable)(GLenum cap);
    void (GLAPIENTRY * Enable)(GLenum cap);
    void (GLAPIENTRY * Finish)(void);
    void (GLAPIENTRY * Flush)(void);
    void (GLAPIENTRY * PopAttrib)(void);
    void (GLAPIENTRY * PushAttrib)(GLbitfield mask);
    void (GLAPIENTRY * Map1d)(GLenum target, GLdouble u1, GLdouble u2, GLint stride, GLint order, const GLdouble *points);
    void (GLAPIENTRY * Map1f)(GLenum target, GLfloat u1, GLfloat u2, GLint stride, GLint order, const GLfloat *points);
    void (GLAPIENTRY * Map2d)(GLenum target, GLdouble u1, GLdouble u2, GLint ustride, GLint uorder, GLdouble v1, GLdouble v2, GLint vstride, GLint vorder, const GLdouble *points);
    void (GLAPIENTRY * Map2f)(GLenum target, GLfloat u1, GLfloat u2, GLint ustride, GLint uorder, GLfloat v1, GLfloat v2, GLint vstride, GLint vorder, const GLfloat *points);
    void (GLAPIENTRY * MapGrid1d)(GLint un, GLdouble u1, GLdouble u2);
    void (GLAPIENTRY * MapGrid1f)(GLint un, GLfloat u1, GLfloat u2);
    void (GLAPIENTRY * MapGrid2d)(GLint un, GLdouble u1, GLdouble u2, GLint vn, GLdouble v1, GLdouble v2);
    void (GLAPIENTRY * MapGrid2f)(GLint un, GLfloat u1, GLfloat u2, GLint vn, GLfloat v1, GLfloat v2);
    void (GLAPIENTRY * EvalCoord1d)(GLdouble u);
    void (GLAPIENTRY * EvalCoord1dv)(const GLdouble *u);
    void (GLAPIENTRY * EvalCoord1f)(GLfloat u);
    void (GLAPIENTRY * EvalCoord1fv)(const GLfloat *u);
    void (GLAPIENTRY * EvalCoord2d)(GLdouble u, GLdouble v);
    void (GLAPIENTRY * EvalCoord2dv)(const GLdouble *u);
    void (GLAPIENTRY * EvalCoord2f)(GLfloat u, GLfloat v);
    void (GLAPIENTRY * EvalCoord2fv)(const GLfloat *u);
    void (GLAPIENTRY * EvalMesh1)(GLenum mode, GLint i1, GLint i2);
    void (GLAPIENTRY * EvalPoint1)(GLint i);
    void (GLAPIENTRY * EvalMesh2)(GLenum mode, GLint i1, GLint i2, GLint j1, GLint j2);
    void (GLAPIENTRY * EvalPoint2)(GLint i, GLint j);
    void (GLAPIENTRY * AlphaFunc)(GLenum func, GLfloat ref);
    void (GLAPIENTRY * BlendFunc)(GLenum sfactor, GLenum dfactor);
    void (GLAPIENTRY * LogicOp)(GLenum opcode);
    void (GLAPIENTRY * StencilFunc)(GLenum func, GLint ref, GLuint mask);
    void (GLAPIENTRY * StencilOp)(GLenum fail, GLenum zfail, GLenum zpass);
    void (GLAPIENTRY * DepthFunc)(GLenum func);
    void (GLAPIENTRY * PixelZoom)(GLfloat xfactor, GLfloat yfactor);
    void (GLAPIENTRY * PixelTransferf)(GLenum pname, GLfloat param);
    void (GLAPIENTRY * PixelTransferi)(GLenum pname, GLint param);
    void (GLAPIENTRY * PixelStoref)(GLenum pname, GLfloat param);
    void (GLAPIENTRY * PixelStorei)(GLenum pname, GLint param);
    void (GLAPIENTRY * PixelMapfv)(GLenum map, GLsizei mapsize, const GLfloat *values);
    void (GLAPIENTRY * PixelMapuiv)(GLenum map, GLsizei mapsize, const GLuint *values);
    void (GLAPIENTRY * PixelMapusv)(GLenum map, GLsizei mapsize, const GLushort *values);
    void (GLAPIENTRY * ReadBuffer)(GLenum src);
    void (GLAPIENTRY * CopyPixels)(GLint x, GLint y, GLsizei width, GLsizei height, GLenum type);
    void (GLAPIENTRY * ReadPixels)(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, void *pixels);
    void (GLAPIENTRY * DrawPixels)(GLsizei width, GLsizei height, GLenum format, GLenum type, const void *pixels);
    void (GLAPIENTRY * GetBooleanv)(GLenum pname, GLboolean *data);
    void (GLAPIENTRY * GetClipPlane)(GLenum plane, GLdouble *equation);
    void (GLAPIENTRY * GetDoublev)(GLenum pname, GLdouble *data);
    GLenum (GLAPIENTRY * GetError)(void);
    void (GLAPIENTRY * GetFloatv)(GLenum pname, GLfloat *data);
    void (GLAPIENTRY * GetIntegerv)(GLenum pname, GLint *data);
    void (GLAPIENTRY * GetLightfv)(GLenum light, GLenum pname, GLfloat *params);
    void (GLAPIENTRY * GetLightiv)(GLenum light, GLenum pname, GLint *params);
    void (GLAPIENTRY * GetMapdv)(GLenum target, GLenum query, GLdouble *v);
    void (GLAPIENTRY * GetMapfv)(GLenum target, GLenum query, GLfloat *v);
    void (GLAPIENTRY * GetMapiv)(GLenum target, GLenum query, GLint *v);
    void (GLAPIENTRY * GetMaterialfv)(GLenum face, GLenum pname, GLfloat *params);
    void (GLAPIENTRY * GetMaterialiv)(GLenum face, GLenum pname, GLint *params);
    void (GLAPIENTRY * GetPixelMapfv)(GLenum map, GLfloat *values);
    void (GLAPIENTRY * GetPixelMapuiv)(GLenum map, GLuint *values);
    void (GLAPIENTRY * GetPixelMapusv)(GLenum map, GLushort *values);
    void (GLAPIENTRY * GetPolygonStipple)(GLubyte *mask);
    const GLubyte * (GLAPIENTRY * GetString)(GLenum name);
    void (GLAPIENTRY * GetTexEnvfv)(GLenum target, GLenum pname, GLfloat *params);
    void (GLAPIENTRY * GetTexEnviv)(GLenum target, GLenum pname, GLint *params);
    void (GLAPIENTRY * GetTexGendv)(GLenum coord, GLenum pname, GLdouble *params);
    void (GLAPIENTRY * GetTexGenfv)(GLenum coord, GLenum pname, GLfloat *params);
    void (GLAPIENTRY * GetTexGeniv)(GLenum coord, GLenum pname, GLint *params);
    void (GLAPIENTRY * GetTexImage)(GLenum target, GLint level, GLenum format, GLenum type, void *pixels);
    void (GLAPIENTRY * GetTexParameterfv)(GLenum target, GLenum pname, GLfloat *params);
    void (GLAPIENTRY * GetTexParameteriv)(GLenum target, GLenum pname, GLint *params);
    void (GLAPIENTRY * GetTexLevelParameterfv)(GLenum target, GLint level, GLenum pname, GLfloat *params);
    void (GLAPIENTRY * GetTexLevelParameteriv)(GLenum target, GLint level, GLenum pname, GLint *params);
    GLboolean (GLAPIENTRY * IsEnabled)(GLenum cap);
    GLboolean (GLAPIENTRY * IsList)(GLuint list);
    void (GLAPIENTRY * DepthRange)(GLdouble n, GLdouble f);
    void (GLAPIENTRY * Frustum)(GLdouble left, GLdouble right, GLdouble bottom, GLdouble top, GLdouble zNear, GLdouble zFar);
    void (GLAPIENTRY * LoadIdentity)(void);
    void (GLAPIENTRY * LoadMatrixf)(const GLfloat *m);
    void (GLAPIENTRY * LoadMatrixd)(const GLdouble *m);
    void (GLAPIENTRY * MatrixMode)(GLenum mode);
    void (GLAPIENTRY * MultMatrixf)(const GLfloat *m);
    void (GLAPIENTRY * MultMatrixd)(const GLdouble *m);
    void (GLAPIENTRY * Ortho)(GLdouble left, GLdouble right, GLdouble bottom, GLdouble top, GLdouble zNear, GLdouble zFar);
    void (GLAPIENTRY * PopMatrix)(void);
    void (GLAPIENTRY * PushMatrix)(void);
    void (GLAPIENTRY * Rotated)(GLdouble angle, GLdouble x, GLdouble y, GLdouble z);
    void (GLAPIENTRY * Rotatef)(GLfloat angle, GLfloat x, GLfloat y, GLfloat z);
    void (GLAPIENTRY * Scaled)(GLdouble x, GLdouble y, GLdouble z);
    void (GLAPIENTRY * Scalef)(GLfloat x, GLfloat y, GLfloat z);
    void (GLAPIENTRY * Translated)(GLdouble x, GLdouble y, GLdouble z);
    void (GLAPIENTRY * Translatef)(GLfloat x, GLfloat y, GLfloat z);
    void (GLAPIENTRY * Viewport)(GLint x, GLint y, GLsizei width, GLsizei height);
    void (GLAPIENTRY * ArrayElement)(GLint i);
    void (GLAPIENTRY * BindTexture)(GLenum target, GLuint texture);
    void (GLAPIENTRY * ColorPointer)(GLint size, GLenum type, GLsizei stride, const void *pointer);
    void (GLAPIENTRY * DisableClientState)(GLenum array);
    void (GLAPIENTRY * DrawArrays)(GLenum mode, GLint first, GLsizei count);
    void (GLAPIENTRY * DrawElements)(GLenum mode, GLsizei count, GLenum type, const void *indices);
    void (GLAPIENTRY * EdgeFlagPointer)(GLsizei stride, const void *pointer);
    void (GLAPIENTRY * EnableClientState)(GLenum array);
    void (GLAPIENTRY * IndexPointer)(GLenum type, GLsizei stride, const void *pointer);
    void (GLAPIENTRY * Indexub)(GLubyte c);
    void (GLAPIENTRY * Indexubv)(const GLubyte *c);
    void (GLAPIENTRY * InterleavedArrays)(GLenum format, GLsizei stride, const void *pointer);
    void (GLAPIENTRY * NormalPointer)(GLenum type, GLsizei stride, const void *pointer);
    void (GLAPIENTRY * PolygonOffset)(GLfloat factor, GLfloat units);
    void (GLAPIENTRY * TexCoordPointer)(GLint size, GLenum type, GLsizei stride, const void *pointer);
    void (GLAPIENTRY * VertexPointer)(GLint size, GLenum type, GLsizei stride, const void *pointer);
    GLboolean (GLAPIENTRY * AreTexturesResident)(GLsizei n, const GLuint *textures, GLboolean *residences);
    void (GLAPIENTRY * CopyTexImage1D)(GLenum target, GLint level, GLenum internalformat, GLint x, GLint y, GLsizei width, GLint border);
    void (GLAPIENTRY * CopyTexImage2D)(GLenum target, GLint level, GLenum internalformat, GLint x, GLint y, GLsizei width, GLsizei height, GLint border);
    void (GLAPIENTRY * CopyTexSubImage1D)(GLenum target, GLint level, GLint xoffset, GLint x, GLint y, GLsizei width);
    void (GLAPIENTRY * CopyTexSubImage2D)(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLint x, GLint y, GLsizei width, GLsizei height);
    void (GLAPIENTRY * DeleteTextures)(GLsizei n, const GLuint *textures);
    void (GLAPIENTRY * GenTextures)(GLsizei n, GLuint *textures);
    void (GLAPIENTRY * GetPointerv)(GLenum pname, void **params);
    GLboolean (GLAPIENTRY * IsTexture)(GLuint texture);
    void (GLAPIENTRY * PrioritizeTextures)(GLsizei n, const GLuint *textures, const GLfloat *priorities);
    void (GLAPIENTRY * TexSubImage1D)(GLenum target, GLint level, GLint xoffset, GLsizei width, GLenum format, GLenum type, const void *pixels);
    void (GLAPIENTRY * TexSubImage2D)(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLsizei width, GLsizei height, GLenum format, GLenum type, const void *pixels);
    void (GLAPIENTRY * PopClientAttrib)(void);
    void (GLAPIENTRY * PushClientAttrib)(GLbitfield mask);
};

typedef struct __GLdispatchTableRec GLDISPATCHTABLE;

C_ASSERT(sizeof(GLDISPATCHTABLE) == OPENGL_VERSION_110_ENTRIES * sizeof(void *));

#define ALL_ICD_GL_FUNCS \
    USE_ICD_GL_FUNC(NewList) \
    USE_ICD_GL_FUNC(EndList) \
    USE_ICD_GL_FUNC(CallList) \
    USE_ICD_GL_FUNC(CallLists) \
    USE_ICD_GL_FUNC(DeleteLists) \
    USE_ICD_GL_FUNC(GenLists) \
    USE_ICD_GL_FUNC(ListBase) \
    USE_ICD_GL_FUNC(Begin) \
    USE_ICD_GL_FUNC(Bitmap) \
    USE_ICD_GL_FUNC(Color3b) \
    USE_ICD_GL_FUNC(Color3bv) \
    USE_ICD_GL_FUNC(Color3d) \
    USE_ICD_GL_FUNC(Color3dv) \
    USE_ICD_GL_FUNC(Color3f) \
    USE_ICD_GL_FUNC(Color3fv) \
    USE_ICD_GL_FUNC(Color3i) \
    USE_ICD_GL_FUNC(Color3iv) \
    USE_ICD_GL_FUNC(Color3s) \
    USE_ICD_GL_FUNC(Color3sv) \
    USE_ICD_GL_FUNC(Color3ub) \
    USE_ICD_GL_FUNC(Color3ubv) \
    USE_ICD_GL_FUNC(Color3ui) \
    USE_ICD_GL_FUNC(Color3uiv) \
    USE_ICD_GL_FUNC(Color3us) \
    USE_ICD_GL_FUNC(Color3usv) \
    USE_ICD_GL_FUNC(Color4b) \
    USE_ICD_GL_FUNC(Color4bv) \
    USE_ICD_GL_FUNC(Color4d) \
    USE_ICD_GL_FUNC(Color4dv) \
    USE_ICD_GL_FUNC(Color4f) \
    USE_ICD_GL_FUNC(Color4fv) \
    USE_ICD_GL_FUNC(Color4i) \
    USE_ICD_GL_FUNC(Color4iv) \
    USE_ICD_GL_FUNC(Color4s) \
    USE_ICD_GL_FUNC(Color4sv) \
    USE_ICD_GL_FUNC(Color4ub) \
    USE_ICD_GL_FUNC(Color4ubv) \
    USE_ICD_GL_FUNC(Color4ui) \
    USE_ICD_GL_FUNC(Color4uiv) \
    USE_ICD_GL_FUNC(Color4us) \
    USE_ICD_GL_FUNC(Color4usv) \
    USE_ICD_GL_FUNC(EdgeFlag) \
    USE_ICD_GL_FUNC(EdgeFlagv) \
    USE_ICD_GL_FUNC(End) \
    USE_ICD_GL_FUNC(Indexd) \
    USE_ICD_GL_FUNC(Indexdv) \
    USE_ICD_GL_FUNC(Indexf) \
    USE_ICD_GL_FUNC(Indexfv) \
    USE_ICD_GL_FUNC(Indexi) \
    USE_ICD_GL_FUNC(Indexiv) \
    USE_ICD_GL_FUNC(Indexs) \
    USE_ICD_GL_FUNC(Indexsv) \
    USE_ICD_GL_FUNC(Normal3b) \
    USE_ICD_GL_FUNC(Normal3bv) \
    USE_ICD_GL_FUNC(Normal3d) \
    USE_ICD_GL_FUNC(Normal3dv) \
    USE_ICD_GL_FUNC(Normal3f) \
    USE_ICD_GL_FUNC(Normal3fv) \
    USE_ICD_GL_FUNC(Normal3i) \
    USE_ICD_GL_FUNC(Normal3iv) \
    USE_ICD_GL_FUNC(Normal3s) \
    USE_ICD_GL_FUNC(Normal3sv) \
    USE_ICD_GL_FUNC(RasterPos2d) \
    USE_ICD_GL_FUNC(RasterPos2dv) \
    USE_ICD_GL_FUNC(RasterPos2f) \
    USE_ICD_GL_FUNC(RasterPos2fv) \
    USE_ICD_GL_FUNC(RasterPos2i) \
    USE_ICD_GL_FUNC(RasterPos2iv) \
    USE_ICD_GL_FUNC(RasterPos2s) \
    USE_ICD_GL_FUNC(RasterPos2sv) \
    USE_ICD_GL_FUNC(RasterPos3d) \
    USE_ICD_GL_FUNC(RasterPos3dv) \
    USE_ICD_GL_FUNC(RasterPos3f) \
    USE_ICD_GL_FUNC(RasterPos3fv) \
    USE_ICD_GL_FUNC(RasterPos3i) \
    USE_ICD_GL_FUNC(RasterPos3iv) \
    USE_ICD_GL_FUNC(RasterPos3s) \
    USE_ICD_GL_FUNC(RasterPos3sv) \
    USE_ICD_GL_FUNC(RasterPos4d) \
    USE_ICD_GL_FUNC(RasterPos4dv) \
    USE_ICD_GL_FUNC(RasterPos4f) \
    USE_ICD_GL_FUNC(RasterPos4fv) \
    USE_ICD_GL_FUNC(RasterPos4i) \
    USE_ICD_GL_FUNC(RasterPos4iv) \
    USE_ICD_GL_FUNC(RasterPos4s) \
    USE_ICD_GL_FUNC(RasterPos4sv) \
    USE_ICD_GL_FUNC(Rectd) \
    USE_ICD_GL_FUNC(Rectdv) \
    USE_ICD_GL_FUNC(Rectf) \
    USE_ICD_GL_FUNC(Rectfv) \
    USE_ICD_GL_FUNC(Recti) \
    USE_ICD_GL_FUNC(Rectiv) \
    USE_ICD_GL_FUNC(Rects) \
    USE_ICD_GL_FUNC(Rectsv) \
    USE_ICD_GL_FUNC(TexCoord1d) \
    USE_ICD_GL_FUNC(TexCoord1dv) \
    USE_ICD_GL_FUNC(TexCoord1f) \
    USE_ICD_GL_FUNC(TexCoord1fv) \
    USE_ICD_GL_FUNC(TexCoord1i) \
    USE_ICD_GL_FUNC(TexCoord1iv) \
    USE_ICD_GL_FUNC(TexCoord1s) \
    USE_ICD_GL_FUNC(TexCoord1sv) \
    USE_ICD_GL_FUNC(TexCoord2d) \
    USE_ICD_GL_FUNC(TexCoord2dv) \
    USE_ICD_GL_FUNC(TexCoord2f) \
    USE_ICD_GL_FUNC(TexCoord2fv) \
    USE_ICD_GL_FUNC(TexCoord2i) \
    USE_ICD_GL_FUNC(TexCoord2iv) \
    USE_ICD_GL_FUNC(TexCoord2s) \
    USE_ICD_GL_FUNC(TexCoord2sv) \
    USE_ICD_GL_FUNC(TexCoord3d) \
    USE_ICD_GL_FUNC(TexCoord3dv) \
    USE_ICD_GL_FUNC(TexCoord3f) \
    USE_ICD_GL_FUNC(TexCoord3fv) \
    USE_ICD_GL_FUNC(TexCoord3i) \
    USE_ICD_GL_FUNC(TexCoord3iv) \
    USE_ICD_GL_FUNC(TexCoord3s) \
    USE_ICD_GL_FUNC(TexCoord3sv) \
    USE_ICD_GL_FUNC(TexCoord4d) \
    USE_ICD_GL_FUNC(TexCoord4dv) \
    USE_ICD_GL_FUNC(TexCoord4f) \
    USE_ICD_GL_FUNC(TexCoord4fv) \
    USE_ICD_GL_FUNC(TexCoord4i) \
    USE_ICD_GL_FUNC(TexCoord4iv) \
    USE_ICD_GL_FUNC(TexCoord4s) \
    USE_ICD_GL_FUNC(TexCoord4sv) \
    USE_ICD_GL_FUNC(Vertex2d) \
    USE_ICD_GL_FUNC(Vertex2dv) \
    USE_ICD_GL_FUNC(Vertex2f) \
    USE_ICD_GL_FUNC(Vertex2fv) \
    USE_ICD_GL_FUNC(Vertex2i) \
    USE_ICD_GL_FUNC(Vertex2iv) \
    USE_ICD_GL_FUNC(Vertex2s) \
    USE_ICD_GL_FUNC(Vertex2sv) \
    USE_ICD_GL_FUNC(Vertex3d) \
    USE_ICD_GL_FUNC(Vertex3dv) \
    USE_ICD_GL_FUNC(Vertex3f) \
    USE_ICD_GL_FUNC(Vertex3fv) \
    USE_ICD_GL_FUNC(Vertex3i) \
    USE_ICD_GL_FUNC(Vertex3iv) \
    USE_ICD_GL_FUNC(Vertex3s) \
    USE_ICD_GL_FUNC(Vertex3sv) \
    USE_ICD_GL_FUNC(Vertex4d) \
    USE_ICD_GL_FUNC(Vertex4dv) \
    USE_ICD_GL_FUNC(Vertex4f) \
    USE_ICD_GL_FUNC(Vertex4fv) \
    USE_ICD_GL_FUNC(Vertex4i) \
    USE_ICD_GL_FUNC(Vertex4iv) \
    USE_ICD_GL_FUNC(Vertex4s) \
    USE_ICD_GL_FUNC(Vertex4sv) \
    USE_ICD_GL_FUNC(ClipPlane) \
    USE_ICD_GL_FUNC(ColorMaterial) \
    USE_ICD_GL_FUNC(CullFace) \
    USE_ICD_GL_FUNC(Fogf) \
    USE_ICD_GL_FUNC(Fogfv) \
    USE_ICD_GL_FUNC(Fogi) \
    USE_ICD_GL_FUNC(Fogiv) \
    USE_ICD_GL_FUNC(FrontFace) \
    USE_ICD_GL_FUNC(Hint) \
    USE_ICD_GL_FUNC(Lightf) \
    USE_ICD_GL_FUNC(Lightfv) \
    USE_ICD_GL_FUNC(Lighti) \
    USE_ICD_GL_FUNC(Lightiv) \
    USE_ICD_GL_FUNC(LightModelf) \
    USE_ICD_GL_FUNC(LightModelfv) \
    USE_ICD_GL_FUNC(LightModeli) \
    USE_ICD_GL_FUNC(LightModeliv) \
    USE_ICD_GL_FUNC(LineStipple) \
    USE_ICD_GL_FUNC(LineWidth) \
    USE_ICD_GL_FUNC(Materialf) \
    USE_ICD_GL_FUNC(Materialfv) \
    USE_ICD_GL_FUNC(Materiali) \
    USE_ICD_GL_FUNC(Materialiv) \
    USE_ICD_GL_FUNC(PointSize) \
    USE_ICD_GL_FUNC(PolygonMode) \
    USE_ICD_GL_FUNC(PolygonStipple) \
    USE_ICD_GL_FUNC(Scissor) \
    USE_ICD_GL_FUNC(ShadeModel) \
    USE_ICD_GL_FUNC(TexParameterf) \
    USE_ICD_GL_FUNC(TexParameterfv) \
    USE_ICD_GL_FUNC(TexParameteri) \
    USE_ICD_GL_FUNC(TexParameteriv) \
    USE_ICD_GL_FUNC(TexImage1D) \
    USE_ICD_GL_FUNC(TexImage2D) \
    USE_ICD_GL_FUNC(TexEnvf) \
    USE_ICD_GL_FUNC(TexEnvfv) \
    USE_ICD_GL_FUNC(TexEnvi) \
    USE_ICD_GL_FUNC(TexEnviv) \
    USE_ICD_GL_FUNC(TexGend) \
    USE_ICD_GL_FUNC(TexGendv) \
    USE_ICD_GL_FUNC(TexGenf) \
    USE_ICD_GL_FUNC(TexGenfv) \
    USE_ICD_GL_FUNC(TexGeni) \
    USE_ICD_GL_FUNC(TexGeniv) \
    USE_ICD_GL_FUNC(FeedbackBuffer) \
    USE_ICD_GL_FUNC(SelectBuffer) \
    USE_ICD_GL_FUNC(RenderMode) \
    USE_ICD_GL_FUNC(InitNames) \
    USE_ICD_GL_FUNC(LoadName) \
    USE_ICD_GL_FUNC(PassThrough) \
    USE_ICD_GL_FUNC(PopName) \
    USE_ICD_GL_FUNC(PushName) \
    USE_ICD_GL_FUNC(DrawBuffer) \
    USE_ICD_GL_FUNC(Clear) \
    USE_ICD_GL_FUNC(ClearAccum) \
    USE_ICD_GL_FUNC(ClearIndex) \
    USE_ICD_GL_FUNC(ClearColor) \
    USE_ICD_GL_FUNC(ClearStencil) \
    USE_ICD_GL_FUNC(ClearDepth) \
    USE_ICD_GL_FUNC(StencilMask) \
    USE_ICD_GL_FUNC(ColorMask) \
    USE_ICD_GL_FUNC(DepthMask) \
    USE_ICD_GL_FUNC(IndexMask) \
    USE_ICD_GL_FUNC(Accum) \
    USE_ICD_GL_FUNC(Disable) \
    USE_ICD_GL_FUNC(Enable) \
    USE_ICD_GL_FUNC(Finish) \
    USE_ICD_GL_FUNC(Flush) \
    USE_ICD_GL_FUNC(PopAttrib) \
    USE_ICD_GL_FUNC(PushAttrib) \
    USE_ICD_GL_FUNC(Map1d) \
    USE_ICD_GL_FUNC(Map1f) \
    USE_ICD_GL_FUNC(Map2d) \
    USE_ICD_GL_FUNC(Map2f) \
    USE_ICD_GL_FUNC(MapGrid1d) \
    USE_ICD_GL_FUNC(MapGrid1f) \
    USE_ICD_GL_FUNC(MapGrid2d) \
    USE_ICD_GL_FUNC(MapGrid2f) \
    USE_ICD_GL_FUNC(EvalCoord1d) \
    USE_ICD_GL_FUNC(EvalCoord1dv) \
    USE_ICD_GL_FUNC(EvalCoord1f) \
    USE_ICD_GL_FUNC(EvalCoord1fv) \
    USE_ICD_GL_FUNC(EvalCoord2d) \
    USE_ICD_GL_FUNC(EvalCoord2dv) \
    USE_ICD_GL_FUNC(EvalCoord2f) \
    USE_ICD_GL_FUNC(EvalCoord2fv) \
    USE_ICD_GL_FUNC(EvalMesh1) \
    USE_ICD_GL_FUNC(EvalPoint1) \
    USE_ICD_GL_FUNC(EvalMesh2) \
    USE_ICD_GL_FUNC(EvalPoint2) \
    USE_ICD_GL_FUNC(AlphaFunc) \
    USE_ICD_GL_FUNC(BlendFunc) \
    USE_ICD_GL_FUNC(LogicOp) \
    USE_ICD_GL_FUNC(StencilFunc) \
    USE_ICD_GL_FUNC(StencilOp) \
    USE_ICD_GL_FUNC(DepthFunc) \
    USE_ICD_GL_FUNC(PixelZoom) \
    USE_ICD_GL_FUNC(PixelTransferf) \
    USE_ICD_GL_FUNC(PixelTransferi) \
    USE_ICD_GL_FUNC(PixelStoref) \
    USE_ICD_GL_FUNC(PixelStorei) \
    USE_ICD_GL_FUNC(PixelMapfv) \
    USE_ICD_GL_FUNC(PixelMapuiv) \
    USE_ICD_GL_FUNC(PixelMapusv) \
    USE_ICD_GL_FUNC(ReadBuffer) \
    USE_ICD_GL_FUNC(CopyPixels) \
    USE_ICD_GL_FUNC(ReadPixels) \
    USE_ICD_GL_FUNC(DrawPixels) \
    USE_ICD_GL_FUNC(GetBooleanv) \
    USE_ICD_GL_FUNC(GetClipPlane) \
    USE_ICD_GL_FUNC(GetDoublev) \
    USE_ICD_GL_FUNC(GetError) \
    USE_ICD_GL_FUNC(GetFloatv) \
    USE_ICD_GL_FUNC(GetIntegerv) \
    USE_ICD_GL_FUNC(GetLightfv) \
    USE_ICD_GL_FUNC(GetLightiv) \
    USE_ICD_GL_FUNC(GetMapdv) \
    USE_ICD_GL_FUNC(GetMapfv) \
    USE_ICD_GL_FUNC(GetMapiv) \
    USE_ICD_GL_FUNC(GetMaterialfv) \
    USE_ICD_GL_FUNC(GetMaterialiv) \
    USE_ICD_GL_FUNC(GetPixelMapfv) \
    USE_ICD_GL_FUNC(GetPixelMapuiv) \
    USE_ICD_GL_FUNC(GetPixelMapusv) \
    USE_ICD_GL_FUNC(GetPolygonStipple) \
    USE_ICD_GL_FUNC(GetString) \
    USE_ICD_GL_FUNC(GetTexEnvfv) \
    USE_ICD_GL_FUNC(GetTexEnviv) \
    USE_ICD_GL_FUNC(GetTexGendv) \
    USE_ICD_GL_FUNC(GetTexGenfv) \
    USE_ICD_GL_FUNC(GetTexGeniv) \
    USE_ICD_GL_FUNC(GetTexImage) \
    USE_ICD_GL_FUNC(GetTexParameterfv) \
    USE_ICD_GL_FUNC(GetTexParameteriv) \
    USE_ICD_GL_FUNC(GetTexLevelParameterfv) \
    USE_ICD_GL_FUNC(GetTexLevelParameteriv) \
    USE_ICD_GL_FUNC(IsEnabled) \
    USE_ICD_GL_FUNC(IsList) \
    USE_ICD_GL_FUNC(DepthRange) \
    USE_ICD_GL_FUNC(Frustum) \
    USE_ICD_GL_FUNC(LoadIdentity) \
    USE_ICD_GL_FUNC(LoadMatrixf) \
    USE_ICD_GL_FUNC(LoadMatrixd) \
    USE_ICD_GL_FUNC(MatrixMode) \
    USE_ICD_GL_FUNC(MultMatrixf) \
    USE_ICD_GL_FUNC(MultMatrixd) \
    USE_ICD_GL_FUNC(Ortho) \
    USE_ICD_GL_FUNC(PopMatrix) \
    USE_ICD_GL_FUNC(PushMatrix) \
    USE_ICD_GL_FUNC(Rotated) \
    USE_ICD_GL_FUNC(Rotatef) \
    USE_ICD_GL_FUNC(Scaled) \
    USE_ICD_GL_FUNC(Scalef) \
    USE_ICD_GL_FUNC(Translated) \
    USE_ICD_GL_FUNC(Translatef) \
    USE_ICD_GL_FUNC(Viewport) \
    USE_ICD_GL_FUNC(ArrayElement) \
    USE_ICD_GL_FUNC(BindTexture) \
    USE_ICD_GL_FUNC(ColorPointer) \
    USE_ICD_GL_FUNC(DisableClientState) \
    USE_ICD_GL_FUNC(DrawArrays) \
    USE_ICD_GL_FUNC(DrawElements) \
    USE_ICD_GL_FUNC(EdgeFlagPointer) \
    USE_ICD_GL_FUNC(EnableClientState) \
    USE_ICD_GL_FUNC(IndexPointer) \
    USE_ICD_GL_FUNC(Indexub) \
    USE_ICD_GL_FUNC(Indexubv) \
    USE_ICD_GL_FUNC(InterleavedArrays) \
    USE_ICD_GL_FUNC(NormalPointer) \
    USE_ICD_GL_FUNC(PolygonOffset) \
    USE_ICD_GL_FUNC(TexCoordPointer) \
    USE_ICD_GL_FUNC(VertexPointer) \
    USE_ICD_GL_FUNC(AreTexturesResident) \
    USE_ICD_GL_FUNC(CopyTexImage1D) \
    USE_ICD_GL_FUNC(CopyTexImage2D) \
    USE_ICD_GL_FUNC(CopyTexSubImage1D) \
    USE_ICD_GL_FUNC(CopyTexSubImage2D) \
    USE_ICD_GL_FUNC(DeleteTextures) \
    USE_ICD_GL_FUNC(GenTextures) \
    USE_ICD_GL_FUNC(GetPointerv) \
    USE_ICD_GL_FUNC(IsTexture) \
    USE_ICD_GL_FUNC(PrioritizeTextures) \
    USE_ICD_GL_FUNC(TexSubImage1D) \
    USE_ICD_GL_FUNC(TexSubImage2D) \
    USE_ICD_GL_FUNC(PopClientAttrib) \
    USE_ICD_GL_FUNC(PushClientAttrib)

typedef struct _GLCLTPROCTABLE
{
    int cEntries;
    GLDISPATCHTABLE glDispatchTable;
} GLCLTPROCTABLE, *PGLCLTPROCTABLE;

typedef VOID (APIENTRY *PFN_SETPROCTABLE)(const GLCLTPROCTABLE *);

DECLARE_HANDLE(DHGLRC);

typedef struct _WGL_PRESENTBUFFERS_CB
{
    UINT Version;
    UINT SyncType;
    LUID AdapterLuid;
    PVOID PrivateData;
    RECT UpdateRect;
} WGL_PRESENTBUFFERS_CB, *PWGL_PRESENTBUFFERS_CB;

#define WGL_PRESENTBUFFERS_CB_RETAINED_VERSION 4

typedef struct _WGL_PRESENTBUFFERS_CB_RETAINED
{
    WGL_PRESENTBUFFERS_CB Base;
    HANDLE SharedSurface;
    UINT Width;
    UINT Height;
    HANDLE ReleaseEvent;
    HANDLE CompletionEvent;
    UINT Flags;
} WGL_PRESENTBUFFERS_CB_RETAINED, *PWGL_PRESENTBUFFERS_CB_RETAINED;

#define WGL_PRESENTBUFFERS_SCANOUT 0x00000001u

typedef struct _WGL_PRESENTBUFFERS
{
    HANDLE hSurface;
    LUID AdapterLuid;
    ULONGLONG PresentToken;
    PVOID PrivateData;
} WGL_PRESENTBUFFERS, *PWGL_PRESENTBUFFERS;

#define WGL_PRESENTBUFFERS2_VERSION 1

typedef struct _WGL_PRESENTBUFFERS2
{
    UINT Size;
    UINT Version;
    HANDLE hSurface;
    LUID AdapterLuid;
    ULONGLONG PresentToken;
    PVOID PrivateData;
    HANDLE CompletionEvent;
} WGL_PRESENTBUFFERS2, *PWGL_PRESENTBUFFERS2;

typedef struct _WGL_CHECKFULLSCREENSUPPORT_CB
{
    UINT Version;
    LUID AdapterLuid;
    UINT hDevice;
    HMONITOR hMonitor;
    UINT VidPnSourceId;
} WGL_CHECKFULLSCREENSUPPORT_CB, *PWGL_CHECKFULLSCREENSUPPORT_CB;

#define WGL_MAX_BROADCAST_CONTEXT 64

typedef struct _WGL_PRESENTTOREDIRECTIONSURFACE_CB
{
    UINT Version;
    UINT hContext;
    UINT hSource;
    UINT hDestination;
    HANDLE hSharedHandle;
    UINT64 UpdateId;
    RECT UpdateRect;
    UINT BroadcastContextCount;
    UINT BroadcastContext[WGL_MAX_BROADCAST_CONTEXT];
    UINT BroadcastSrcAllocation[WGL_MAX_BROADCAST_CONTEXT];
    UINT BroadcastDstAllocation[WGL_MAX_BROADCAST_CONTEXT];
    UINT PrivateDriverDataSize;
    PVOID PrivateDriverData;
} WGL_PRESENTTOREDIRECTIONSURFACE_CB, *PWGL_PRESENTTOREDIRECTIONSURFACE_CB;

typedef struct _WGL_SUBMITPRESENTTOREDIRECTIONSURFACE_CB
{
    UINT Version;
    HANDLE hSharedHandle;
    UINT64 UpdateId;
    RECT UpdateRect;
    UINT BroadcastHwQueueCount;
    UINT *BroadcastHwQueue;
    UINT *BroadcastSrcAllocation;
    UINT *BroadcastDstAllocation;
    UINT PrivateDriverDataSize;
    PVOID PrivateDriverData;
} WGL_SUBMITPRESENTTOREDIRECTIONSURFACE_CB, *PWGL_SUBMITPRESENTTOREDIRECTIONSURFACE_CB;
