/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test drawing and compute work in an OpenGL core profile context
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <GL/gl.h>
#include <GL/glext.h>
#include <dwmapi.h>

#define WGL_CONTEXT_MAJOR_VERSION_ARB     0x2091
#define WGL_CONTEXT_MINOR_VERSION_ARB     0x2092
#define WGL_CONTEXT_PROFILE_MASK_ARB      0x9126
#define WGL_CONTEXT_CORE_PROFILE_BIT_ARB  0x00000001
#define ERROR_INVALID_VERSION_ARB         0x2095
#define ERROR_INVALID_PROFILE_ARB         0x2096

#define GL_SHADER_STORAGE_BUFFER          0x90d2
#define GL_COMPUTE_SHADER                 0x91b9

#define SIDE  256
#define WORDS 4096

#define FUNCTIONS(X) \
    X(PFNGLCREATESHADERPROC, glCreateShader) X(PFNGLSHADERSOURCEPROC, glShaderSource) \
    X(PFNGLCOMPILESHADERPROC, glCompileShader) X(PFNGLGETSHADERIVPROC, glGetShaderiv) \
    X(PFNGLGETSHADERINFOLOGPROC, glGetShaderInfoLog) X(PFNGLDELETESHADERPROC, glDeleteShader) \
    X(PFNGLCREATEPROGRAMPROC, glCreateProgram) X(PFNGLATTACHSHADERPROC, glAttachShader) \
    X(PFNGLLINKPROGRAMPROC, glLinkProgram) X(PFNGLGETPROGRAMIVPROC, glGetProgramiv) \
    X(PFNGLUSEPROGRAMPROC, glUseProgram) X(PFNGLDELETEPROGRAMPROC, glDeleteProgram) \
    X(PFNGLGENBUFFERSPROC, glGenBuffers) X(PFNGLBINDBUFFERPROC, glBindBuffer) \
    X(PFNGLBUFFERDATAPROC, glBufferData) X(PFNGLBINDBUFFERBASEPROC, glBindBufferBase) \
    X(PFNGLDELETEBUFFERSPROC, glDeleteBuffers) X(PFNGLMAPBUFFERRANGEPROC, glMapBufferRange) \
    X(PFNGLUNMAPBUFFERPROC, glUnmapBuffer) X(PFNGLGENVERTEXARRAYSPROC, glGenVertexArrays) \
    X(PFNGLBINDVERTEXARRAYPROC, glBindVertexArray) X(PFNGLDELETEVERTEXARRAYSPROC, glDeleteVertexArrays) \
    X(PFNGLVERTEXATTRIBPOINTERPROC, glVertexAttribPointer) X(PFNGLENABLEVERTEXATTRIBARRAYPROC, glEnableVertexAttribArray) \
    X(PFNGLVERTEXATTRIBDIVISORPROC, glVertexAttribDivisor) X(PFNGLDRAWARRAYSINSTANCEDPROC, glDrawArraysInstanced) \
    X(PFNGLGENFRAMEBUFFERSPROC, glGenFramebuffers) X(PFNGLBINDFRAMEBUFFERPROC, glBindFramebuffer) \
    X(PFNGLDELETEFRAMEBUFFERSPROC, glDeleteFramebuffers) X(PFNGLGENRENDERBUFFERSPROC, glGenRenderbuffers) \
    X(PFNGLBINDRENDERBUFFERPROC, glBindRenderbuffer) X(PFNGLDELETERENDERBUFFERSPROC, glDeleteRenderbuffers) \
    X(PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC, glRenderbufferStorageMultisample) \
    X(PFNGLFRAMEBUFFERRENDERBUFFERPROC, glFramebufferRenderbuffer) \
    X(PFNGLCHECKFRAMEBUFFERSTATUSPROC, glCheckFramebufferStatus) X(PFNGLBLITFRAMEBUFFERPROC, glBlitFramebuffer) \
    X(PFNGLFENCESYNCPROC, glFenceSync) X(PFNGLCLIENTWAITSYNCPROC, glClientWaitSync) X(PFNGLDELETESYNCPROC, glDeleteSync)

#define FUNCTIONS_43(X) \
    X(PFNGLDISPATCHCOMPUTEPROC, glDispatchCompute) X(PFNGLMEMORYBARRIERPROC, glMemoryBarrier)

typedef void (APIENTRY *PFNGLDISPATCHCOMPUTEPROC)(GLuint, GLuint, GLuint);
typedef HGLRC (WINAPI *PFNWGLCREATECONTEXTATTRIBSARBPROC)(HDC, HGLRC, const int *);

#define DECLARE(Type, Name) static Type p##Name;
FUNCTIONS(DECLARE)
FUNCTIONS_43(DECLARE)

static PFNWGLCREATECONTEXTATTRIBSARBPROC pwglCreateContextAttribsARB;

static HGLRC CreateCore(HDC Dc, int Major, int Minor, int Profile)
{
    const int Attributes[] =
    {
        WGL_CONTEXT_MAJOR_VERSION_ARB, Major, WGL_CONTEXT_MINOR_VERSION_ARB, Minor,
        WGL_CONTEXT_PROFILE_MASK_ARB, Profile, 0
    };

    return pwglCreateContextAttribsARB(Dc, NULL, Attributes);
}

static GLuint CreateProgram(const char *Vertex, const char *Fragment, const char *Compute)
{
    static const GLenum Types[] = { GL_VERTEX_SHADER, GL_FRAGMENT_SHADER, GL_COMPUTE_SHADER };
    const char *const Sources[] = { Vertex, Fragment, Compute };
    const GLuint Program = pglCreateProgram();
    char Log[512] = "";
    GLint Done = 0;
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(Types); ++Index)
    {
        GLuint Shader;

        if (!Sources[Index])
            continue;
        Shader = pglCreateShader(Types[Index]);
        pglShaderSource(Shader, 1, &Sources[Index], NULL);
        pglCompileShader(Shader);
        pglGetShaderiv(Shader, GL_COMPILE_STATUS, &Done);
        pglGetShaderInfoLog(Shader, sizeof(Log), NULL, Log);
        ok(Done, "Shader %u does not compile: %s\n", Index, Log);
        pglAttachShader(Program, Shader);
        pglDeleteShader(Shader);
    }
    pglLinkProgram(Program);
    pglGetProgramiv(Program, GL_LINK_STATUS, &Done);
    ok(Done, "The program does not link\n");
    return Program;
}

static DWORD ReadPixel(int X, int Y)
{
    DWORD Pixel = 0;

    glReadPixels(X, Y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &Pixel);
    return Pixel;
}

static HGLRC TestVersions(HDC Dc)
{
    static const int Versions[][2] = { { 3, 2 }, { 3, 3 }, { 4, 3 }, { 4, 5 }, { 4, 6 } };
    HGLRC Best = NULL, Context;
    DWORD Error;
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(Versions); ++Index)
    {
        const int Major = Versions[Index][0], Minor = Versions[Index][1];
        GLint HasMajor = 0, HasMinor = 0, Profile = 0;

        Context = CreateCore(Dc, Major, Minor, WGL_CONTEXT_CORE_PROFILE_BIT_ARB);
        if (!Context)
        {
            trace("No %d.%d core context\n", Major, Minor);
            continue;
        }
        ok(wglMakeCurrent(Dc, Context), "%d.%d: wglMakeCurrent failed with %lu\n", Major, Minor, GetLastError());
        glGetIntegerv(GL_MAJOR_VERSION, &HasMajor);
        glGetIntegerv(GL_MINOR_VERSION, &HasMinor);
        glGetIntegerv(GL_CONTEXT_PROFILE_MASK, &Profile);
        ok(HasMajor > Major || (HasMajor == Major && HasMinor >= Minor), "%d.%d: the context is %d.%d\n", Major, Minor, HasMajor, HasMinor);
        ok(Profile == GL_CONTEXT_CORE_PROFILE_BIT, "%d.%d: the profile is %#x\n", Major, Minor, Profile);
        if (Best)
            wglDeleteContext(Best);
        Best = Context;
    }

    SetLastError(0);
    Context = CreateCore(Dc, 9, 0, WGL_CONTEXT_CORE_PROFILE_BIT_ARB);
    Error = GetLastError();
    ok(!Context && (Error & 0xffff) == ERROR_INVALID_VERSION_ARB, "Version 9.0 gives %p, error %#lx\n", Context, Error);
    SetLastError(0);
    Context = CreateCore(Dc, 3, 2, 0);
    Error = GetLastError();
    ok(!Context && (Error & 0xffff) == ERROR_INVALID_PROFILE_ARB, "No profile gives %p, error %#lx\n", Context, Error);
    return Best;
}

static void TestInstances(HDC Dc, HWND Window)
{
    static const char Vertex[] =
        "#version 330 core\n"
        "layout(location = 0) in vec2 origin;\n"
        "layout(std140) uniform Colors { vec4 colors[4]; };\n"
        "flat out vec4 color;\n"
        "void main() {\n"
        "  gl_Position = vec4(origin + 0.5 * vec2(gl_VertexID & 1, gl_VertexID >> 1), 0.0, 1.0);\n"
        "  color = colors[gl_InstanceID];\n"
        "}\n";
    static const char Fragment[] =
        "#version 330 core\n"
        "flat in vec4 color;\n"
        "out vec4 result;\n"
        "void main() { result = color; }\n";
    static const float Origins[] = { -1, -1, -.5f, -.5f, 0, 0, .5f, .5f };
    static const float Colors[] = { 1, 0, 0, 1, 0, 1, 0, 1, 0, 0, 1, 1, 1, 1, 0, 1 };
    static const DWORD Pixels[] = { 0xff0000ff, 0xff00ff00, 0xffff0000, 0xff00ffff };
    static const COLORREF Shown[] = { RGB(255, 0, 0), RGB(0, 255, 0), RGB(0, 0, 255), RGB(255, 255, 0) };
    const GLuint Program = CreateProgram(Vertex, Fragment, NULL);
    GLuint Buffers[2];
    POINT Corner = { 0, 0 };
    UINT Frame, Index;
    HDC Screen;

    pglGenBuffers(2, Buffers);
    pglBindBuffer(GL_ARRAY_BUFFER, Buffers[0]);
    pglBufferData(GL_ARRAY_BUFFER, sizeof(Origins), Origins, GL_STATIC_DRAW);
    pglVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, NULL);
    pglEnableVertexAttribArray(0);
    pglVertexAttribDivisor(0, 1);
    pglBindBuffer(GL_UNIFORM_BUFFER, Buffers[1]);
    pglBufferData(GL_UNIFORM_BUFFER, sizeof(Colors), Colors, GL_DYNAMIC_DRAW);
    pglBindBufferBase(GL_UNIFORM_BUFFER, 0, Buffers[1]);
    pglUseProgram(Program);
    glViewport(0, 0, SIDE, SIDE);
    glClearColor(0, 0, 0, 1);
    for (Frame = 0; Frame < 3; ++Frame)
    {
        glClear(GL_COLOR_BUFFER_BIT);
        pglDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, 4);
        for (Index = 0; Index < 4; ++Index)
        {
            const DWORD Pixel = ReadPixel(Index * 64 + 32, Index * 64 + 32);

            ok(Pixel == Pixels[Index], "Frame %u, instance %u: %08lx, expected %08lx\n", Frame, Index, Pixel, Pixels[Index]);
        }
        ok(ReadPixel(32, 200) == 0xff000000, "Frame %u: %08lx outside the instances\n", Frame, ReadPixel(32, 200));
        ok(SwapBuffers(Dc), "Frame %u: SwapBuffers failed with %lu\n", Frame, GetLastError());
    }
    glFinish();
    DwmFlush();
    DwmFlush();
    ClientToScreen(Window, &Corner);
    Screen = GetDC(NULL);
    for (Index = 0; Index < 4; ++Index)
    {
        const COLORREF Color = GetPixel(Screen, Corner.x + Index * 64 + 32, Corner.y + SIDE - 1 - (Index * 64 + 32));

        ok(Color == Shown[Index], "Instance %u: the screen shows %06lx, expected %06lx\n", Index, Color, Shown[Index]);
    }
    ReleaseDC(NULL, Screen);
    pglDeleteProgram(Program);
    pglDeleteBuffers(2, Buffers);
}

static void TestSamples(void)
{
    static const char Vertex[] =
        "#version 330 core\n"
        "void main() { gl_Position = vec4(gl_VertexID == 1 ? 1.0 : -1.0, gl_VertexID == 2 ? 1.0 : -1.0, 0.0, 1.0); }\n";
    static const char Fragment[] =
        "#version 330 core\n"
        "out vec4 result;\n"
        "void main() { result = vec4(1.0); }\n";
    const GLuint Program = CreateProgram(Vertex, Fragment, NULL);
    GLint Most = 0, Samples;

    glGetIntegerv(GL_MAX_SAMPLES, &Most);
    ok(Most >= 4, "Only %d samples\n", Most);
    pglUseProgram(Program);
    glViewport(0, 0, 64, 64);
    glClearColor(0, 0, 0, 1);
    for (Samples = 2; Samples <= min(Most, 8); Samples *= 2)
    {
        GLuint Frames[2], Targets[2];
        UINT Index, Smooth = 0;

        pglGenFramebuffers(2, Frames);
        pglGenRenderbuffers(2, Targets);
        for (Index = 0; Index < 2; ++Index)
        {
            pglBindFramebuffer(GL_FRAMEBUFFER, Frames[Index]);
            pglBindRenderbuffer(GL_RENDERBUFFER, Targets[Index]);
            pglRenderbufferStorageMultisample(GL_RENDERBUFFER, Index ? 0 : Samples, GL_RGBA8, 64, 64);
            pglFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, Targets[Index]);
            ok(pglCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "%d samples: framebuffer %u is not complete\n",
               Samples, Index);
        }
        pglBindFramebuffer(GL_FRAMEBUFFER, Frames[0]);
        glClear(GL_COLOR_BUFFER_BIT);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        pglBindFramebuffer(GL_DRAW_FRAMEBUFFER, Frames[1]);
        pglBlitFramebuffer(0, 0, 64, 64, 0, 0, 64, 64, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        pglBindFramebuffer(GL_FRAMEBUFFER, Frames[1]);
        for (Index = 4; Index < 60; ++Index)
        {
            const BYTE Value = (BYTE)ReadPixel(Index, 63 - Index);

            Smooth += Value > 8 && Value < 247;
        }
        ok(Smooth > 40, "%d samples: only %u of 56 edge pixels are smooth\n", Samples, Smooth);
        ok(ReadPixel(5, 5) == 0xffffffff, "%d samples: %08lx inside the triangle\n", Samples, ReadPixel(5, 5));
        ok(ReadPixel(60, 60) == 0xff000000, "%d samples: %08lx outside the triangle\n", Samples, ReadPixel(60, 60));
        pglBindFramebuffer(GL_FRAMEBUFFER, 0);
        pglDeleteFramebuffers(2, Frames);
        pglDeleteRenderbuffers(2, Targets);
    }
    pglDeleteProgram(Program);
}

static void TestCompute(void)
{
    static const char Compute[] =
        "#version 430 core\n"
        "layout(local_size_x = 64) in;\n"
        "layout(std430, binding = 0) buffer Values { uint values[]; };\n"
        "layout(std430, binding = 1) buffer Sum { uint sum; };\n"
        "void main() {\n"
        "  uint i = gl_GlobalInvocationID.x;\n"
        "  values[i] = values[i] * 3u + i;\n"
        "  atomicAdd(sum, values[i]);\n"
        "}\n";
    static UINT Values[WORDS];
    const GLuint Program = CreateProgram(NULL, NULL, Compute);
    const UINT Zero = 0;
    UINT Index, Sum = 0, Wrong = 0;
    const UINT *Data;
    GLuint Buffers[2];
    GLenum Result;
    GLsync Sync;

    for (Index = 0; Index < WORDS; ++Index)
        Values[Index] = Index ^ 0x55;
    pglGenBuffers(2, Buffers);
    pglBindBuffer(GL_SHADER_STORAGE_BUFFER, Buffers[0]);
    pglBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(Values), Values, GL_DYNAMIC_COPY);
    pglBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, Buffers[0]);
    pglBindBuffer(GL_SHADER_STORAGE_BUFFER, Buffers[1]);
    pglBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(Zero), &Zero, GL_DYNAMIC_COPY);
    pglBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, Buffers[1]);
    pglUseProgram(Program);
    pglDispatchCompute(WORDS / 64, 1, 1);
    pglMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
    Sync = pglFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    Result = pglClientWaitSync(Sync, GL_SYNC_FLUSH_COMMANDS_BIT, GL_TIMEOUT_IGNORED);
    ok(Result == GL_ALREADY_SIGNALED || Result == GL_CONDITION_SATISFIED, "glClientWaitSync returned %#x\n", Result);
    pglDeleteSync(Sync);

    pglBindBuffer(GL_SHADER_STORAGE_BUFFER, Buffers[0]);
    Data = pglMapBufferRange(GL_SHADER_STORAGE_BUFFER, 0, sizeof(Values), GL_MAP_READ_BIT);
    ok(Data != NULL, "The values can't be mapped\n");
    for (Index = 0; Data && Index < WORDS; ++Index)
    {
        Wrong += Data[Index] != Values[Index] * 3 + Index;
        Sum += Values[Index] * 3 + Index;
    }
    ok(Wrong == 0, "%u values are wrong\n", Wrong);
    pglUnmapBuffer(GL_SHADER_STORAGE_BUFFER);
    pglBindBuffer(GL_SHADER_STORAGE_BUFFER, Buffers[1]);
    Data = pglMapBufferRange(GL_SHADER_STORAGE_BUFFER, 0, sizeof(UINT), GL_MAP_READ_BIT);
    ok(Data && *Data == Sum, "The atomic sum is %u, expected %u\n", Data ? *Data : 0, Sum);
    pglUnmapBuffer(GL_SHADER_STORAGE_BUFFER);
    pglDeleteProgram(Program);
    pglDeleteBuffers(2, Buffers);
}

static BOOL LoadFunctions(void)
{
    BOOL All = TRUE;

#define LOAD(Type, Name) \
    p##Name = (Type)wglGetProcAddress(#Name); \
    ok(p##Name != NULL, #Name " is missing\n"); \
    All = All && p##Name;
    FUNCTIONS(LOAD)
#undef LOAD
    return All;
}

static void TestContext(HDC Dc, HWND Window)
{
    HGLRC Context = TestVersions(Dc);
    GLint Major = 0, Minor = 0;
    GLuint Array;

    if (!Context)
    {
        skip("No core profile\n");
        return;
    }
    while (glGetError())
        continue;
    glBegin(GL_TRIANGLES);
    ok(glGetError() == GL_INVALID_OPERATION, "glBegin works in a core profile\n");
    while (glGetError())
        continue;
    if (LoadFunctions())
    {
        pglGenVertexArrays(1, &Array);
        pglBindVertexArray(Array);
        TestInstances(Dc, Window);
        TestSamples();
        glGetIntegerv(GL_MAJOR_VERSION, &Major);
        glGetIntegerv(GL_MINOR_VERSION, &Minor);
        pglDispatchCompute = (PFNGLDISPATCHCOMPUTEPROC)wglGetProcAddress("glDispatchCompute");
        pglMemoryBarrier = (PFNGLMEMORYBARRIERPROC)wglGetProcAddress("glMemoryBarrier");
        if (Major * 10 + Minor < 43)
            skip("OpenGL %d.%d has no compute shaders\n", Major, Minor);
        else if (!pglDispatchCompute || !pglMemoryBarrier)
            ok(0, "OpenGL %d.%d has no compute functions\n", Major, Minor);
        else
            TestCompute();
        pglDeleteVertexArrays(1, &Array);
        ok(glGetError() == GL_NO_ERROR, "An OpenGL call failed\n");
    }
    wglMakeCurrent(NULL, NULL);
    ok(wglDeleteContext(Context), "wglDeleteContext failed with %lu\n", GetLastError());
}

START_TEST(wgl_core_profile)
{
    PIXELFORMATDESCRIPTOR Format = { sizeof(Format), 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER, PFD_TYPE_RGBA, 32 };
    const BOOL NoTransition = TRUE;
    HGLRC Legacy;
    HWND Window;
    HDC Dc;

    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP, 100, 100, SIDE, SIDE, NULL, NULL, NULL, NULL);
    DwmSetWindowAttribute(Window, DWMWA_TRANSITIONS_FORCEDISABLED, &NoTransition, sizeof(NoTransition));
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    Dc = GetDC(Window);
    ok(SetPixelFormat(Dc, ChoosePixelFormat(Dc, &Format), &Format), "SetPixelFormat failed with %lu\n", GetLastError());
    Legacy = wglCreateContext(Dc);
    ok(Legacy && wglMakeCurrent(Dc, Legacy), "No OpenGL context, error %lu\n", GetLastError());
    trace("%s, %s\n", (const char *)glGetString(GL_VERSION), (const char *)glGetString(GL_RENDERER));
    pwglCreateContextAttribsARB = (PFNWGLCREATECONTEXTATTRIBSARBPROC)wglGetProcAddress("wglCreateContextAttribsARB");
    if (pwglCreateContextAttribsARB)
        TestContext(Dc, Window);
    else
        skip("The OpenGL driver has no wglCreateContextAttribsARB\n");
    wglMakeCurrent(NULL, NULL);
    if (Legacy)
        wglDeleteContext(Legacy);
    ReleaseDC(Window, Dc);
    DestroyWindow(Window);
}
