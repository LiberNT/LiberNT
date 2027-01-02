/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Legacy OpenGL extension discovery accepts a null driver string
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

/* The source names its own lock after the one of the host */
#define pthread_mutex_t GL_LOCK
#define pthread_mutex_lock GlLock
#define pthread_mutex_unlock GlUnlock
#include "dll/opengl/opengl32/unix_wgl.c"
#include <hostwine.h>

struct opengl_funcs null_opengl_funcs;
BOOL icd_is_software(const struct opengl_funcs *funcs) { return TRUE; }
NTSTATUS WINAPI NtOpenKeyEx(PHANDLE key, ACCESS_MASK access, const OBJECT_ATTRIBUTES *attr, ULONG options) { return STATUS_OBJECT_NAME_NOT_FOUND; }

NTSTATUS WINAPI NtQueryInformationToken(HANDLE token, TOKEN_INFORMATION_CLASS class, PVOID info, ULONG length, PULONG needed) { return STATUS_ACCESS_DENIED; }
NTSTATUS WINAPI NtQueryValueKey(HANDLE key, const UNICODE_STRING *name, KEY_VALUE_INFORMATION_CLASS class, void *info, DWORD length, DWORD *needed) { return STATUS_INVALID_HANDLE; }
PTEB NTAPI NtCurrentTeb(VOID)
{
    static WCHAR image[1];
    static RTL_USER_PROCESS_PARAMETERS parameters = { .ImagePathName.Buffer = image };
    static PEB peb = { .ProcessParameters = &parameters };
    static TEB teb = { .Peb = &peb };

    return &teb;
}
int WINAPI lstrlenW(LPCWSTR string) { return 0; }

static const char *TestExtensions;

static const GLubyte *TestGlGetString(GLenum name)
{
    if (name == GL_VERSION)
        return (const GLubyte *)"2.1";
    if (name == GL_EXTENSIONS)
        return (const GLubyte *)TestExtensions;
    return NULL;
}

static const GLubyte *TestGlGetStringi(GLenum name, GLuint index)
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

static PROC TestWglGetProcAddress(LPCSTR name)
{
    (void)name;
    return (PROC)TestGlGetStringi;
}

static struct opengl_funcs TestFuncs =
{
    .p_glGetString = TestGlGetString,
    .p_glGetStringi = TestGlGetStringi,
    .p_glGetIntegerv = TestGlGetIntegerv,
    .p_wglGetProcAddress = TestWglGetProcAddress
};

static void ExerciseContext(TEB *teb, struct context *ctx)
{
    memset(teb, 0, sizeof(*teb));
    memset(ctx, 0, sizeof(*ctx));

    teb->ClientId.UniqueThread = (void *)(uintptr_t)1;
    make_context_current(teb, &TestFuncs, (HDC)1, (HDC)2, (HGLRC)3, ctx);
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
