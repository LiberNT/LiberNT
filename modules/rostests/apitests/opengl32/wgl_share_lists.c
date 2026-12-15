/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sharing display lists between contexts of different pixel formats
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <GL/gl.h>
#include <wine/test.h>

typedef struct _GL_WINDOW
{
    HWND Window;
    HDC Dc;
    HGLRC Context;
} GL_WINDOW;

static int find_other_format(HDC dc, int reference, BOOL double_buffer)
{
    PIXELFORMATDESCRIPTOR first, pfd;
    const DWORD needed = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL;
    const DWORD origin = PFD_GENERIC_FORMAT | PFD_GENERIC_ACCELERATED;
    int i, count;

    count = DescribePixelFormat(dc, reference, sizeof(first), &first);
    for (i = 1; i <= count; ++i)
    {
        if (i == reference || !DescribePixelFormat(dc, i, sizeof(pfd), &pfd))
            continue;
        if ((pfd.dwFlags & needed) != needed || pfd.iPixelType != first.iPixelType ||
            pfd.cColorBits != first.cColorBits)
        {
            continue;
        }
        if ((pfd.dwFlags & origin) != (first.dwFlags & origin) ||
            ((pfd.dwFlags & PFD_DOUBLEBUFFER) != 0) != double_buffer)
        {
            continue;
        }
        return i;
    }
    return 0;
}

static BOOL open_window(GL_WINDOW *gl, int format)
{
    PIXELFORMATDESCRIPTOR pfd;
    BOOL ret;

    gl->Window = CreateWindowA("static", "WGL share lists", WS_POPUP, 0, 0, 64, 64, NULL, NULL, NULL, NULL);
    gl->Dc = GetDC(gl->Window);
    ok(gl->Dc != NULL, "No window DC: %lu\n", GetLastError());
    ret = DescribePixelFormat(gl->Dc, format, sizeof(pfd), &pfd) && SetPixelFormat(gl->Dc, format, &pfd);
    ok(ret, "SetPixelFormat(%d) failed: %lu\n", format, GetLastError());
    gl->Context = ret ? wglCreateContext(gl->Dc) : NULL;
    ok(gl->Context != NULL, "wglCreateContext failed for format %d: %lu\n", format, GetLastError());
    return gl->Context != NULL;
}

static void close_window(GL_WINDOW *gl)
{
    if (gl->Context)
        wglDeleteContext(gl->Context);
    if (gl->Dc)
        ReleaseDC(gl->Window, gl->Dc);
    if (gl->Window)
        DestroyWindow(gl->Window);
}

static void test_share(const char *name, int source_format, int target_format)
{
    GL_WINDOW source = {0}, target = {0};
    GLuint list = 0;
    BOOL ret;

    winetest_push_context("%s, formats %d and %d", name, source_format, target_format);
    if (open_window(&source, source_format) && open_window(&target, target_format))
    {
        SetLastError(0xdeadbeef);
        ret = wglShareLists(source.Context, target.Context);
        ok(ret, "wglShareLists failed: %lu\n", GetLastError());

        ret = wglMakeCurrent(source.Dc, source.Context);
        ok(ret, "Source context not current: %lu\n", GetLastError());
        if (ret)
        {
            list = glGenLists(1);
            ok(list != 0, "glGenLists failed: %#x\n", glGetError());
            glNewList(list, GL_COMPILE);
            glEndList();
        }

        ret = wglMakeCurrent(target.Dc, target.Context);
        ok(ret, "Target context not current: %lu\n", GetLastError());
        if (ret)
            ok(glIsList(list), "List %u is not shared\n", list);
        wglMakeCurrent(NULL, NULL);
    }
    close_window(&target);
    close_window(&source);
    winetest_pop_context();
}

static GLuint make_list(GL_WINDOW *gl)
{
    GLuint list;

    ok(wglMakeCurrent(gl->Dc, gl->Context), "Context not current: %lu\n", GetLastError());
    list = glGenLists(1);
    ok(list != 0, "glGenLists failed: %#x\n", glGetError());
    glNewList(list, GL_COMPILE);
    glColor3f(1.0f, 0.0f, 1.0f);
    glEndList();
    return list;
}

static void check_list(GL_WINDOW *gl, GLuint list, BOOL shared, const char *name)
{
    GLfloat color[4] = {0};

    ok(wglMakeCurrent(gl->Dc, gl->Context), "Context not current: %lu\n", GetLastError());
    ok(glIsList(list) == shared, "%s: list %u known %d, expected %d\n", name, list, glIsList(list), shared);
    if (!shared)
        return;
    glColor3f(0.0f, 0.0f, 0.0f);
    glCallList(list);
    glGetFloatv(GL_CURRENT_COLOR, color);
    ok(color[0] == 1.0f && color[1] == 0.0f && color[2] == 1.0f,
       "%s: list %u set color %f %f %f\n", name, list, color[0], color[1], color[2]);
}

static void test_objects(int format, BOOL generic)
{
    GL_WINDOW first = {0}, second = {0}, third = {0};
    GLuint before, after, texture = 0;
    GLint bound = -1, width = -1;
    const GLubyte texels[16] = {0xff, 0x00, 0xff, 0xff};
    GLubyte texel[4] = {0};
    BOOL ret;

    if (!open_window(&first, format) || !open_window(&second, format) || !open_window(&third, format))
    {
        close_window(&third);
        close_window(&second);
        close_window(&first);
        return;
    }

    before = make_list(&first);
    wglMakeCurrent(NULL, NULL);
    ok(wglShareLists(first.Context, second.Context), "wglShareLists failed: %lu\n", GetLastError());
    check_list(&second, before, TRUE, "Made before sharing");

    after = make_list(&second);
    ok(after != before, "List %u handed out twice\n", after);
    check_list(&first, after, TRUE, "Made by the target");

    glGenTextures(1, &texture);
    ok(texture != 0, "glGenTextures failed: %#x\n", glGetError());
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, texels);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, texels);
    glFinish();
    ok(wglMakeCurrent(second.Dc, second.Context), "Context not current: %lu\n", GetLastError());
    ok(glIsTexture(texture), "Texture %u is not shared\n", texture);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
    ok(bound == 0, "Texture %d bound in the target\n", bound);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &width);
    ok(width == 0 || !generic, "Texture 0 is shared, width %d\n", width);
    glBindTexture(GL_TEXTURE_2D, texture);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &width);
    ok(width == 1, "Texture %u has width %d\n", texture, width);
    if (width == 1)
        glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, texel);
    ok(!memcmp(texel, texels, sizeof(texel)), "Texel %02x %02x %02x %02x\n", texel[0], texel[1], texel[2], texel[3]);

    ok(wglShareLists(second.Context, third.Context), "Sharing with a third context failed: %lu\n", GetLastError());
    check_list(&third, before, TRUE, "Third context");

    glDeleteLists(before, 1);
    check_list(&first, before, FALSE, "Deleted by the third context");

    wglMakeCurrent(NULL, NULL);
    ret = wglDeleteContext(first.Context);
    ok(ret, "wglDeleteContext failed: %lu\n", GetLastError());
    first.Context = NULL;
    check_list(&second, after, TRUE, "First context deleted");
    ok(glIsTexture(texture), "Texture %u lost with the first context\n", texture);

    wglMakeCurrent(NULL, NULL);
    close_window(&third);
    close_window(&second);
    close_window(&first);
}

static void check_refused(GL_WINDOW *source, GL_WINDOW *target, const char *name)
{
    DWORD error;
    BOOL ret;

    wglMakeCurrent(NULL, NULL);
    SetLastError(0xdeadbeef);
    ret = wglShareLists(source->Context, target->Context);
    error = GetLastError();
    ok(!ret && error == ERROR_INVALID_PARAMETER, "%s: %d, error %lu\n", name, ret, error);
}

static void test_generic_rules(int format)
{
    GL_WINDOW source = {0}, lists = {0}, textures = {0}, target = {0};
    GLuint list, texture = 0;

    if (open_window(&source, format) && open_window(&lists, format) &&
        open_window(&textures, format) && open_window(&target, format))
    {
        list = make_list(&lists);
        check_refused(&source, &lists, "Target with a list");
        check_list(&lists, list, TRUE, "Refused target");

        ok(wglMakeCurrent(textures.Dc, textures.Context), "Context not current: %lu\n", GetLastError());
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        check_refused(&source, &textures, "Target with a texture");
        ok(wglMakeCurrent(textures.Dc, textures.Context), "Context not current: %lu\n", GetLastError());
        ok(glIsTexture(texture), "Refused target lost texture %u\n", texture);
        wglMakeCurrent(NULL, NULL);

        ok(wglShareLists(source.Context, target.Context), "wglShareLists failed: %lu\n", GetLastError());
        check_refused(&source, &target, "Shared twice");
        check_refused(&lists, &target, "Shared with another context");

        ok(wglDeleteContext(target.Context), "wglDeleteContext failed: %lu\n", GetLastError());
        target.Context = wglCreateContext(target.Dc);
        ok(wglShareLists(target.Context, source.Context),
           "Target without a partner anymore: error %lu\n", GetLastError());
    }
    close_window(&target);
    close_window(&textures);
    close_window(&lists);
    close_window(&source);
}

START_TEST(wgl_share_lists)
{
    PIXELFORMATDESCRIPTOR pfd = {0};
    int format, other_double, other_single;
    BOOL generic;
    HDC dc;

    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cDepthBits = 24;

    dc = GetDC(NULL);
    format = ChoosePixelFormat(dc, &pfd);
    ok(format != 0, "ChoosePixelFormat failed: %lu\n", GetLastError());
    other_double = format ? find_other_format(dc, format, TRUE) : 0;
    other_single = format ? find_other_format(dc, format, FALSE) : 0;
    DescribePixelFormat(dc, format, sizeof(pfd), &pfd);
    ReleaseDC(NULL, dc);
    if (!format)
        return;

    test_share("Same format", format, format);
    ok(other_double != 0, "No second double buffered format\n");
    if (other_double)
        test_share("Other double buffered format", format, other_double);
    ok(other_single != 0, "No single buffered format\n");
    if (other_single)
        test_share("Single buffered format", format, other_single);
    generic = (pfd.dwFlags & PFD_GENERIC_FORMAT) != 0;
    test_objects(format, generic);
    if (generic)
        test_generic_rules(format);
}
