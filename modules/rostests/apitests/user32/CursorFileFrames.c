/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the images that cursor, icon and animated cursor files may hold
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define SIDE 32
#define PIXEL 0xFF2040C0
#define COLOR RGB(0x20, 0x40, 0xC0)
#define HOT_X 5
#define HOT_Y 7
#define ANI_ICON 1

typedef HCURSOR (WINAPI *GETCURSORFRAMEINFO)(HCURSOR, DWORD, DWORD, DWORD *, DWORD *);

typedef enum
{
    ImagePng,
    Image32,
    Image24
} IMAGE_KIND;

#pragma pack(push, 1)
typedef struct
{
    WORD Reserved;
    WORD Type;
    WORD Count;
    BYTE Width;
    BYTE Height;
    BYTE Colors;
    BYTE Zero;
    WORD HotX;
    WORD HotY;
    DWORD Size;
    DWORD Offset;
} FILE_DIRECTORY;
#pragma pack(pop)

static BYTE File[65536];
static WCHAR Path[MAX_PATH];
static BOOL HasPng;

static void PutBig(BYTE *Out, DWORD Value)
{
    Out[0] = (BYTE)(Value >> 24);
    Out[1] = (BYTE)(Value >> 16);
    Out[2] = (BYTE)(Value >> 8);
    Out[3] = (BYTE)Value;
}

static BYTE *PutChunk(BYTE *Out, const char *Type, const BYTE *Data, DWORD Size)
{
    DWORD Crc = 0xFFFFFFFF, Index, Bit;

    PutBig(Out, Size);
    memcpy(Out + 4, Type, 4);
    if (Size) memcpy(Out + 8, Data, Size);
    for (Index = 0; Index < Size + 4; Index++)
    {
        Crc ^= Out[4 + Index];
        for (Bit = 0; Bit < 8; Bit++) Crc = (Crc >> 1) ^ ((Crc & 1) ? 0xEDB88320 : 0);
    }
    PutBig(Out + 8 + Size, ~Crc);
    return Out + 12 + Size;
}

static DWORD PutPng(BYTE *Out)
{
    static const BYTE Signature[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
    static BYTE Data[SIDE * (SIDE * 4 + 1) + 11];
    BYTE Header[13] = { 0, 0, 0, SIDE, 0, 0, 0, SIDE, 8, 6, 0, 0, 0 };
    DWORD Raw = SIDE * (SIDE * 4 + 1), A = 1, B = 0, X, Y;
    BYTE *Start = Out, *Next = Data + 7;

    Data[0] = 0x78;
    Data[1] = 0x01;
    Data[2] = 1;
    Data[3] = (BYTE)Raw;
    Data[4] = (BYTE)(Raw >> 8);
    Data[5] = (BYTE)~Raw;
    Data[6] = (BYTE)(~Raw >> 8);
    for (Y = 0; Y < SIDE; Y++)
    {
        *Next++ = 0;
        for (X = 0; X < SIDE; X++)
        {
            *Next++ = (BYTE)(PIXEL >> 16);
            *Next++ = (BYTE)(PIXEL >> 8);
            *Next++ = (BYTE)PIXEL;
            *Next++ = 0xFF;
        }
    }
    for (X = 0; X < Raw; X++)
    {
        A = (A + Data[7 + X]) % 65521;
        B = (B + A) % 65521;
    }
    PutBig(Next, (B << 16) | A);
    memcpy(Out, Signature, sizeof(Signature));
    Out = PutChunk(Out + sizeof(Signature), "IHDR", Header, sizeof(Header));
    Out = PutChunk(Out, "IDAT", Data, sizeof(Data));
    Out = PutChunk(Out, "IEND", NULL, 0);
    return (DWORD)(Out - Start);
}

static DWORD PutBitmap(BYTE *Out, WORD Bits)
{
    BITMAPINFOHEADER Header = { sizeof(Header), SIDE, SIDE * 2, 1, Bits };
    BYTE *Next = Out + sizeof(Header);
    DWORD Index;

    memcpy(Out, &Header, sizeof(Header));
    for (Index = 0; Index < SIDE * SIDE; Index++)
    {
        *Next++ = (BYTE)PIXEL;
        *Next++ = (BYTE)(PIXEL >> 8);
        *Next++ = (BYTE)(PIXEL >> 16);
        if (Bits == 32) *Next++ = 0xFF;
    }
    memset(Next, 0, SIDE * SIDE / 8);
    return (DWORD)(Next + SIDE * SIDE / 8 - Out);
}

static DWORD PutImageFile(BYTE *Out, IMAGE_KIND Kind, BOOL Cursor)
{
    FILE_DIRECTORY Directory = { 0, Cursor ? 2 : 1, 1, SIDE, SIDE, 0, 0, HOT_X, HOT_Y, 0, sizeof(Directory) };

    if (!Cursor)
    {
        Directory.HotX = 1;
        Directory.HotY = 32;
    }
    Directory.Size = (Kind == ImagePng) ? PutPng(Out + sizeof(Directory))
                                        : PutBitmap(Out + sizeof(Directory), Kind == Image32 ? 32 : 24);
    memcpy(Out, &Directory, sizeof(Directory));
    return sizeof(Directory) + Directory.Size;
}

/* Extra bytes after the first frame make its size odd, so a pad byte follows */
static DWORD PutAnimation(BYTE *Out, const IMAGE_KIND *Kinds, DWORD Count, DWORD Claimed, DWORD Extra)
{
    DWORD *Header = (DWORD *)Out, *List, Index, Size;
    BYTE *Next;

    memcpy(Out, "RIFF\0\0\0\0ACONanih", 16);
    Header[4] = 36;
    Header[5] = 36;
    Header[6] = Claimed;
    Header[7] = Claimed;
    Header[8] = Header[9] = Header[10] = Header[11] = 0;
    Header[12] = 10;
    Header[13] = ANI_ICON;
    List = &Header[14];
    memcpy(List, "LIST\0\0\0\0fram", 12);
    Next = (BYTE *)&List[3];
    for (Index = 0; Index < Count; Index++)
    {
        memcpy(Next, "icon", 4);
        Size = PutImageFile(Next + 8, Kinds[Index], TRUE);
        if (Index == 0)
        {
            memset(Next + 8 + Size, 0, Extra + 1);
            Size += Extra;
        }
        memcpy(Next + 4, &Size, sizeof(Size));
        Next += 8 + ((Size + 1) & ~1);
    }
    List[1] = (DWORD)(Next - (BYTE *)&List[2]);
    Header[1] = (DWORD)(Next - Out - 8);
    return (DWORD)(Next - Out);
}

static void WriteTestFile(DWORD Size)
{
    HANDLE Handle = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    DWORD Written = 0;

    ok(Handle != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    ok(WriteFile(Handle, File, Size, &Written, NULL) && Written == Size, "WriteFile failed with %lu\n", GetLastError());
    CloseHandle(Handle);
}

static COLORREF DrawnColor(HICON Icon, UINT Step)
{
    HDC Screen = GetDC(NULL), Dc = CreateCompatibleDC(Screen);
    HBITMAP Bitmap = CreateCompatibleBitmap(Screen, SIDE, SIDE), Old = SelectObject(Dc, Bitmap);
    COLORREF Color;

    PatBlt(Dc, 0, 0, SIDE, SIDE, WHITENESS);
    if (!DrawIconEx(Dc, 0, 0, Icon, SIDE, SIDE, Step, NULL, DI_NORMAL)) PatBlt(Dc, 0, 0, SIDE, SIDE, BLACKNESS);
    Color = GetPixel(Dc, SIDE / 2, SIDE / 2);
    SelectObject(Dc, Old);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
    ReleaseDC(NULL, Screen);
    return Color;
}

static void CheckImage(UINT Type, BOOL Loads, DWORD Frames)
{
    GETCURSORFRAMEINFO GetFrameInfo =
        (GETCURSORFRAMEINFO)GetProcAddress(GetModuleHandleA("user32.dll"), "GetCursorFrameInfo");
    DWORD Rate = 0xDEAD, Steps = 0xDEAD, Step;
    ICONINFO Info = { 0 };
    HICON Icon;

    Icon = LoadImageW(NULL, Path, Type, 0, 0, LR_LOADFROMFILE);
    ok(!!Icon == Loads, "The image is %s\n", Icon ? "loaded" : "refused");
    if (!Icon) return;
    ok(GetIconInfo(Icon, &Info), "GetIconInfo failed with %lu\n", GetLastError());
    ok(Info.fIcon == (Type == IMAGE_ICON), "fIcon is %d\n", Info.fIcon);
    ok_long(Info.xHotspot, Type == IMAGE_ICON ? SIDE / 2 : HOT_X);
    ok_long(Info.yHotspot, Type == IMAGE_ICON ? SIDE / 2 : HOT_Y);
    DeleteObject(Info.hbmMask);
    DeleteObject(Info.hbmColor);
    ok(GetFrameInfo(Icon, 0, 0, &Rate, &Steps) != NULL, "No first frame\n");
    ok_long(Steps, Frames);
    for (Step = 0; Step < Frames; Step++)
        ok(DrawnColor(Icon, Step) == COLOR, "Step %lu has the color 0x%06lx\n", Step, DrawnColor(Icon, Step));
    DestroyCursor((HCURSOR)Icon);
}

static void TestSingleImages(void)
{
    static const char *Names[] = { "PNG", "32 bits", "24 bits" };
    DWORD Size, Kind, Cursor;

    for (Kind = HasPng ? ImagePng : Image32; Kind <= Image24; Kind++)
    {
        for (Cursor = 0; Cursor < 2; Cursor++)
        {
            winetest_push_context("%s %s", Cursor ? "cursor" : "icon", Names[Kind]);
            Size = PutImageFile(File, Kind, Cursor);
            WriteTestFile(Size);
            CheckImage(Cursor ? IMAGE_CURSOR : IMAGE_ICON, TRUE, 1);
            winetest_pop_context();
        }
    }
}

static void TestCutImages(void)
{
    static const struct
    {
        IMAGE_KIND Kind;
        DWORD Cut;
        BOOL FixSize;
        BOOL Loads;
    } Cases[] =
    {
        { Image32, SIDE * SIDE / 8, TRUE, TRUE },
        { Image32, SIDE * SIDE / 8, FALSE, FALSE },
        { Image32, SIDE * SIDE / 8 + 4, TRUE, FALSE },
        { Image24, SIDE * SIDE / 8, TRUE, TRUE },
        { Image24, SIDE * SIDE / 8 - 4, TRUE, TRUE },
        { Image24, SIDE * SIDE / 8 + 4, TRUE, FALSE },
    };
    DWORD Index, Size;

    for (Index = 0; Index < _countof(Cases); Index++)
    {
        winetest_push_context("cut %lu", Index);
        Size = PutImageFile(File, Cases[Index].Kind, TRUE) - Cases[Index].Cut;
        if (Cases[Index].FixSize) ((FILE_DIRECTORY *)File)->Size -= Cases[Index].Cut;
        WriteTestFile(Size);
        CheckImage(IMAGE_CURSOR, Cases[Index].Loads, 1);
        winetest_pop_context();
    }
}

static void TestAnimations(void)
{
    static const struct
    {
        IMAGE_KIND Kinds[2];
        DWORD Count;
        DWORD Claimed;
        DWORD Extra;
        DWORD Frames;
    } Cases[] =
    {
        { { Image32, Image32 }, 1, 1, 0, 1 },
        { { ImagePng, ImagePng }, 1, 1, 0, 1 },
        { { Image32, Image32 }, 2, 2, 0, 2 },
        { { Image24, Image32 }, 2, 2, 0, 2 },
        { { ImagePng, ImagePng }, 2, 2, 0, 2 },
        { { Image32, ImagePng }, 2, 2, 0, 2 },
        { { Image32, Image32 }, 2, 2, 1, 2 },
        { { ImagePng, Image32 }, 2, 2, 1, 2 },
        { { ImagePng, Image32 }, 2, 2, 2, 2 },
        { { Image32, Image32 }, 2, 1, 0, 1 },
    };
    DWORD Index, Size;

    for (Index = 0; Index < _countof(Cases); Index++)
    {
        if (!HasPng && (Cases[Index].Kinds[0] == ImagePng || Cases[Index].Kinds[1] == ImagePng)) continue;
        winetest_push_context("animation %lu", Index);
        Size = PutAnimation(File, Cases[Index].Kinds, Cases[Index].Count, Cases[Index].Claimed, Cases[Index].Extra);
        WriteTestFile(Size);
        CheckImage(IMAGE_CURSOR, TRUE, Cases[Index].Frames);
        winetest_pop_context();
    }
}

static void TestSystemImages(void)
{
    HANDLE Image;

    SetLastError(0xDEAD);
    Image = LoadImageW(NULL, (LPCWSTR)IDC_ARROW, IMAGE_CURSOR, 0, 0, LR_DEFAULTSIZE);
    ok(Image == NULL, "A system cursor is loaded without LR_SHARED\n");
    ok_err(ERROR_RESOURCE_NAME_NOT_FOUND);
    SetLastError(0xDEAD);
    Image = LoadImageW(NULL, (LPCWSTR)IDI_WARNING, IMAGE_ICON, 0, 0, LR_DEFAULTSIZE);
    ok(Image == NULL, "A system icon is loaded without LR_SHARED\n");
    ok_err(ERROR_RESOURCE_TYPE_NOT_FOUND);
    ok(LoadImageW(NULL, (LPCWSTR)IDC_ARROW, IMAGE_CURSOR, 0, 0, LR_DEFAULTSIZE | LR_SHARED) != NULL, "No shared cursor\n");
    ok(LoadImageW(NULL, (LPCWSTR)IDI_WARNING, IMAGE_ICON, 0, 0, LR_DEFAULTSIZE | LR_SHARED) != NULL, "No shared icon\n");
    Image = LoadImageW(NULL, MAKEINTRESOURCEW(OBM_CLOSE), IMAGE_BITMAP, 0, 0, 0);
    ok(Image != NULL, "No system bitmap, error %lu\n", GetLastError());
    DeleteObject(Image);
}

/* An icon is extracted from a cursor file, with its hot spot in the middle; an animation stays a cursor */
static void CheckExtract(BOOL Icons, LONG X, LONG Y)
{
    ICONINFO Info = { 0 };
    HICON Icon = NULL;
    UINT Id;

    ok_int(PrivateExtractIconsW(Path, 0, SIDE, SIDE, &Icon, &Id, 1, 0), 1);
    ok(Icon != NULL, "Nothing is extracted\n");
    if (!Icon) return;
    ok(GetIconInfo(Icon, &Info), "GetIconInfo failed with %lu\n", GetLastError());
    ok_int(Info.fIcon, Icons);
    ok_long(Info.xHotspot, X);
    ok_long(Info.yHotspot, Y);
    ok_hex(DrawnColor(Icon, 0), COLOR);
    DeleteObject(Info.hbmMask);
    DeleteObject(Info.hbmColor);
    DestroyIcon(Icon);
}

static void TestExtract(void)
{
    static const IMAGE_KIND Animation[] = { Image32, Image32 };
    DWORD Kind, Cursor;

    for (Kind = HasPng ? ImagePng : Image32; Kind <= Image24; Kind++)
    {
        for (Cursor = 0; Cursor < 2; Cursor++)
        {
            winetest_push_context("extract %lu %s", Kind, Cursor ? "cursor" : "icon");
            WriteTestFile(PutImageFile(File, Kind, Cursor));
            CheckExtract(TRUE, SIDE / 2, SIDE / 2);
            winetest_pop_context();
        }
    }
    winetest_push_context("extract animation");
    WriteTestFile(PutAnimation(File, Animation, 2, 2, 0));
    CheckExtract(FALSE, 5, 7);
    winetest_pop_context();
}

static void CheckHotSpot(HICON Cursor, LONG X, LONG Y)
{
    ICONINFO Info = { 0 };

    ok(Cursor != NULL && GetIconInfo(Cursor, &Info), "No cursor\n");
    ok_long(Info.xHotspot, X);
    ok_long(Info.yHotspot, Y);
    DeleteObject(Info.hbmMask);
    DeleteObject(Info.hbmColor);
    DestroyCursor((HCURSOR)Cursor);
}

static void TestScaledHotSpots(void)
{
    static const struct
    {
        SHORT X, Y;
        int Size;
        LONG ScaledX, ScaledY;
    } Cases[] =
    {
        { 5, 7, 8, 1, 2 },
        { 5, 7, 16, 3, 4 },
        { 5, 7, 20, 3, 4 },
        { 5, 7, 24, 4, 5 },
        { 5, 7, 31, 5, 7 },
        { 5, 7, 48, 8, 11 },
        { 5, 7, 64, 10, 14 },
        { 31, 30, 8, 8, 8 },
        { 31, 30, 28, 27, 26 },
        { 1, 0, 8, 0, 0 },
        { 1, 0, 16, 1, 0 },
        { 40, 15, 17, 21, 8 },
        { -1, -1, 16, 0, 0 },
        { -1, -1, 48, -1, -1 },
    };
    BYTE *Resource = File + sizeof(FILE_DIRECTORY) - 2 * sizeof(SHORT);
    DWORD Index, Size;
    HICON Cursor;

    for (Index = 0; Index < _countof(Cases); Index++)
    {
        int Side = Cases[Index].Size;

        winetest_push_context("hot spot %lu", Index);
        Size = PutImageFile(File, Image32, TRUE);
        ((FILE_DIRECTORY *)File)->HotX = Cases[Index].X;
        ((FILE_DIRECTORY *)File)->HotY = Cases[Index].Y;
        WriteTestFile(Size);
        CheckHotSpot(LoadImageW(NULL, Path, IMAGE_CURSOR, Side, Side, LR_LOADFROMFILE), Cases[Index].ScaledX,
                     Cases[Index].ScaledY);
        if (Cases[Index].X >= 0)
        {
            Cursor = LoadImageW(NULL, Path, IMAGE_CURSOR, 0, 0, LR_LOADFROMFILE);
            CheckHotSpot(CopyImage(Cursor, IMAGE_CURSOR, Side, Side, 0), Cases[Index].ScaledX, Cases[Index].ScaledY);
            DestroyCursor((HCURSOR)Cursor);
        }
        memcpy(Resource, &Cases[Index].X, sizeof(SHORT));
        memcpy(Resource + sizeof(SHORT), &Cases[Index].Y, sizeof(SHORT));
        CheckHotSpot(CreateIconFromResourceEx(Resource, (DWORD)(File + Size - Resource), FALSE, 0x30000, Side, Side, 0),
                     Cases[Index].ScaledX, Cases[Index].ScaledY);
        winetest_pop_context();
    }
}

/* Windows PE lacks the module that decodes PNG images */
static BOOL CanLoadPng(void)
{
    HICON Icon;

    WriteTestFile(PutImageFile(File, ImagePng, FALSE));
    SetLastError(0xDEAD);
    Icon = LoadImageW(NULL, Path, IMAGE_ICON, 0, 0, LR_LOADFROMFILE);
    if (!Icon && GetLastError() == ERROR_MOD_NOT_FOUND) return FALSE;
    DestroyIcon(Icon);
    return TRUE;
}

START_TEST(CursorFileFrames)
{
    WCHAR Folder[MAX_PATH];

    GetTempPathW(_countof(Folder), Folder);
    ok(GetTempFileNameW(Folder, L"cff", 0, Path) != 0, "GetTempFileNameW failed with %lu\n", GetLastError());
    HasPng = CanLoadPng();
    if (!HasPng) skip("PNG images are not supported\n");
    TestSingleImages();
    TestCutImages();
    TestAnimations();
    TestSystemImages();
    TestExtract();
    TestScaledHotSpots();
    DeleteFileW(Path);
}
