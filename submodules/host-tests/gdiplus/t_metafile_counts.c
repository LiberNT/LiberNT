/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An EMF+ record whose count does not fit its data is refused before anything past the record is read
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <setjmp.h>
#include <stdlib.h>
#include <string.h>

static void *TestAlloc(size_t Bytes);
#define malloc TestAlloc
#include "dll/win32/gdiplus/metafile.c"
#undef malloc
#include <hostcheck.h>

#define RECORD_MAX 256
#define PATH_COMPRESSED 0x4000
#define CURVE_RELATIVE 0x800
#define CURVE_COMPRESSED 0x4000
#define SOLID_COLOR 0x8000

static union
{
    EmfPlusRecordHeader Header;
    BYTE Bytes[sizeof(EmfPlusRecordHeader) + RECORD_MAX];
} Record;
static BYTE *const Data = Record.Bytes + sizeof(EmfPlusRecordHeader);
static UINT DataSize;

static GpMetafile Metafile;
static GpGraphics Graphics;
static GpFont Font;
static GpSolidFill Brush;
static GpPath Path;
static GpBitmap Bitmap;
static GpImageAttributes Attributes;
static const GpImageAttributes *UsedAttributes;

static jmp_buf OutOfMemoryRaised;
static size_t LargestAlloc;
static UINT PathsMade, CurvesFilled, StringsDrawn, BitmapsMade, ImagesDrawn, ReadsPastRecord;

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File,
                const char *Function, const int Line, const char *Format, ...)
{
    (void)Class; (void)Channel; (void)File; (void)Function; (void)Line; (void)Format;
    return 0;
}

static void *TestAlloc(size_t Bytes)
{
    if (Bytes > LargestAlloc)
        LargestAlloc = Bytes;
    return Bytes > 0x10000 ? NULL : malloc(Bytes);
}

VOID WINAPI RaiseException(DWORD Code, DWORD Flags, DWORD Count, const ULONG_PTR *Arguments)
{
    (void)Code; (void)Flags; (void)Count; (void)Arguments;
    longjmp(OutOfMemoryRaised, 1);
}

static VOID CheckRead(const void *Start, UINT64 Bytes)
{
    const BYTE *Address = Start;

    if (Address >= Record.Bytes && Address < Record.Bytes + sizeof(Record) &&
        (Address < Data || Bytes > (UINT64)(Data + DataSize - Address)))
        ReadsPastRecord++;
}

GpStatus WINGDIPAPI GdipCreatePath2(GDIPCONST GpPointF *Points, GDIPCONST BYTE *Types, INT Count, GpFillMode Fill, GpPath **NewPath)
{
    PathsMade++;
    CheckRead(Points, (UINT64)(UINT)Count * sizeof(*Points));
    CheckRead(Types, (UINT)Count);
    if (!(Types >= Data && Types < Data + DataSize))
        ReadsPastRecord++;
    *NewPath = &Path;
    return Ok;
}

GpStatus WINGDIPAPI GdipDeletePath(GpPath *OldPath)
{
    return OldPath == &Path ? Ok : InvalidParameter;
}

GpStatus WINGDIPAPI GdipFillClosedCurve2(GpGraphics *Target, GpBrush *Fill, GDIPCONST GpPointF *Points, INT Count, REAL Tension, GpFillMode Mode)
{
    CurvesFilled++;
    CheckRead(Points, (UINT64)(UINT)Count * sizeof(*Points));
    return Ok;
}

GpStatus WINGDIPAPI GdipDrawDriverString(GpGraphics *Target, GDIPCONST UINT16 *Text, INT Length, GDIPCONST GpFont *TextFont,
                                         GDIPCONST GpBrush *Fill, GDIPCONST PointF *Positions, INT Flags, GDIPCONST GpMatrix *Matrix)
{
    StringsDrawn++;
    CheckRead(Text, (UINT64)(UINT)Length * sizeof(*Text));
    CheckRead(Positions, (UINT64)(UINT)Length * sizeof(*Positions));
    return Ok;
}

GpStatus WINGDIPAPI GdipCreateSolidFill(ARGB Color, GpSolidFill **Fill)
{
    *Fill = &Brush;
    return Ok;
}

GpStatus WINGDIPAPI GdipDeleteBrush(GpBrush *Fill)
{
    return Fill ? Ok : InvalidParameter;
}

GpStatus WINGDIPAPI GdipCreateBitmapFromScan0(INT Width, INT Height, INT Stride, PixelFormat Format, BYTE *Scan0, GpBitmap **NewBitmap)
{
    BitmapsMade++;
    CheckRead(Scan0, (UINT64)(Height - 1) * (UINT)Stride + ((UINT64)Width * PIXELFORMATBPP(Format) + 7) / 8);
    *NewBitmap = &Bitmap;
    return Ok;
}

GpStatus WINGDIPAPI GdipSetImagePalette(GpImage *Image, GDIPCONST ColorPalette *Palette)
{
    if (Palette->Count == 0 || Palette->Count > 256)
        return InvalidParameter;
    CheckRead(Palette, FIELD_OFFSET(ColorPalette, Entries) + Palette->Count * sizeof(ARGB));
    return Ok;
}

GpStatus WINGDIPAPI GdipDrawImagePointsRect(GpGraphics *Target, GpImage *Image, GDIPCONST GpPointF *Points, INT Count, REAL X,
                                            REAL Y, REAL Width, REAL Height, GpUnit Unit, GDIPCONST GpImageAttributes *Used,
                                            DrawImageAbort Callback, VOID *Context)
{
    HOST_CHECK(Image == &Bitmap.image && Count == 3 && Points[1].X == 8 && Points[2].Y == 8);
    ImagesDrawn++;
    UsedAttributes = Used;
    return Ok;
}

GpStatus WINGDIPAPI GdipDisposeImage(GpImage *Image)
{
    return Image == &Bitmap.image ? Ok : InvalidParameter;
}

static GpStatus Play(EmfPlusRecordType Type, UINT Flags, UINT Size)
{
    HOST_CHECK(Size <= RECORD_MAX);
    DataSize = Size;
    LargestAlloc = 0;
    PathsMade = CurvesFilled = StringsDrawn = BitmapsMade = ImagesDrawn = ReadsPastRecord = 0;
    memset(Metafile.objtable, 0, sizeof(Metafile.objtable));
    Metafile.objtable[1].type = ObjectTypeFont;
    Metafile.objtable[1].u.font = &Font;
    Metafile.objtable[2].type = ObjectTypeImage;
    Metafile.objtable[2].u.image = &Bitmap.image;
    Metafile.objtable[3].type = ObjectTypeImageAttributes;
    Metafile.objtable[3].u.image_attributes = &Attributes;
    if (setjmp(OutOfMemoryRaised))
        return OutOfMemory;
    return GdipPlayMetafileRecord(&Metafile, Type, Flags, Size, Data);
}

static VOID CheckRefused(const char *Name, GpStatus Status)
{
    HOST_CHECK_MSG(Status == InvalidParameter, "%s: status %d", Name, Status);
    HOST_CHECK_MSG(ReadsPastRecord == 0, "%s: %u reads past the record", Name, ReadsPastRecord);
    HOST_CHECK_MSG(LargestAlloc <= 8 * RECORD_MAX, "%s: %zu bytes asked for", Name, LargestAlloc);
    HOST_CHECK_MSG(PathsMade + CurvesFilled + StringsDrawn + BitmapsMade == 0, "%s: the record was used", Name);
}

static VOID CheckPlayed(const char *Name, GpStatus Status, UINT Uses)
{
    HOST_CHECK_MSG(Status == Ok, "%s: status %d", Name, Status);
    HOST_CHECK_MSG(ReadsPastRecord == 0, "%s: %u reads past the record", Name, ReadsPastRecord);
    HOST_CHECK_MSG(Uses == 1, "%s: used %u times", Name, Uses);
}

static GpStatus PlayPath(UINT Count, UINT PointFlags, UINT Size)
{
    EmfPlusPath *Points = (EmfPlusPath *)Data;

    memset(&Record, 0, sizeof(Record));
    Points->Version = VERSION_MAGIC2;
    Points->PathPointCount = Count;
    Points->PathPointFlags = PointFlags;
    return Play(EmfPlusRecordTypeObject, ObjectTypePath << 8, FIELD_OFFSET(EmfPlusPath, data) + Size);
}

static GpStatus PlayCurve(UINT Count, UINT Flags, UINT Size)
{
    EmfPlusFillClosedCurve *Curve = (EmfPlusFillClosedCurve *)&Record.Header;

    memset(&Record, 0, sizeof(Record));
    Curve->Count = Count;
    return Play(EmfPlusRecordTypeFillClosedCurve, SOLID_COLOR | Flags,
                FIELD_OFFSET(EmfPlusFillClosedCurve, PointData) - sizeof(EmfPlusRecordHeader) + Size);
}

static GpStatus PlayString(UINT Count, UINT Size)
{
    EmfPlusDrawDriverString *String = (EmfPlusDrawDriverString *)&Record.Header;

    memset(&Record, 0, sizeof(Record));
    String->GlyphCount = Count;
    return Play(EmfPlusRecordTypeDrawDriverString, SOLID_COLOR | 1,
                FIELD_OFFSET(EmfPlusDrawDriverString, VariableData) - sizeof(EmfPlusRecordHeader) + Size);
}

static GpStatus PlayBitmap(UINT Width, UINT Height, UINT Stride, PixelFormat Format, UINT PaletteCount, UINT Size)
{
    EmfPlusImage *Image = (EmfPlusImage *)Data;

    memset(&Record, 0, sizeof(Record));
    Image->Version = VERSION_MAGIC2;
    Image->Type = ImageDataTypeBitmap;
    Image->ImageData.bitmap.Width = Width;
    Image->ImageData.bitmap.Height = Height;
    Image->ImageData.bitmap.Stride = Stride;
    Image->ImageData.bitmap.PixelFormat = Format;
    Image->ImageData.bitmap.Type = BitmapDataTypePixel;
    ((EmfPlusPalette *)Image->ImageData.bitmap.BitmapData)->PaletteCount = PaletteCount;
    return Play(EmfPlusRecordTypeObject, ObjectTypeImage << 8,
                FIELD_OFFSET(EmfPlusImage, ImageData.bitmap.BitmapData) + Size);
}

/* Only the whole number of an attributes object selects it, any other number stands for no attributes */
static VOID CheckImage(DWORD AttributesId, const GpImageAttributes *Expected)
{
    EmfPlusDrawImagePoints *Points = (EmfPlusDrawImagePoints *)&Record.Header;
    EmfPlusDrawImage *Draw = (EmfPlusDrawImage *)&Record.Header;
    char Name[64];
    GpStatus Status;

    memset(&Record, 0, sizeof(Record));
    Draw->ImageAttributesID = AttributesId;
    Draw->RectData.rectF.Width = Draw->RectData.rectF.Height = 8;
    sprintf(Name, "image with attributes %#x", (unsigned)AttributesId);
    Status = Play(EmfPlusRecordTypeDrawImage, 2,
                  FIELD_OFFSET(EmfPlusDrawImage, RectData) - sizeof(EmfPlusRecordHeader) + sizeof(EmfPlusRectF));
    CheckPlayed(Name, Status, ImagesDrawn);
    HOST_CHECK_MSG(!ImagesDrawn || UsedAttributes == Expected, "%s: drawn with %p", Name, (void *)UsedAttributes);

    memset(&Record, 0, sizeof(Record));
    Points->ImageAttributesID = AttributesId;
    Points->count = 3;
    Points->PointData.pointsF[1].X = Points->PointData.pointsF[2].Y = 8;
    sprintf(Name, "image points with attributes %#x", (unsigned)AttributesId);
    Status = Play(EmfPlusRecordTypeDrawImagePoints, 2,
                  FIELD_OFFSET(EmfPlusDrawImagePoints, PointData) - sizeof(EmfPlusRecordHeader) + 3 * sizeof(EmfPlusPointF));
    CheckPlayed(Name, Status, ImagesDrawn);
    HOST_CHECK_MSG(!ImagesDrawn || UsedAttributes == Expected, "%s: drawn with %p", Name, (void *)UsedAttributes);
}

int main(void)
{
    GpStatus Status;

    Metafile.playback_graphics = &Graphics;

    Status = PlayPath(4, 0, 4 * 9);
    CheckPlayed("path", Status, PathsMade);
    Status = PlayPath(4, PATH_COMPRESSED, 4 * 5);
    CheckPlayed("compressed path", Status, PathsMade);
    CheckRefused("path one point short", PlayPath(5, 0, 4 * 9));
    CheckRefused("path whose size wraps to 1 byte", PlayPath(0x38E38E39, 0, 4));
    CheckRefused("compressed path of 2^32 + 4 bytes", PlayPath(0x33333334, PATH_COMPRESSED, 4));

    Status = PlayCurve(4, 0, 4 * 8);
    CheckPlayed("curve", Status, CurvesFilled);
    Status = PlayCurve(4, CURVE_COMPRESSED, 4 * 4);
    CheckPlayed("compressed curve", Status, CurvesFilled);
    Status = PlayCurve(4, CURVE_RELATIVE, 4 * 2);
    CheckPlayed("relative curve", Status, CurvesFilled);
    CheckRefused("curve one point short", PlayCurve(5, 0, 4 * 8));
    CheckRefused("curve of 2^32 + 32 bytes", PlayCurve(0x20000004, 0, 4 * 8));
    CheckRefused("compressed curve of 2^32 + 16 bytes", PlayCurve(0x40000004, CURVE_COMPRESSED, 4 * 4));
    CheckRefused("relative curve of 2^32 + 8 bytes", PlayCurve(0x80000004, CURVE_RELATIVE, 4 * 2));

    Status = PlayString(4, 4 * 10);
    CheckPlayed("string", Status, StringsDrawn);
    CheckRefused("string one glyph short", PlayString(5, 4 * 10));
    CheckRefused("string of 2^32 + 4 bytes", PlayString(0x1999999A, 4));

    Status = PlayBitmap(4, 4, 16, PixelFormat32bppARGB, 0, 4 * 16);
    CheckPlayed("bitmap", Status, BitmapsMade);
    Status = PlayBitmap(4, 4, 4, PixelFormat8bppIndexed, 2, 8 + 2 * 4 + 4 * 4);
    CheckPlayed("indexed bitmap", Status, BitmapsMade);
    CheckRefused("bitmap one row short", PlayBitmap(4, 5, 16, PixelFormat32bppARGB, 0, 4 * 16));
    CheckRefused("bitmap of 2^32 + 64 bytes", PlayBitmap(4, 0x10000004, 16, PixelFormat32bppARGB, 0, 4 * 16));
    CheckRefused("bitmap with rows longer than its stride", PlayBitmap(0x1000, 4, 16, PixelFormat32bppARGB, 0, 4 * 16));
    CheckRefused("palette of 2^32 + 8 bytes", PlayBitmap(4, 4, 4, PixelFormat8bppIndexed, 0x40000002, 8 + 2 * 4 + 4 * 4));

    CheckImage(3, &Attributes);
    CheckImage(0xFFFFFFFF, NULL);
    CheckImage(EmfPlusObjectTableSize, NULL);
    CheckImage(EmfPlusObjectTableSize - 1, NULL);
    CheckImage(2, NULL);
    CheckImage(0x103, NULL);
    CheckImage(0xFFFF0003, NULL);
    return HOST_CHECK_DONE();
}
