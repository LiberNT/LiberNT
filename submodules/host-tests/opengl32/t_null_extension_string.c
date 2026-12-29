/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Legacy OpenGL extension discovery accepts a null driver string
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define __REACTOS__ 1
#include <hostcheck.h>
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

typedef int BOOL;
typedef unsigned int UINT;
typedef unsigned int DWORD;
typedef void *HDC;
typedef void *HGLRC;
typedef int GLint;
typedef unsigned int GLenum;
typedef int GLsizei;
typedef unsigned char GLboolean;
typedef float GLfloat;
typedef unsigned int GLbitfield;
typedef uint64_t UINT64;

#define FALSE 0
#define TRUE 1
#define ARRAYSIZE(a) (sizeof(a) / sizeof((a)[0]))
#define GL_VERSION 0x1f02
#define GL_EXTENSIONS 0x1f03
#define GL_NUM_EXTENSIONS 0x821d
#define TRACE(...) do { } while (0)
#define WARN(...) do { } while (0)
#define FIXME(...) do { } while (0)
#define TRACE_ON(x) 0
#define HandleToULong(x) ((DWORD)(uintptr_t)(x))

typedef struct
{
    struct
    {
        void *UniqueThread;
    } ClientId;
    void *glReserved1[2];
    HGLRC glCurrentRC;
    void *glTable;
    int WowTebOffset;
} TEB;

struct context
{
    DWORD tid;
    int major_version;
    int minor_version;
    const char **extension_array;
    UINT extension_count;
    int buffers;
    BOOL use_pinned_memory;
    char *wow64_version;
};

struct opengl_funcs
{
    const char *(*p_glGetString)(GLenum);
    const char *(*p_glGetStringi)(GLenum, UINT);
    void (*p_glGetIntegerv)(GLenum, GLint *);
    void *(*p_wglGetProcAddress)(const char *);
};

static const BOOL is_win64 = FALSE;
static const char *legacy_extensions[] = { NULL };

static void pop_default_fbo(TEB *teb)
{
    (void)teb;
}

static const char *parse_gl_version(const char *version, int *major, int *minor)
{
    const char *rest = strchr(version, ' ');
    const char *dot = strchr(version, '.');

    *major = atoi(version);
    *minor = dot != NULL ? atoi(dot + 1) : 0;
    return rest != NULL ? rest : version + strlen(version);
}

static const char *query_opengl_option(const char *name)
{
    (void)name;
    return NULL;
}

static BOOL has_extension(const char *list, const char *extension, size_t length)
{
    (void)list;
    (void)extension;
    (void)length;
    return FALSE;
}

static int string_array_cmp(const void *left, const void *right)
{
    return strcmp(*(const char *const *)left, *(const char *const *)right);
}

static BOOL initialize_vk_device(TEB *teb, struct context *ctx)
{
    (void)teb;
    (void)ctx;
    return FALSE;
}

static BOOL is_extension_supported(struct context *ctx, const char *extension)
{
    UINT i;

    for (i = 0; i < ctx->extension_count; i++)
        if (!strcmp(ctx->extension_array[i], extension))
            return TRUE;
    return FALSE;
}

#include "opengl_make_context.h"

static const char *TestExtensions;

static const char *TestGlGetString(GLenum name)
{
    if (name == GL_VERSION)
        return "2.1";
    if (name == GL_EXTENSIONS)
        return TestExtensions;
    return NULL;
}

static const char *TestGlGetStringi(GLenum name, UINT index)
{
    (void)name;
    (void)index;
    return NULL;
}

static void TestGlGetIntegerv(GLenum name, GLint *value)
{
    (void)name;
    *value = 0;
}

static void *TestWglGetProcAddress(const char *name)
{
    (void)name;
    return (void *)TestGlGetStringi;
}

static struct opengl_funcs TestFuncs =
{
    TestGlGetString,
    TestGlGetStringi,
    TestGlGetIntegerv,
    TestWglGetProcAddress
};

static void ExerciseContext(TEB *teb, struct context *ctx)
{
    memset(teb, 0, sizeof(*teb));
    memset(ctx, 0, sizeof(*ctx));
    static char DrawHdc, ReadHdc, Glrc;

    teb->ClientId.UniqueThread = (void *)(uintptr_t)1;
    make_context_current(teb, &TestFuncs, &DrawHdc, &ReadHdc, &Glrc, ctx);
}

static int ExerciseNullExtensionString(void)
{
    TEB teb;
    struct context ctx;

    TestExtensions = NULL;
    ExerciseContext(&teb, &ctx);
    if (ctx.major_version != 2 || ctx.minor_version != 1 || ctx.extension_count != 0 || ctx.extension_array == NULL)
        return 2;
    free((void *)ctx.extension_array);
    return 0;
}

static int ExerciseLegacyExtensionString(void)
{
    TEB teb;
    struct context ctx;

    TestExtensions = "GL_TEST_one GL_TEST_two";
    ExerciseContext(&teb, &ctx);
    if (ctx.major_version != 2 || ctx.minor_version != 1 || ctx.extension_count != 2 ||
        !is_extension_supported(&ctx, "GL_TEST_one") || !is_extension_supported(&ctx, "GL_TEST_two"))
        return 2;
    free((void *)ctx.extension_array);
    return 0;
}

static int RunChild(int (*func)(void))
{
    pid_t pid = fork();
    int status;

    if (pid == 0)
        _exit(func());
    if (pid < 0 || waitpid(pid, &status, 0) != pid)
        return -1;
    return WIFEXITED(status) && WEXITSTATUS(status) == 0 ? 0 : 1;
}

int main(void)
{
    HOST_CHECK(RunChild(ExerciseNullExtensionString) == 0);
    HOST_CHECK(RunChild(ExerciseLegacyExtensionString) == 0);
    return HOST_CHECK_DONE();
}
