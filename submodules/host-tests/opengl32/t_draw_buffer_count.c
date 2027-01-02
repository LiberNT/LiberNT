/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A list of draw buffers that is too long goes to the driver as it is
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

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

static const GLenum *DriverBuffers;
static GLsizei DriverCount;

static void TestDrawBuffers(GLsizei count, const GLenum *buffers)
{
    DriverBuffers = buffers;
    DriverCount = count;
}

int main(void)
{
    static struct opengl_funcs Funcs = { .p_glDrawBuffers = TestDrawBuffers };
    static struct opengl_drawable Draw;
    static struct wgl_context Wgl;
    static TEB Teb;
    static const GLsizei Counts[] = { -1, MAX_DRAW_BUFFERS + 1, MAX_DRAW_BUFFERS + 200 };
    GLenum Buffers[MAX_DRAW_BUFFERS + 200];
    struct context *Context;
    ULONG Index;

    for (Index = 0; Index < ARRAY_SIZE(Buffers); Index++)
        Buffers[Index] = GL_BACK_LEFT;
    for (Index = 0; Index < ARRAY_SIZE(Draw.buffer_map); Index++)
        Draw.buffer_map[Index] = GL_COLOR_ATTACHMENT0;
    Wgl.draw = &Draw;
    wgl_handles[1].u.context = &Wgl;
    Teb.glCurrentRC = (HGLRC)(ULONG_PTR)1;
    Teb.glTable = &Funcs;
    Context = context_from_wgl_context(&Wgl);

    wrap_glDrawBuffers(&Teb, MAX_DRAW_BUFFERS, Buffers);
    HOST_CHECK(DriverCount == MAX_DRAW_BUFFERS && DriverBuffers != Buffers);
    for (Index = 0; Index < MAX_DRAW_BUFFERS; Index++)
        HOST_CHECK(Context->color_buffer.draw_buffers[Index] == GL_BACK_LEFT);
    for (Index = 0; Index < ARRAY_SIZE(Counts); Index++)
    {
        wrap_glDrawBuffers(&Teb, Counts[Index], Buffers);
        HOST_CHECK_MSG(DriverCount == Counts[Index] && DriverBuffers == Buffers, "%d buffers reach the driver changed", Counts[Index]);
        HOST_CHECK(Context->color_buffer.draw_buffers[0] == GL_BACK_LEFT);
    }
    return HOST_CHECK_DONE();
}
