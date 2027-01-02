/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Who gets the bits behind the bitmap handle of a window or display
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/gdi/gdiobj.c"
#include <hostrt.h>
#include <stdlib.h>

#define OWNER ((HANDLE)(ULONG_PTR)0x40)
#define OTHER ((HANDLE)(ULONG_PTR)0x44)
#define WIDTH 6
#define HEIGHT 3

static HANDLE CurrentProcess = OWNER;
static PW32K_GDI_OBJECT Objects[4];
static ULONG Bits[WIDTH * HEIGHT];

HANDLE NTAPI PsGetCurrentProcessId(VOID) { return CurrentProcess; }

ULONG NTAPI W32kEngStride(ULONG Format, LONG Width)
{
    HOST_CHECK(Format == BMF_32BPP);
    return (ULONG)Width * 4;
}

PVOID NTAPI W32kCreateGdiObject(W32K_GDI_TYPE Type, SIZE_T Size, ULONG Flags, PHANDLE Handle)
{
    ULONG Index;

    for (Index = 0; Objects[Index] != NULL; Index++)
        HOST_CHECK(Index + 1 < RTL_NUMBER_OF(Objects));
    HOST_CHECK(Flags == W32K_GDI_CREATE_PUBLIC);
    Objects[Index] = calloc(1, Size);
    Objects[Index]->Handle = W32K_MAKE_GDI_HANDLE(0x100 + Index, Type, 1);
    Objects[Index]->References = 2;
    *Handle = Objects[Index]->Handle;
    return Objects[Index];
}

PVOID NTAPI W32kReferenceGdiHandle(HANDLE Handle, W32K_GDI_TYPE Type)
{
    ULONG Index;

    HOST_CHECK(Type == W32kGdiTypeBitmap);
    for (Index = 0; Index < RTL_NUMBER_OF(Objects); Index++)
    {
        if (Objects[Index] != NULL && Objects[Index]->Handle == Handle)
        {
            Objects[Index]->References++;
            return Objects[Index];
        }
    }
    return NULL;
}

VOID NTAPI W32kDereferenceGdiObject(PVOID Object)
{
    PW32K_BITMAP Bitmap = Object;
    ULONG Index;

    HOST_CHECK(Bitmap->Surface.Header.References > 0);
    if (--Bitmap->Surface.Header.References != 0)
        return;
    for (Index = 0; Objects[Index] != Object; Index++)
        HOST_CHECK(Index + 1 < RTL_NUMBER_OF(Objects));
    Objects[Index] = NULL;
    if (Bitmap->Surface.BitmapCleanup != NULL)
        Bitmap->Surface.BitmapCleanup(Object);
    free(Object);
}

BOOLEAN NTAPI W32kDeleteGdiHandle(HANDLE Handle, W32K_GDI_TYPE Type)
{
    PW32K_GDI_OBJECT Object = W32kReferenceGdiHandle(Handle, Type);

    HOST_CHECK(Object != NULL);
    W32kDereferenceGdiObject(Object);
    W32kDereferenceGdiObject(Object);
    return TRUE;
}

static VOID NTAPI CleanupPicture(PW32K_GDI_OBJECT Object) { (VOID)Object; }

static PW32K_BITMAP MakePicture(PW32K_GDI_CLEANUP Cleanup, HBITMAP *Handle)
{
    PW32K_BITMAP Bitmap = W32kCreateGdiObject(W32kGdiTypeSurface, sizeof(*Bitmap), W32K_GDI_CREATE_PUBLIC, (PHANDLE)Handle);

    Bitmap->Info.bmWidth = WIDTH;
    Bitmap->Info.bmHeight = HEIGHT;
    Bitmap->Info.bmPlanes = 1;
    Bitmap->Info.bmBitsPixel = 32;
    Bitmap->Surface.SurfObj.pvScan0 = Bits;
    Bitmap->Surface.SurfObj.pvBits = Bits;
    Bitmap->Surface.BitmapCleanup = Cleanup;
    return Bitmap;
}

static VOID CheckEmpty(HBITMAP Handle, PW32K_BITMAP Picture)
{
    PW32K_BITMAP Bitmap = W32kReferenceBitmapBits(Handle);
    ULONG Index;

    HOST_CHECK(Bitmap != NULL && Bitmap != Picture);
    HOST_CHECK(Bitmap->Info.bmWidth == WIDTH && Bitmap->Info.bmHeight == HEIGHT && Bitmap->Info.bmBitsPixel == 32);
    HOST_CHECK(Bitmap->Surface.SurfObj.pvBits != (PVOID)Bits);
    for (Index = 0; Index < WIDTH * HEIGHT; Index++)
        HOST_CHECK(((PULONG)Bitmap->Surface.SurfObj.pvBits)[Index] == 0);
    HOST_CHECK(Bitmap->Surface.Header.References == 1);
    W32kDereferenceGdiObject(Bitmap);
    HOST_CHECK(Picture->Surface.Header.References == 2);
}

static VOID CheckShown(HBITMAP Handle, PW32K_BITMAP Picture)
{
    HOST_CHECK(W32kReferenceBitmapBits(Handle) == Picture);
    W32kDereferenceGdiObject(Picture);
    HOST_CHECK(Picture->Surface.Header.References == 2);
}

int main(void)
{
    PW32K_BITMAP Window, Display, Engine;
    HBITMAP WindowHandle, DisplayHandle, EngineHandle;
    ULONG Index;

    for (Index = 0; Index < WIDTH * HEIGHT; Index++)
        Bits[Index] = 0xFF102030;

    Window = MakePicture(CleanupPicture, &WindowHandle);
    Window->Surface.WindowProcessId = OWNER;
    HOST_CHECK_MSG(W32kReferenceBitmap(WindowHandle) == NULL, "the picture of a window can be selected");
    HOST_CHECK(W32kReferenceBitmapInfo(WindowHandle) == Window);
    W32kDereferenceGdiObject(Window);
    CheckShown(WindowHandle, Window);
    CurrentProcess = OTHER;
    CheckShown(WindowHandle, Window);

    Window->Surface.Protected = TRUE;
    CheckEmpty(WindowHandle, Window);
    HOST_CHECK(W32kReferenceBitmapInfo(WindowHandle) == Window);
    W32kDereferenceGdiObject(Window);
    CurrentProcess = OWNER;
    CheckShown(WindowHandle, Window);
    Window->Surface.Protected = FALSE;
    CurrentProcess = OTHER;
    CheckShown(WindowHandle, Window);

    Display = MakePicture(NULL, &DisplayHandle);
    Display->Surface.Display = TRUE;
    Display->Surface.SurfObj.pvScan0 = NULL;
    Display->Surface.SurfObj.pvBits = NULL;
    HOST_CHECK(W32kReferenceBitmap(DisplayHandle) == NULL);
    HOST_CHECK(W32kReferenceBitmapInfo(DisplayHandle) == Display);
    W32kDereferenceGdiObject(Display);
    CheckEmpty(DisplayHandle, Display);

    Engine = MakePicture(NULL, &EngineHandle);
    HOST_CHECK_MSG(W32kReferenceBitmap(EngineHandle) == NULL && W32kReferenceBitmapInfo(EngineHandle) == NULL &&
                   W32kReferenceBitmapBits(EngineHandle) == NULL, "a program reaches an inner surface of the engine");
    HOST_CHECK(Engine->Surface.Header.References == 2);
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    return HOST_CHECK_DONE();
}
