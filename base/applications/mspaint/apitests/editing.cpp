/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Paint masks, adjustment layers, Photoshop files and low memory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "layerfile.h"
#include "memory.h"
#include "psd.h"
#include "stroke.h"
#include <apitest.h>

using namespace Paint;

static Pixel
Flat(const Document *Doc, int X, int Y)
{
    return Doc->Flat()->Row(Y)[X];
}

static Mask *
Block(const Document *Doc, const Box &Area)
{
    Mask *Result = Mask::Create(Doc->Width(), Doc->Height());

    for (int y = Area.Top; Result && y < Area.Bottom; y++)
        memset(Result->Row(y) + Area.Left, 255, Area.Width());
    return Result;
}

static uint32_t
Sum(uint32_t Seed, const void *Data, size_t Size)
{
    const uint8_t *Bytes = (const uint8_t *)Data;

    for (size_t i = 0; i < Size; i++)
        Seed = (Seed ^ Bytes[i]) * 16777619u;
    return Seed;
}

static uint32_t
Print(const Document *Doc)
{
    uint32_t Result = 2166136261u;
    int Size[4] = { Doc->Width(), Doc->Height(), Doc->LayerCount(), Doc->Selection() ? 1 : Doc->QuickMask() ? 2 : 0 };

    Result = Sum(Result, Size, sizeof(Size));
    for (int i = 0; i < Doc->LayerCount(); i++)
    {
        const Layer &Item = Doc->LayerAt(i);
        int Facts[10] = { Item.Visible, Item.Clipped, Item.Locked, Item.CoverOff, Item.Opacity, (int)Item.Mode,
                         (int)Item.Adjust.Kind, Item.Cover != NULL, Item.Group, Item.Depth };
        Result = Sum(Result, Facts, sizeof(Facts));
        Result = Sum(Result, Item.Adjust.Values, sizeof(Item.Adjust.Values));
        Result = Sum(Result, Item.Name, wcslen(Item.Name) * sizeof(wchar_t));
        Result = Sum(Result, Item.Pixels->Data, Item.Pixels->Bytes());
        if (Item.Cover)
            Result = Sum(Result, Item.Cover->Data, Item.Cover->Bytes());
    }
    if (Doc->Selection())
        Result = Sum(Result, Doc->Selection()->Data, Doc->Selection()->Bytes());
    if (Doc->QuickMask())
        Result = Sum(Result, Doc->QuickMask()->Data, Doc->QuickMask()->Bytes());
    return Sum(Result, Doc->Flat()->Data, Doc->Flat()->Bytes());
}

static int
Farthest(const Image *A, const Image *B)
{
    int Most = 0;

    if (!A || !B || A->Width != B->Width || A->Height != B->Height)
        return 256;
    for (size_t i = 0; i < A->Bytes() / sizeof(Pixel); i++)
    {
        for (int c = 0; c < 32; c += 8)
            Most = Max(Most, abs((int)((A->Data[i] >> c) & 255) - (int)((B->Data[i] >> c) & 255)));
    }
    return Most;
}

static Tuning
Setup(Effect Kind, int First = 0, int Second = 0)
{
    Tuning Result;

    DefaultTuning(Kind, 0xFF000000, 0xFFFFFFFF, &Result);
    if (Kind != Effect::Invert)
        Result.Values[0] = First;
    if (Second)
        Result.Values[1] = Second;
    return Result;
}

static Document *
Sample()
{
    Document *Doc = Document::Create(48, 32, L"Background", true);

    if (!Doc)
        return NULL;
    Doc->Fill(0xFF204060, NULL);
    Doc->AddLayer(L"Ink", NULL);
    Doc->Select(Block(Doc, MakeBox(4, 4, 30, 24)), Combine::Replace);
    Doc->Fill(0x80800000, NULL);
    Doc->AddCover(false);
    Doc->TargetCover(false);
    Doc->AddLayer(L"Shade", NULL);
    Doc->Deselect();
    Doc->Fill(0xFF00C080, NULL);
    Doc->SetLayerBlend(2, Blend::Overlay);
    Doc->SetLayerOpacity(2, 180);
    Doc->ClipLayer(2, true);
    Doc->AddAdjustment(L"Steps", Setup(Effect::Posterize, 5));
    Doc->Select(Block(Doc, MakeBox(10, 8, 40, 30)), Combine::Replace);
    return Doc;
}

static void
TestModes()
{
    static const struct
    {
        Blend Mode;
        Pixel Expected;
    } Cases[] = {
        { Blend::LinearBurn, 0xFF000041 }, { Blend::LinearLight, 0xFF4101FF }, { Blend::PinLight, 0xFF408081 },
        { Blend::HardMix, 0xFF0000FF },    { Blend::Exclusion, 0xFF80807F },   { Blend::Subtract, 0xFF004000 },
        { Blend::Divide, 0xFF80FFAA },     { Blend::DarkerColor, 0xFF8040C0 }, { Blend::LighterColor, 0xFF408080 } };

    for (int i = 0; i < (int)_countof(Cases); i++)
    {
        Pixel Result = BlendPixel(0xFF8040C0, 0xFF408080, Cases[i].Mode, 255);
        ok(Result == Cases[i].Expected, "Mode %d gives %08x, expected %08x\n", (int)Cases[i].Mode, Result,
           Cases[i].Expected);
    }
    ok_hex(BlendPixel(0xFF808080, 0xFF3060C0, Blend::Color, 255), BlendPixel(0xFF808080, 0xFF3060C0, Blend::Saturation, 255));
    ok_hex(BlendPixel(0xFFFFFFFF, 0xFF3060C0, Blend::Luminosity, 255), 0xFFFFFFFF);
    ok_hex(BlendPixel(0xFF000000, 0xFF3060C0, Blend::Luminosity, 255), 0xFF000000);
    for (int Mode = 0; Mode < (int)Blend::Count; Mode++)
    {
        for (int i = 0; i < 4096; i++)
        {
            Pixel Over = Premultiply((Pixel)i * 2654435761u), Under = Premultiply((Pixel)(i + 7) * 2246822519u);
            Pixel Whole = BlendPixel(Over, Under, (Blend)Mode, 200), Part = ClipPixel(Over, Under, (Blend)Mode, 200);
            unsigned a = AlphaOf(Whole);
            if (RedOf(Whole) > a || GreenOf(Whole) > a || BlueOf(Whole) > a || AlphaOf(Part) != AlphaOf(Under) ||
                RedOf(Part) > AlphaOf(Part) || GreenOf(Part) > AlphaOf(Part) || BlueOf(Part) > AlphaOf(Part))
            {
                ok(0, "Mode %d gives %08x and %08x\n", Mode, Whole, Part);
                break;
            }
        }
    }
}

static void
TestCover()
{
    Document *Doc = Document::Create(20, 10, L"Background", true);

    Doc->AddLayer(L"Ink", NULL);
    Doc->Fill(0xFFFF0000, NULL);
    Doc->Select(Block(Doc, MakeBox(0, 0, 10, 10)), Combine::Replace);
    ok(Doc->AddCover(false), "No mask\n");
    ok(Doc->OnCover(), "The new mask is not chosen\n");
    ok_hex(Flat(Doc, 3, 3), 0xFFFF0000);
    ok_hex(Flat(Doc, 15, 3), 0xFFFFFFFF);
    Doc->Deselect();
    ok(Doc->Fill(0xFF000000, NULL), "The mask does not take paint\n");
    ok_hex(Flat(Doc, 3, 3), 0xFFFFFFFF);
    ok_hex(Doc->ActiveLayer().Pixels->Row(3)[3], 0xFFFF0000);
    ok(Doc->Undo(), "No undo\n");
    ok_hex(Flat(Doc, 3, 3), 0xFFFF0000);
    ok_hex(Flat(Doc, 15, 3), 0xFFFFFFFF);
    ok(Doc->UseCover(false), "The mask does not turn off\n");
    ok_hex(Flat(Doc, 15, 3), 0xFFFF0000);
    ok(Doc->UseCover(true), "The mask does not turn on\n");
    ok(Doc->InvertCover(), "The mask does not invert\n");
    ok_hex(Flat(Doc, 15, 3), 0xFFFF0000);
    ok_hex(Flat(Doc, 3, 3), 0xFFFFFFFF);
    ok(Doc->RemoveCover(true), "The mask is not applied\n");
    ok_hex(Doc->ActiveLayer().Pixels->Row(3)[3], 0);
    ok_hex(Doc->ActiveLayer().Pixels->Row(3)[15], 0xFFFF0000);
    ok(!Doc->ActiveLayer().Cover && !Doc->OnCover(), "The mask is still there\n");
    delete Doc;
}

static void
TestClipAndLock()
{
    Document *Doc = Document::Create(20, 10, L"Background", false);

    Doc->Select(Block(Doc, MakeBox(5, 0, 15, 10)), Combine::Replace);
    Doc->Fill(0xFF0000FF, NULL);
    Doc->Deselect();
    Doc->AddLayer(L"Top", NULL);
    Doc->Fill(0xFFFF0000, NULL);
    ok(Doc->ClipLayer(1, true), "No clipping\n");
    ok_hex(Flat(Doc, 7, 3), 0xFFFF0000);
    ok_hex(Flat(Doc, 2, 3), 0);
    ok(Doc->ShowLayer(0, false), "The base does not hide\n");
    ok_hex(Flat(Doc, 7, 3), 0);
    Doc->Undo();
    ok(!Doc->ClipLayer(0, true), "The lowest layer clips\n");
    Doc->Activate(0);
    ok(Doc->LockLayer(0, true), "No lock\n");
    Doc->ShowLayer(1, false);
    ok(Doc->Fill(0xFF00FF00, NULL), "No fill\n");
    ok_hex(Flat(Doc, 7, 3), 0xFF00FF00);
    ok_hex(Flat(Doc, 2, 3), 0);
    delete Doc;
}

static void
TestAdjustmentLayer()
{
    Document *Doc = Document::Create(20, 10, L"Background", true);
    Tuning Values = Setup(Effect::Invert, 0);

    Doc->Fill(0xFF102030, NULL);
    ok(Doc->AddAdjustment(L"Invert", Values), "No adjustment\n");
    ok_hex(Flat(Doc, 5, 5), 0xFFEFDFCF);
    ok(Doc->SetLayerOpacity(1, 0), "No opacity\n");
    ok_hex(Flat(Doc, 5, 5), 0xFF102030);
    Doc->Undo();
    Doc->Select(Block(Doc, MakeBox(0, 0, 10, 10)), Combine::Replace);
    ok(Doc->Erase(), "The mask of an adjustment takes no erasing\n");
    ok_hex(Flat(Doc, 5, 5), 0xFF102030);
    ok_hex(Flat(Doc, 15, 5), 0xFFEFDFCF);
    uint32_t Before = Print(Doc);
    Doc->TryAdjustment(Setup(Effect::Threshold, 200));
    ok_hex(Flat(Doc, 15, 5), 0xFF000000);
    Doc->TryAdjustment(Values);
    ok(Print(Doc) == Before, "Trying an adjustment leaves traces\n");
    Image *Seen = Doc->Flat()->Clone();
    ok(Doc->MergeDown(), "No merge\n");
    ok_int(Doc->LayerCount(), 1);
    ok(Farthest(Seen, Doc->Flat()) == 0, "Merging changes the picture by %d\n", Farthest(Seen, Doc->Flat()));
    Drop(Seen);
    delete Doc;
}

static void
TestApply()
{
    Document *Doc = Sample();
    uint32_t Before;

    Doc->Activate(0);
    Before = Print(Doc);
    for (int k = 1; k <= (int)Effect::Outline; k++)
    {
        Tuning Values;
        if (ClassOf((Effect)k) == EffectClass::Select)
            continue;
        DefaultTuning((Effect)k, 0xFFFF0000, 0xFF00FF00, &Values);
        ok(Doc->BeginEdit() != NULL, "Effect %d does not start\n", k);
        ok(Doc->Apply(Values), "Effect %d fails\n", k);
        ok(Doc->Apply(Values), "Effect %d fails the second time\n", k);
        Doc->CancelEdit();
        ok(Print(Doc) == Before, "Effect %d leaves traces when canceled\n", k);
    }
    delete Doc;
}

static void
TestShapes()
{
    Document *Doc = Sample();
    uint32_t Before = Print(Doc);
    int Width = Doc->Width(), Height = Doc->Height();

    for (int i = 0; i < 4; i++)
        ok(Doc->Turn(1), "No turn\n");
    ok(Print(Doc) == Before, "Four quarter turns change the picture\n");
    ok(Doc->Flip(true) && Doc->Flip(true), "No flip\n");
    ok(Print(Doc) == Before, "Two flips change the picture\n");
    ok(Doc->Rotate(90), "No rotation\n");
    ok_int(Doc->Width(), Height);
    ok_int(Doc->Height(), Width);
    ok(Doc->Undo(), "No undo\n");
    ok(Print(Doc) == Before, "Undoing a rotation changes the picture\n");
    ok(Doc->Resize(Width * 2, Height * 2, Sampling::Hard), "No resize\n");
    ok(Doc->Resize(Width, Height, Sampling::Hard), "No resize\n");
    ok(Print(Doc) == Before, "Doubling and halving change the picture\n");
    delete Doc;

    Doc = Document::Create(30, 30, L"Ink", false);
    Doc->Select(Block(Doc, MakeBox(7, 9, 21, 12)), Combine::Replace);
    Doc->Fill(0xFF00FF00, NULL);
    ok(Doc->Trim(), "No trimming\n");
    ok_int(Doc->Width(), 14);
    ok_int(Doc->Height(), 3);
    delete Doc;
}

static void
TestSelections()
{
    Document *Doc = Document::Create(30, 20, L"Ink", true);

    Doc->Select(Block(Doc, MakeBox(2, 2, 12, 12)), Combine::Replace);
    ok(Doc->Select(Block(Doc, MakeBox(8, 8, 20, 18)), Combine::Intersect), "No selection\n");
    Box Area = MaskBounds(Doc->Selection());
    ok(Area.Left == 8 && Area.Top == 8 && Area.Right == 12 && Area.Bottom == 12, "Wrong common part\n");
    Doc->Deselect();
    ok(Doc->CanReselect() && Doc->Reselect() && Doc->Selection(), "The selection does not come back\n");
    Doc->Fill(0xFFFF0000, NULL);
    ok(Doc->LayerFromSelection(L"Cut", true), "No layer\n");
    ok_int(Doc->LayerCount(), 2);
    ok_hex(Doc->LayerAt(0).Pixels->Row(9)[9], 0);
    ok_hex(Doc->LayerAt(1).Pixels->Row(9)[9], 0xFFFF0000);
    ok_hex(Doc->LayerAt(1).Pixels->Row(3)[3], 0);
    delete Doc;
}

static const char *
Tree(const Document *Doc)
{
    static char Text[3 * MaxLayers + 1];
    int At = 0;

    for (int i = Doc->LayerCount() - 1; i >= 0; i--)
    {
        Text[At++] = (char)Doc->LayerAt(i).Name[0];
        Text[At++] = (char)('0' + Doc->LayerAt(i).Depth);
    }
    Text[At] = 0;
    return Text;
}

static bool
Sound(const Document *Doc)
{
    int Most = 0;

    for (int i = Doc->LayerCount() - 1; i >= 0; i--)
    {
        const Layer &Item = Doc->LayerAt(i);
        if (Item.Depth > Most || (Item.Group && Item.Depth == MaxDepth) || (Item.Group && Item.Clipped))
            return false;
        Most = Item.Depth + Item.Group;
    }
    return Doc->ActiveIndex() >= 0 && Doc->ActiveIndex() < Doc->LayerCount();
}

static Document *
Stack(const wchar_t *Names)
{
    Document *Doc = Document::Create(8, 8, L"a", true);
    wchar_t Name[2] = { 0, 0 };

    for (int i = 0; Names[i]; i++)
    {
        Name[0] = Names[i];
        Doc->AddLayer(Name, NULL);
        Doc->Fill(MakePixel(160, (unsigned)(i * 50) % 160, (unsigned)(90 + i * 30) % 160, 40),
                  NULL);
        Doc->SetLayerBlend(i + 1, i & 1 ? Blend::Multiply : Blend::Difference);
    }
    return Doc;
}

static void
TestGroupTree()
{
    Document *Doc = Stack(L"bcd");
    Pixel Before = Flat(Doc, 3, 3), Below;

    ok_str(Tree(Doc), "d0c0b0a0");
    Doc->Activate(2);
    ok(Doc->GroupLayer(L"G"), "No group\n");
    ok_str(Tree(Doc), "d0G0c1b0a0");
    ok_int(Doc->ActiveIndex(), 3);
    ok_int(Doc->FirstOf(3), 2);
    ok_int(Doc->ParentOf(2), 3);
    ok_int(Doc->ParentOf(3), -1);
    ok_int((int)Doc->LayerAt(3).Mode, (int)Blend::Through);
    ok_hex(Flat(Doc, 3, 3), Before);
    ok(!Doc->CanEdit(), "A group can be painted on\n");
    ok(!Doc->ClipLayer(3, true), "A group is clipped\n");
    ok(!Doc->SetLayerBlend(4, Blend::Through), "A layer lets the group mode in\n");
    ok(Doc->PlaceLayer(1, 3, 1), "The layer does not go into the group\n");
    ok_str(Tree(Doc), "d0G0b1c1a0");
    ok_int(Doc->ActiveIndex(), 2);
    ok(Doc->ShiftLayer(true), "The layer does not leave the group\n");
    ok_str(Tree(Doc), "d0b0G0c1a0");
    ok(Doc->ShiftLayer(false), "The layer does not come back\n");
    ok_str(Tree(Doc), "d0G0b1c1a0");
    ok(Doc->ShiftLayer(false), "The layer does not go down\n");
    ok_str(Tree(Doc), "d0G0c1b1a0");
    ok_hex(Flat(Doc, 3, 3), Before);
    ok(Doc->ShiftLayer(false), "The layer does not leave below\n");
    ok_str(Tree(Doc), "d0G0c1b0a0");
    ok(Doc->ShiftLayer(true), "The layer does not enter from below\n");
    ok_str(Tree(Doc), "d0G0c1b1a0");
    ok(Doc->GroupLayer(L"H"), "No inner group\n");
    ok_str(Tree(Doc), "d0G0c1H1b2a0");
    ok_hex(Flat(Doc, 3, 3), Before);
    Doc->Activate(4);
    ok(!Doc->PlaceLayer(4, 2, 2), "A group goes into itself\n");
    Doc->CloseGroup(4, true);
    Doc->Activate(0);
    ok(Doc->ShiftLayer(true), "The layer does not pass the closed group\n");
    ok_str(Tree(Doc), "d0a0G0c1H1b2");
    Doc->Undo();
    Doc->Activate(3);
    Doc->CloseGroup(4, true);
    ok_int(Doc->ActiveIndex(), 4);
    ok(Doc->DuplicateLayer(L"I"), "The group is not copied\n");
    ok_str(Tree(Doc), "d0I0c1H1b2G0c1H1b2a0");
    ok_int(Doc->ActiveIndex(), 8);
    ok(Doc->LayerAt(5).Pixels != Doc->LayerAt(1).Pixels, "The copy shares its pixels\n");
    ok(Doc->DeleteLayer(), "The group is not deleted\n");
    ok_str(Tree(Doc), "d0G0c1H1b2a0");
    ok(Doc->Ungroup(), "The group stays\n");
    ok_str(Tree(Doc), "d0c0H0b1a0");
    ok_hex(Flat(Doc, 3, 3), Before);
    Doc->Activate(1);
    ok(Doc->Ungroup(), "The group around the layer stays\n");
    ok_str(Tree(Doc), "d0c0b0a0");
    ok(!Doc->Ungroup(), "There is one more group\n");

    Doc->Activate(2);
    Doc->GroupLayer(L"G");
    Doc->PlaceLayer(1, 2, 1);
    Doc->Activate(3);
    ok(Doc->SetLayerBlend(3, Blend::Normal), "The group keeps its mode\n");
    Below = Flat(Doc, 3, 3);
    ok(Below != Before, "The group does not hold its layers together\n");
    ok(Doc->CanMergeDown() && Doc->MergeDown(), "The group is not merged\n");
    ok_str(Tree(Doc), "d0G0a0");
    ok(Doc->CanEdit(), "The merged group is no layer\n");
    ok_hex(Flat(Doc, 3, 3), Below);
    Doc->Undo();
    ok(Doc->ShowLayer(3, false) && !Doc->Shown(1) && Doc->Shown(0), "The layers of a hidden group show\n");
    ok(Doc->ShowOnly(1) && Doc->Shown(1) && !Doc->LayerAt(2).Visible && !Doc->LayerAt(0).Visible,
       "The layer is not alone\n");
    ok(Doc->ShowOnly(3) && Doc->LayerAt(1).Visible && !Doc->LayerAt(2).Visible && !Doc->LayerAt(4).Visible,
       "The group changes inside\n");
    delete Doc;

    Doc = Document::Create(8, 8, L"a", true);
    for (int i = 0; i < MaxDepth; i++)
        ok(Doc->GroupLayer(L"G") == true, "Group %d fails\n", i), Doc->Activate(0);
    ok(!Doc->CanGroup() && !Doc->GroupLayer(L"G"), "The groups go too deep\n");
    ok_hex(Flat(Doc, 3, 3), 0xFFFFFFFF);
    ok(Sound(Doc), "The groups are broken\n");
    Doc->Activate(MaxDepth);
    ok(!Doc->CanDelete() && !Doc->DeleteLayer(), "The last group is deleted\n");
    delete Doc;
}

static void
TestGroupLook()
{
    Document *Doc = Document::Create(8, 8, L"a", false);
    Mask *Half;

    Doc->Fill(0xFF204060, NULL);
    Doc->AddLayer(L"b", NULL);
    Half = Block(Doc, MakeBox(0, 0, 4, 8));
    Doc->Fill(0xFFC08040, Half);
    Doc->GroupLayer(L"G");
    Doc->Activate(1);
    Doc->AddAdjustment(L"i", Setup(Effect::Invert));
    ok_str(Tree(Doc), "G0i1b1a0");
    ok_hex(Flat(Doc, 1, 1), 0xFF3F7FBF);
    ok_hex(Flat(Doc, 6, 1), 0xFFDFBF9F);
    Doc->Activate(3);
    Doc->SetLayerOpacity(3, 128);
    ok_hex(Flat(Doc, 1, 1), Mix(0xFF204060, 0xFF3F7FBF, 128));
    ok_hex(Flat(Doc, 6, 1), Mix(0xFF204060, 0xFFDFBF9F, 128));
    Doc->SetLayerOpacity(3, 255);
    Doc->Select(Block(Doc, MakeBox(0, 0, 8, 4)), Combine::Replace);
    ok(Doc->AddCover(false), "The group takes no mask\n");
    Doc->Deselect();
    ok_hex(Flat(Doc, 6, 1), 0xFFDFBF9F);
    ok_hex(Flat(Doc, 6, 6), 0xFF204060);
    ok_hex(Flat(Doc, 1, 6), 0xFF204060);
    ok(Doc->CanEdit() && Doc->OnCover(), "The mask of the group is not painted\n");
    Doc->SetLayerBlend(3, Blend::Normal);
    ok_hex(Flat(Doc, 1, 1), 0xFF3F7FBF);
    ok_hex(Flat(Doc, 6, 1), 0xFF204060);
    Doc->SetLayerBlend(3, Blend::Multiply);
    ok_hex(Flat(Doc, 1, 1), BlendPixel(0xFF3F7FBF, 0xFF204060, Blend::Multiply, 255));
    Doc->ShowLayer(3, false);
    ok_hex(Flat(Doc, 1, 1), 0xFF204060);
    ok_hex(Flat(Doc, 6, 1), 0xFF204060);
    ok(Doc->Resize(16, 16, Sampling::Hard) && Doc->LayerAt(3).Group && Doc->LayerAt(3).Cover->Width == 16,
       "The group is lost\n");
    Drop(Half);
    delete Doc;
}

static void
TestGroupsAtRandom()
{
    Document *Doc = Stack(L"bcdef"), *Read;
    uint32_t Seed = 7, Last;

    for (int Turn = 0; Turn < 600; Turn++)
    {
        List<uint8_t> Own, Photoshop;
        int Count = Doc->LayerCount(), Kind, Position = Doc->Position();
        bool Bad = false;
        Seed = Hash(Seed + 1);
        Kind = (int)(Seed >> 8) % 9;
        Doc->Activate((int)(Seed >> 16) % Count);
        Last = Print(Doc);
        switch (Kind)
        {
            case 0: Doc->GroupLayer(L"G"); break;
            case 1: Doc->PlaceLayer(Doc->ActiveIndex(), (int)(Seed >> 4) % (Count + 1), (int)(Seed >> 20) % 4); break;
            case 2: Doc->ShiftLayer(true); break;
            case 3: Doc->ShiftLayer(false); break;
            case 4: Count > 5 ? Doc->DeleteLayer() : Doc->AddLayer(L"n", NULL); break;
            case 5: Count < 14 ? Doc->DuplicateLayer(L"k") : Doc->Ungroup(); break;
            case 6: Doc->ClipLayer(Doc->ActiveIndex(), !Doc->ActiveLayer().Clipped); break;
            case 7: Doc->SetLayerBlend(Doc->ActiveIndex(), Seed & 1 ? Blend::Normal : Blend::Screen); break;
            case 8: Doc->SetLayerOpacity(Doc->ActiveIndex(), (uint8_t)(Seed >> 12)); break;
        }
        ok(Sound(Doc), "Turn %d, change %d breaks the groups: %s\n", Turn, Kind, Tree(Doc));
        if (Doc->Position() != Position)
        {
            uint32_t Now = Print(Doc);
            Bad = !Doc->Undo() || Print(Doc) != Last || !Doc->Redo() || Print(Doc) != Now;
            ok(!Bad, "Turn %d, change %d is not undone\n", Turn, Kind);
        }
        if (Turn % 10)
            continue;
        Last = Print(Doc);
        ok(SaveLayers(Doc, &Own) && SavePsd(Doc, &Photoshop), "Turn %d: no files\n", Turn);
        Read = LoadLayers(Own.Data(), (size_t)Own.Count());
        ok(Read && Print(Read) == Last, "Turn %d: the file changes the picture\n", Turn);
        delete Read;
        Read = LoadPsd(Photoshop.Data(), (size_t)Photoshop.Count(), L"a");
        ok(Read && Print(Read) == Last, "Turn %d: the Photoshop file changes the picture\n", Turn);
        delete Read;
    }
    delete Doc;
}

static void
TestQuickMask()
{
    Document *Doc = Document::Create(40, 30, L"Background", true);
    uint32_t Plain = Print(Doc), Chosen, Painted;
    Mask *Half = Block(Doc, MakeBox(0, 0, 20, 30));

    ok(Doc->UseQuickMask(true) && Doc->QuickMask() && !Doc->Selection(), "The quick mask does not start\n");
    ok(!Doc->UseQuickMask(true), "The quick mask starts twice\n");
    ok_int(Doc->QuickMask()->Row(5)[5], 255);
    ok(Doc->UseQuickMask(false) && !Doc->Selection() && !Doc->QuickMask(), "An untouched mask selects something\n");
    ok(!Doc->CanReselect(), "The quick mask can be selected again\n");
    while (Doc->Undo())
        ;
    ok(Print(Doc) == Plain, "The picture changed\n");

    Doc->LockLayer(0, true);
    Doc->ShowLayer(0, false);
    Doc->UseQuickMask(true);
    ok(Doc->CanEdit() && Doc->Fill(0xFF000000, Half), "The mask is not painted\n");
    ok_int(Doc->QuickMask()->Row(5)[19], 0);
    ok_int(Doc->QuickMask()->Row(5)[20], 255);
    ok_hex(Doc->LayerAt(0).Pixels->Row(5)[5], 0xFFFFFFFF);
    ok(Doc->Fill(0xFF808080, Half), "The mask is not painted again\n");
    ok_int(Doc->QuickMask()->Row(5)[5], 128);
    Painted = Print(Doc);
    ok(Doc->InvertSelection() && Doc->QuickMask()->Row(5)[20] == 0, "The mask is not inverted\n");
    ok(Doc->Undo() && Print(Doc) == Painted, "The inverted mask stays\n");
    ok(Doc->UseQuickMask(false) && Doc->Selection() && !Doc->QuickMask(), "Nothing is selected\n");
    ok_int(Doc->Selection()->Row(5)[5], 128);
    ok_int(Doc->Selection()->Row(5)[20], 255);
    Chosen = Print(Doc);
    ok(Doc->Undo() && Print(Doc) == Painted, "The mask does not come back\n");
    ok(Doc->Undo() && Doc->QuickMask()->Row(5)[5] == 0, "The first color does not come back\n");
    ok(Doc->Undo() && Doc->QuickMask()->Row(5)[5] == 255, "The clean mask does not come back\n");
    ok(Doc->Undo() && !Doc->QuickMask() && !Doc->Selection(), "The quick mask stays\n");
    while (Doc->Redo())
        ;
    ok(Print(Doc) == Chosen, "The selection does not come back\n");

    Doc->UseQuickMask(true);
    ok(Doc->BeginEdit() && Doc->CommitMove(Block(Doc, MakeBox(0, 0, 3, 3))), "The move fails\n");
    ok(Doc->BeginEdit() != NULL, "The mask is not moved\n");
    Doc->Work()->Row(1)[1] = 0xFFFFFFFF;
    Doc->Edited(MakeBox(1, 1, 2, 2), true);
    ok(Doc->CommitMove(Block(Doc, MakeBox(0, 0, 3, 3))), "The move fails\n");
    ok(Doc->QuickMask() && Doc->QuickMask()->Row(1)[1] == 255 && Doc->QuickMask()->Row(2)[2] == 128,
       "The move replaces the mask\n");
    ok(Doc->ResizeCanvas(MakeBox(0, 0, 50, 30)) && Doc->QuickMask() && Doc->QuickMask()->Width == 50,
       "The mask keeps its size\n");
    ok(Doc->Fill(0xFF000000, NULL) && Doc->QuickMask(), "The mask is lost\n");
    ok(Doc->ResizeCanvas(MakeBox(0, 0, 40, 30)) && Doc->QuickMask(), "The empty mask is lost\n");
    ok(Doc->UseQuickMask(false) && !Doc->Selection(), "An empty selection is left\n");
    Drop(Half);
    delete Doc;
}

static void
TestHistorySize()
{
    Document *Doc = Document::Create(2048, 2048, L"Ink", true);
    size_t Most = 0;

    ok(Doc != NULL, "No document\n");
    if (!Doc)
        return;
    Doc->Select(Block(Doc, MakeBox(0, 0, 9, 9)), Combine::Replace);
    for (int i = 0; i < 100; i++)
    {
        Doc->InvertSelection();
        Most = Max(Most, Doc->HistoryBytes());
    }
    int Steps = 0;
    while (Doc->Undo())
        Steps++;
    ok(Steps >= 40 && Steps <= 64, "%d steps of 4 MB stay in 256 MB\n", Steps);
    ok(Most <= 256u << 20, "The history grows to %u MB\n", (unsigned)(Most >> 20));
    delete Doc;
}

static Document *
Styled(Effect Kind, int Opacity, Pixel Color, bool Clipped)
{
    Document *Doc = Document::Create(40, 40, L"Background", true);
    Tuning Values;

    Doc->Fill(0xFFFFFFFF, NULL);
    if (Clipped)
    {
        Doc->AddLayer(L"Base", NULL);
        Doc->Select(Block(Doc, MakeBox(5, 5, 30, 30)), Combine::Replace);
        Doc->Fill(0xFF808080, NULL);
        Doc->Deselect();
    }
    Doc->AddLayer(L"Ink", NULL);
    Doc->Select(Block(Doc, MakeBox(10, 10, 20, 20)), Combine::Replace);
    Doc->Fill(0xFFFF0000, NULL);
    Doc->Deselect();
    if (Clipped)
        Doc->ClipLayer(2, true);
    DefaultTuning(Kind, Color, 0, &Values);
    Values.Values[0] = Opacity;
    ok(Doc->SetStyle(StyleSlot(Kind), ToStyle(Values)), "Effect %d fails\n", (int)Kind);
    return Doc;
}

static void
SameAsFresh(Document *Doc, const char *What)
{
    List<uint8_t> Bytes;
    Document *Read;

    ok(SaveLayers(Doc, &Bytes), "%s: no file\n", What);
    Read = LoadLayers(Bytes.Data(), (size_t)Bytes.Count());
    ok(Read && !memcmp(Read->Flat()->Data, Doc->Flat()->Data, Doc->Flat()->Bytes()), "%s: the picture is stale\n", What);
    for (int i = 0; Read && i < Doc->LayerCount(); i++)
    {
        for (int k = 0; k < StyleCount; k++)
            ok(Read->LayerAt(i).Styles[k].Same(Doc->LayerAt(i).Styles[k]), "%s: effect %d changes\n", What, k);
    }
    delete Read;
}

static void
SameAsLayers(Document *Doc, const char *What)
{
    static const wchar_t *const Names[StyleCount] = { L"0", L"1", L"2", L"3", L"4" };
    Image *Before = Doc->Flat()->Clone();
    int Position = Doc->Position(), Active = Doc->ActiveIndex();
    Document *Plain = Doc->WithoutStyles();

    ok(Plain && !memcmp(Plain->Flat()->Data, Before->Data, Before->Bytes()), "%s: without effects it looks different\n",
       What);
    delete Plain;
    ok(Doc->StylesToLayers(Names) && !HasStyles(Doc->ActiveLayer()), "%s: no layers\n", What);
    ok(!wcscmp(Doc->ActiveLayer().Name, L"Ink"), "%s: another layer is active\n", What);
    ok(!memcmp(Doc->Flat()->Data, Before->Data, Before->Bytes()), "%s: the layers look different\n", What);
    ok(Doc->Undo() && Doc->Position() == Position && Doc->ActiveIndex() == Active, "%s: no single step\n", What);
    ok(!memcmp(Doc->Flat()->Data, Before->Data, Before->Bytes()), "%s: undo looks different\n", What);
    Before->Release();
}

static void
TestStyles()
{
    static const Effect Kinds[StyleCount] = { Effect::Shadow, Effect::OuterGlow, Effect::InnerShadow, Effect::ColorOverlay,
                                                Effect::Rim };
    Document *Doc = Styled(Effect::ColorOverlay, 100, 0xFF00FF00, false);
    Style Next;
    LayerLook Look;
    Tuning Values;

    ok(Doc->LayerCount() == 2 && Doc->ActiveIndex() == 1, "Wrong layers\n");
    ok_hex(Flat(Doc, 15, 15), 0xFF00FF00);
    ok_hex(Flat(Doc, 9, 15), 0xFFFFFFFF);
    ok(Doc->Undo() && !HasStyles(Doc->ActiveLayer()), "One step does not undo it\n");
    ok_hex(Flat(Doc, 15, 15), 0xFFFF0000);
    ok(Doc->Redo() && HasStyles(Doc->ActiveLayer()), "One step does not redo it\n");
    ok_hex(Flat(Doc, 15, 15), 0xFF00FF00);
    ok(Doc->ClearStyles() && !Doc->ClearStyles(), "Wrong clearing\n");
    ok_hex(Flat(Doc, 15, 15), 0xFFFF0000);
    delete Doc;

    Doc = Styled(Effect::InnerShadow, 100, 0xFF000000, false);
    ok(RedOf(Flat(Doc, 10, 10)) < RedOf(Flat(Doc, 19, 19)), "The shadow is not at the light side\n");
    ok_hex(Flat(Doc, 9, 9), 0xFFFFFFFF);
    delete Doc;

    for (int Place = -1; Place <= 1; Place++)
    {
        Doc = Styled(Effect::Rim, 100, 0xFF00FF00, false);
        Next = Doc->ActiveLayer().Styles[RimSlot];
        Next.Distance = (int16_t)Place;
        Next.Size = 4;
        ok(Doc->SetStyle(RimSlot, Next), "No outline\n");
        ok_hex(Flat(Doc, Place < 0 ? 9 : Place > 0 ? 5 : 7, 15), 0xFFFFFFFF);
        ok_hex(Flat(Doc, Place < 0 ? 10 : Place > 0 ? 6 : 8, 15), 0xFF00FF00);
        ok_hex(Flat(Doc, Place < 0 ? 13 : Place > 0 ? 9 : 11, 15), 0xFF00FF00);
        ok_hex(Flat(Doc, Place < 0 ? 14 : Place > 0 ? 10 : 12, 15), 0xFFFF0000);
        Doc->AddLayer(L"Top", NULL);
        Doc->Fill(0xFF0000FF, NULL);
        Doc->ClipLayer(2, true);
        ok_hex(Flat(Doc, 15, 15), 0xFF0000FF);
        ok_hex(Flat(Doc, Place < 0 ? 13 : Place > 0 ? 9 : 11, 15), 0xFF00FF00);
        SameAsFresh(Doc, "outline under a clipped layer");
        Doc->Activate(1);
        SameAsLayers(Doc, "outline under a clipped layer");
        Doc->Activate(2);
        Image *Before = Doc->Flat()->Clone();
        ok(Doc->MergeDown(), "No merging\n");
        ok(!memcmp(Doc->Flat()->Data, Before->Data, Before->Bytes()), "Merging moves the outline\n");
        Before->Release();
        delete Doc;
    }

    for (int k = 0; k < 2 * StyleCount; k++)
    {
        int Slot = k / 2, Position;
        bool Clipped = k & 1;
        char What[32];
        Doc = Styled(Kinds[Slot], 80, 0xFF2060C0, Clipped);
        sprintf(What, "effect %d%s", Slot, Clipped ? ", clipped" : "");
        ToTuning(Slot, Doc->ActiveLayer().Styles[Slot], &Values);
        ok(ToStyle(Values).Same(Doc->ActiveLayer().Styles[Slot]) && Values.Values[0] == 80, "%s: other values\n", What);
        SameAsFresh(Doc, What);
        SameAsLayers(Doc, What);
        Position = Doc->Position();

        Doc->Select(Block(Doc, MakeBox(24, 12, 34, 30)), Combine::Replace);
        ok(Doc->Fill(0xFF00C000, NULL), "%s: no fill\n", What);
        SameAsFresh(Doc, What);
        ok(Doc->Undo(), "%s: no undo\n", What);
        SameAsFresh(Doc, What);
        ok(Doc->Redo(), "%s: no redo\n", What);
        SameAsFresh(Doc, What);
        ok(Doc->AddCover(false), "%s: no mask\n", What);
        SameAsFresh(Doc, What);
        Doc->Select(Block(Doc, MakeBox(5, 26, 40, 28)), Combine::Replace);
        Doc->TargetCover(true);
        ok(Doc->Fill(0xFFFFFFFF, NULL), "%s: no fill in the mask\n", What);
        SameAsFresh(Doc, What);
        SameAsLayers(Doc, What);
        ok(Doc->UseCover(false), "%s: the mask stays\n", What);
        SameAsFresh(Doc, What);
        ok(Doc->DuplicateLayer(L"Twin"), "%s: no copy\n", What);
        SameAsFresh(Doc, What);
        Doc->Deselect();
        ok(Doc->Fill(0xFF101010, NULL), "%s: no fill in the copy\n", What);
        SameAsFresh(Doc, What);
        while (Doc->Position() > Position)
            Doc->Undo();
        SameAsFresh(Doc, What);

        Next = Doc->ActiveLayer().Styles[Slot];
        Next.Opacity = 30;
        Look = LookOf(Doc->ActiveLayer());
        Look.Styles[Slot] = Next;
        Doc->TryLook(Look);
        ok(Doc->Position() == Position, "%s: trying makes a step\n", What);
        SameAsFresh(Doc, What);
        for (int i = 0; i < StyleCount; i++)
        {
            DefaultTuning(Kinds[i], 0xFF402010 + 0x3000 * i, 0, &Values);
            ok(Doc->SetStyle(i, ToStyle(Values)), "%s: no effect %d beside it\n", What, i);
        }
        SameAsFresh(Doc, What);
        SameAsLayers(Doc, What);
        Position = Doc->Position();
        ok(Doc->SetStyle(Slot, Doc->ActiveLayer().Styles[Slot]) && Doc->Position() == Position, "%s: an empty step\n", What);
        if (Doc->CanMergeDown() && !Clipped)
        {
            Image *Before = Doc->Flat()->Clone();
            ok(Doc->MergeDown() && !HasStyles(Doc->ActiveLayer()), "%s: no merging\n", What);
            ok(!memcmp(Doc->Flat()->Data, Before->Data, Before->Bytes()), "%s: merging looks different\n", What);
            Before->Release();
        }
        Doc->GroupLayer(L"Group");
        ok(!Doc->SetStyle(0, Next), "%s: a group takes an effect\n", What);
        delete Doc;
    }
}

static void
TestFill()
{
    static const Effect Kinds[StyleCount] = { Effect::Shadow, Effect::OuterGlow, Effect::InnerShadow, Effect::ColorOverlay,
                                              Effect::Rim };
    Document *Doc = Styled(Effect::Rim, 100, 0xFF00FF00, false), *Read;
    Image *Full, *Half;
    List<uint8_t> Bytes;
    LayerLook Look;
    int Position = Doc->Position();

    ok_int(Doc->ActiveLayer().Fill, 255);
    Look = LookOf(Doc->ActiveLayer());
    Look.Opacity = 255;
    Look.Fill = 0;
    Doc->TryLook(Look);
    ok_hex(Flat(Doc, 15, 15), 0xFFFFFFFF);
    ok_hex(Flat(Doc, 8, 15), 0xFF00FF00);
    ok_int(Doc->Position(), Position);
    Look.Fill = 255;
    Doc->TryLook(Look);
    ok_hex(Flat(Doc, 15, 15), 0xFFFF0000);
    ok(Doc->SetLayerFill(1, 0) && !Doc->SetLayerFill(1, 0), "No fill\n");
    ok_int(Doc->Position(), Position + 1);
    ok_hex(Flat(Doc, 15, 15), 0xFFFFFFFF);
    ok_hex(Flat(Doc, 8, 15), 0xFF00FF00);
    Doc->AddLayer(L"Top", NULL);
    Doc->Fill(0xFF0000FF, NULL);
    Doc->ClipLayer(2, true);
    ok_hex(Flat(Doc, 15, 15), 0xFF0000FF);
    ok_hex(Flat(Doc, 8, 15), 0xFF00FF00);
    ok_hex(Flat(Doc, 3, 15), 0xFFFFFFFF);
    SameAsFresh(Doc, "clipped on an empty fill");
    Full = Doc->Flat()->Clone();
    ok(Doc->MergeDown(), "No merging\n");
    ok(!memcmp(Doc->Flat()->Data, Full->Data, Full->Bytes()), "Merging changes the picture\n");
    ok_int(Doc->ActiveLayer().Fill, 255);
    Full->Release();
    delete Doc;

    Doc = Styled(Effect::ColorOverlay, 100, 0xFF00FF00, false);
    Doc->SetLayerFill(1, 0);
    ok_hex(Flat(Doc, 15, 15), 0xFF00FF00);
    ok_hex(Flat(Doc, 25, 25), 0xFFFFFFFF);
    delete Doc;

    Doc = Styled(Effect::Shadow, 100, 0xFF000000, false);
    Full = Doc->Flat()->Clone();
    Doc->SetLayerFill(1, 0);
    ok_hex(Flat(Doc, 15, 15), 0xFFFFFFFF);
    ok(Flat(Doc, 21, 21) != 0xFFFFFFFF && Flat(Doc, 21, 21) == Full->Row(21)[21], "The shadow fades\n");
    Full->Release();
    delete Doc;

    Doc = Sample();
    for (int i = 0; i < Doc->LayerCount(); i++)
    {
        if (HasStyles(Doc->LayerAt(i)))
            continue;
        uint8_t Old = Doc->LayerAt(i).Opacity;
        Doc->SetLayerOpacity(i, (uint8_t)Mul255(Old, 100));
        Half = Doc->Flat()->Clone();
        Doc->SetLayerOpacity(i, Old);
        ok(Doc->SetLayerFill(i, 100), "Layer %d: no fill\n", i);
        ok(i + 1 < Doc->LayerCount() && Doc->LayerAt(i + 1).Clipped ? true : Farthest(Doc->Flat(), Half) <= 2,
           "Layer %d: fill differs from opacity by %d\n", i, Farthest(Doc->Flat(), Half));
        Half->Release();
    }
    SameAsFresh(Doc, "every layer half filled");
    ok(SavePsd(Doc, &Bytes), "No file\n");
    Read = LoadPsd(Bytes.Data(), (size_t)Bytes.Count(), L"Background");
    ok(Read != NULL, "The file does not open\n");
    for (int i = 0; Read && i < Doc->LayerCount(); i++)
        ok_int(Read->LayerAt(i).Fill, Doc->LayerAt(i).Fill);
    ok(Read && Farthest(Read->Flat(), Doc->Flat()) <= 1, "Photoshop files change the picture\n");
    delete Read;
    delete Doc;

    for (int k = 0; k < 4 * StyleCount; k++)
    {
        Document *Plain;
        Doc = Styled(Kinds[k / 4], 80, 0xFF2060C0, k & 1);
        if (k & 2)
            Doc->SetLayerOpacity(Doc->ActiveIndex(), 150);
        Doc->SetLayerFill(Doc->ActiveIndex(), 90);
        SameAsFresh(Doc, "an effect on a half filled layer");
        Plain = Doc->WithoutStyles();
        ok(Plain && ((k & 1) || Farthest(Plain->Flat(), Doc->Flat()) <= 2), "Effect %d, %d: the layers are off by %d\n", k / 4, k & 3,
           Plain ? Farthest(Plain->Flat(), Doc->Flat()) : 0);
        delete Plain;
        delete Doc;
    }
}

static void
TestSetsInFiles()
{
    Document *Doc = Document::Create(8, 8, L"Background", true), *Read;
    List<uint8_t> Bytes, Photoshop, Older;
    Tuning Values = Setup(Effect::Levels, 7);
    const uint8_t Mark[6] = { (uint8_t)Effect::Levels, 0, 0, 0, MaxValues, 0 };
    int At = 0;

    Values.Values[ValueAt(Effect::Levels, 1, 0)] = 30;
    Values.Values[ValueAt(Effect::Levels, 3, 4)] = 99;
    Doc->Fill(0xFFFFFFFF, NULL);
    ok(Doc->AddAdjustment(L"Levels", Values), "No adjustment\n");
    ok(SaveLayers(Doc, &Bytes) && SavePsd(Doc, &Photoshop), "No files\n");
    for (int k = 0; k < 2; k++)
    {
        Read = k ? LoadPsd(Photoshop.Data(), (size_t)Photoshop.Count(), L"Background") :
                   LoadLayers(Bytes.Data(), (size_t)Bytes.Count());
        ok(Read && Read->LayerCount() == 2, "File %d does not open\n", k);
        if (Read && Read->LayerCount() == 2)
        {
            for (int i = 0; i < NextSets + 15; i++)
            {
                if (i < 5 || i >= NextSets)
                    ok(Read->LayerAt(1).Adjust.Values[i] == Values.Values[i], "File %d changes value %d to %d\n", k, i,
                       (int)Read->LayerAt(1).Adjust.Values[i]);
            }
            ok_hex(Flat(Read, 2, 2), 0xFFFFFF5F);
        }
        delete Read;
    }

    while (At + 6 + MaxValues * 4 < Bytes.Count() && memcmp(Bytes.Data() + At, Mark, sizeof(Mark)))
        At++;
    ok(!memcmp(Bytes.Data() + At, Mark, sizeof(Mark)), "The values are not in the file\n");
    Older.Append(Bytes.Data(), 54);
    Older.Append(Bytes.Data() + 57, At - 60);
    Older.Append(Bytes.Data() + At, 4);
    Older.Append(Bytes.Data() + At + 6, OldValues * 4);
    Older.Append(Bytes.Data() + At + 6 + MaxValues * 4, Bytes.Count() - At - 6 - MaxValues * 4);
    Older.Data()[8] = 2;
    Read = LoadLayers(Older.Data(), (size_t)Older.Count());
    ok(Read && Read->LayerCount() == 2, "A file of the second version does not open\n");
    if (Read && Read->LayerCount() == 2)
    {
        ok_int(Read->LayerAt(1).Adjust.Values[0], 7);
        ok_int(Read->LayerAt(1).Adjust.Values[ValueAt(Effect::Levels, 1, 0)], 0);
        ok_int(Read->LayerAt(1).Adjust.Values[ValueAt(Effect::Levels, 3, 4)], 255);
        ok_hex(Flat(Read, 2, 2), 0xFFFFFFFF);
    }
    delete Read;
    delete Doc;
}

static void
TestFiles()
{
    Document *Doc = Sample(), *Read;
    List<uint8_t> Bytes;

    ok(SaveLayers(Doc, &Bytes), "No file\n");
    Doc->Deselect();
    Read = LoadLayers(Bytes.Data(), (size_t)Bytes.Count());
    ok(Read != NULL, "The file does not open\n");
    ok(Read && Print(Read) == Print(Doc), "The file changes the picture\n");
    delete Read;
    for (int i = 0; i < Bytes.Count(); i++)
    {
        Read = LoadLayers(Bytes.Data(), (size_t)i);
        if (Read)
            ok(0, "A file cut at %d opens\n", i);
        delete Read;
    }

    static const uint8_t Old[] = { 'L', 'P', 'A', 'I', 'N', 'T', '\r', '\n', 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0,
                                   1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 'B', 0, 1, 255, 0, 0, 15, 0, 0, 0, 0x78, 0x01,
                                   0x01, 0x04, 0x00, 0xFB, 0xFF, 0x30, 0x20, 0x10, 0xFF, 0x02, 0x43, 0x01, 0x60 };
    Read = LoadLayers(Old, sizeof(Old));
    ok(Read != NULL, "A file of the first version does not open\n");
    if (Read)
        ok_hex(Flat(Read, 0, 0), 0xFF102030);
    delete Read;
    delete Doc;
}

static void
TestPhotoshop()
{
    Document *Doc = Sample(), *Read;
    List<uint8_t> Bytes;

    ok(FitsPsd(Doc), "The sample does not fit\n");
    ok(SavePsd(Doc, &Bytes), "No file\n");
    ok(IsPsd(Bytes.Data(), (size_t)Bytes.Count()), "Not a Photoshop file\n");
    Read = LoadPsd(Bytes.Data(), (size_t)Bytes.Count(), L"Background");
    ok(Read != NULL, "The file does not open\n");
    if (Read)
    {
        ok_int(Read->LayerCount(), Doc->LayerCount());
        for (int i = 0; i < Read->LayerCount() && i < Doc->LayerCount(); i++)
        {
            const Layer &A = Doc->LayerAt(i), &B = Read->LayerAt(i);
            ok_wstr(B.Name, A.Name);
            ok(A.Mode == B.Mode && A.Opacity == B.Opacity && A.Clipped == B.Clipped && A.Visible == B.Visible &&
               A.Adjust.Kind == B.Adjust.Kind && !A.Cover == !B.Cover, "Layer %d changes\n", i);
            ok(!A.Cover || !B.Cover || !memcmp(A.Cover->Data, B.Cover->Data, A.Cover->Bytes()),
               "The mask of layer %d changes\n", i);
        }
        ok(Farthest(Doc->Flat(), Read->Flat()) <= 1, "The picture is off by %d\n",
           Farthest(Doc->Flat(), Read->Flat()));
    }
    delete Read;
    for (int i = 0; i < Bytes.Count(); i += 3)
        delete LoadPsd(Bytes.Data(), (size_t)i, L"Background");
    ok(Doc->AddAdjustment(L"Dull", Setup(Effect::Brightness, 0, -51)), "No adjustment\n");
    ok(!FitsPsd(Doc), "A contrast below the range of the file fits\n");
    delete Doc;
}

static Document *
Toned(const Tuning &Values)
{
    Document *Doc = Document::Create(16, 16, L"Background", true);
    Image *Picture = Doc->LayerAt(0).Pixels;

    for (int i = 0; i < 256; i++)
        Picture->Data[i] = MakePixel(255, (unsigned)i, (unsigned)(i * 7) & 255, (unsigned)(i * 31) & 255);
    Doc->Edited(Doc->Bounds());
    ok(Doc->AddAdjustment(L"Tone", Values), "No adjustment\n");
    return Doc;
}

static void
TestPhotoshopTones()
{
    for (int k = 1; k < (int)Effect::Count; k++)
    {
        Effect Kind = (Effect)k;
        const Slider *Sliders;
        const int *Names;
        int Count = SlidersOf(Kind, &Sliders), Wrong = 0, Curved = Kind == Effect::Curves;
        List<uint8_t> Bytes;
        Tuning Values;
        Document *Doc, *Read;

        if (ClassOf(Kind) != EffectClass::Adjust)
            continue;
        DefaultTuning(Kind, 0xFF204060, 0xFFE0C090, &Values);
        for (int Set = 0; Set < SetsOf(Kind, &Names); Set++)
        {
            for (int i = 0; i < Count; i++)
            {
                int Value = StartOf(Kind, Set, i) + (Curved && i == 4 ? -8 : 2) * (Set + i + 1);
                Values.Values[ValueAt(Kind, Set, i)] = Sliders[i].Switch ? 1 :
                                                       Clamp(Value, Sliders[i].Low, Sliders[i].High);
            }
        }
        Doc = Toned(Values);
        ok(FitsPsd(Doc), "Effect %d does not fit\n", k);
        ok(SavePsd(Doc, &Bytes), "Effect %d is not saved\n", k);
        Read = LoadPsd(Bytes.Data(), (size_t)Bytes.Count(), L"B");
        ok(Read && Read->LayerCount() == 2, "Effect %d flattens the picture\n", k);
        if (Read && Read->LayerCount() == 2)
        {
            ok_int((int)Read->LayerAt(1).Adjust.Kind, k);
            for (int Set = 0; Set < SetsOf(Kind, &Names); Set++)
            {
                for (int i = 0; i < Count; i++)
                {
                    int At = ValueAt(Kind, Set, i);
                    Wrong += abs(Read->LayerAt(1).Adjust.Values[At] - Values.Values[At]) > Curved;
                }
            }
            ok(!Wrong, "Effect %d changes %d values\n", k, Wrong);
            ok(Farthest(Doc->Flat(), Read->Flat()) <= (Curved ? 2 : Kind == Effect::HueSaturation), "Effect %d is off by %d\n",
               k, Farthest(Doc->Flat(), Read->Flat()));
        }
        delete Read;
        for (int i = 0; i < Bytes.Count(); i++)
            delete LoadPsd(Bytes.Data(), (size_t)i, L"B");
        delete Doc;
    }
}

static void
Grow(List<uint8_t> *Bytes, int At, int By)
{
    uint8_t *p = Bytes->Data() + At;
    uint32_t Value = (uint32_t)(p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]) + (uint32_t)By;

    for (int i = 0; i < 4; i++)
        p[i] = (uint8_t)(Value >> (24 - i * 8));
}

static void
TestForeignTones()
{
    static const uint8_t Bent[] = { '8', 'B', 'I', 'M', 'c', 'u', 'r', 'v', 0, 0, 0, 22, 0, 0, 1, 0, 0, 0, 1, 0, 3,
                                    0, 0, 0, 0, 0, 120, 0, 100, 0, 255, 0, 255, 0 };
    static const uint8_t Steep[] = { '8', 'B', 'I', 'M', 'c', 'u', 'r', 'v', 0, 0, 0, 26, 0, 0, 1, 0, 0, 0, 1, 0, 4,
                                     0, 255, 0, 0, 0, 0, 0, 20, 0, 255, 0, 40, 0, 0, 0, 255, 0 };
    static const uint8_t Back[] = { '8', 'B', 'I', 'M', 'c', 'u', 'r', 'v', 0, 0, 0, 22, 0, 0, 1, 0, 0, 0, 1, 0, 3,
                                    0, 0, 0, 0, 0, 120, 0, 0, 0, 255, 0, 255, 0 };
    static const uint8_t Legacy[] = { '8', 'B', 'I', 'M', 'b', 'r', 'i', 't', 0, 0, 0, 8, 0, 40, 255, 236, 0, 127,
                                      0, 0 };
    static const uint8_t Gray[] = { '8', 'B', 'I', 'M', 'm', 'i', 'x', 'r', 0, 0, 0, 14, 0, 1, 0, 1, 0, 40, 0, 50,
                                    0, 20, 0, 0, 0, 3 };
    static const struct
    {
        const uint8_t *Block;
        int Size, Layers;
        Effect Kind;
        int Values[5];
    } Tests[] = {
        { Bent, sizeof(Bent), 2, Effect::Curves, { 0, 23, 33, 20, 0 } },
        { Steep, sizeof(Steep), 1, Effect::None, { 0 } },
        { Back, sizeof(Back), 1, Effect::None, { 0 } },
        { Legacy, sizeof(Legacy), 1, Effect::None, { 0 } },
        { Gray, sizeof(Gray), 2, Effect::ChannelMixer, { 40, 50, 20, 3, 0 } },
    };
    Document *Doc = Toned(Setup(Effect::Invert)), *Read;
    List<uint8_t> Bytes;
    int At = 0, Mode;

    ok(SavePsd(Doc, &Bytes), "No file\n");
    while (At + 12 < Bytes.Count() && memcmp(Bytes.Data() + At, "8BIMnvrt", 8))
        At++;
    for (Mode = At; Mode > 0 && memcmp(Bytes.Data() + Mode, "8BIMnorm", 8);)
        Mode--;
    ok(At + 12 < Bytes.Count() && Mode, "The layer is not in the file\n");
    for (int i = 0; i < (int)_countof(Tests); i++)
    {
        List<uint8_t> Other;
        int More = Tests[i].Size - 12;
        Other.Append(Bytes.Data(), At);
        Other.Append(Tests[i].Block, Tests[i].Size);
        Other.Append(Bytes.Data() + At + 12, Bytes.Count() - At - 12);
        Grow(&Other, 34, More);
        Grow(&Other, 38, More);
        Grow(&Other, Mode + 12, More);
        Read = LoadPsd(Other.Data(), (size_t)Other.Count(), L"B");
        ok(Read && Read->LayerCount() == Tests[i].Layers, "Block %d gives %d layers\n", i,
           Read ? Read->LayerCount() : -1);
        if (Read && Read->LayerCount() == 2 && Tests[i].Layers == 2)
        {
            const Tuning &Values = Read->LayerAt(1).Adjust;
            ok_int((int)Values.Kind, (int)Tests[i].Kind);
            for (int k = 0; k < 4; k++)
            {
                ok_int(Values.Values[k], Tests[i].Values[k]);
                if (Tests[i].Kind == Effect::ChannelMixer)
                    ok_int(Values.Values[ValueAt(Effect::ChannelMixer, 2, k)], Tests[i].Values[k]);
            }
        }
        else if (Read)
            ok(!memcmp(Read->Flat()->Data, Doc->Flat()->Data, Doc->Flat()->Bytes()), "Block %d changes the picture\n", i);
        delete Read;
    }
    delete Doc;

    Doc = Toned(Setup(Effect::Threshold, 100));
    Bytes.Clear();
    ok(SavePsd(Doc, &Bytes), "No file\n");
    for (At = 0; At + 16 < Bytes.Count() && memcmp(Bytes.Data() + At, "8BIMthrs", 8);)
        At++;
    ok(!memcmp(Bytes.Data() + At + 8, "\0\0\0\4\0\144\0", 8), "Wrong threshold block\n");
    delete Doc;
}

static bool
Change(Document *Doc, int Which)
{
    static const Pixel Colors[2] = { 0xFFFF0000, 0x80004000 };
    static const Effect Kinds[] = { Effect::SurfaceBlur, Effect::LensBlur, Effect::OilPaint, Effect::Glow,
                                    Effect::Halftone, Effect::Clarity };
    BrushStyle Style = { Tip::Round, 9, 200, false, 0xFF00FF00, 50, 40, 3, 3, 0, Which == 36 };
    Stroke Line;
    Tuning Values;

    switch (Which)
    {
        case 0: return Doc->AddLayer(L"New", NULL);
        case 1: return Doc->DuplicateLayer(L"Copy");
        case 2: return Doc->DeleteLayer();
        case 3: return Doc->MergeDown();
        case 4: return Doc->Flatten(L"Flat");
        case 5: return Doc->SetLayerOpacity(1, 77);
        case 6: return Doc->InvertCover();
        case 7: return Doc->RemoveCover(true);
        case 8: return Doc->Select(Block(Doc, MakeBox(1, 1, 5, 5)), Combine::Add);
        case 9: return Doc->InvertSelection();
        case 10: return Doc->Fill(Colors[1], NULL);
        case 11: return Doc->Erase();
        case 12: return Doc->StretchLevels(true);
        case 13: return Doc->FlipLayer(true);
        case 14: return Doc->Resize(31, 77, Sampling::Sharp);
        case 15: return Doc->ResizeCanvas(MakeBox(-3, 5, 60, 20));
        case 16: return Doc->Turn(1);
        case 17: return Doc->Rotate(33);
        case 18: return Doc->LayerFromSelection(L"Part", true);
        case 19: return Doc->AddAdjustment(L"More", Setup(Effect::Levels, 9));
        case 20: return Doc->Undo();
        case 21:
            DefaultTuning(Effect::Shadow, 0xFF000000, 0, &Values);
            return Doc->SetStyle(StyleSlot(Values.Kind), ToStyle(Values));
        case 22:
        case 23:
        case 24:
            DefaultTuning(Which == 22 ? Effect::Median : Which == 23 ? Effect::Sharpen : Effect::Outline, Colors[0], 0,
                          &Values);
            if (!Doc->BeginEdit())
                return false;
            if (Doc->Apply(Values))
                return Doc->CommitEdit();
            Doc->CancelEdit();
            return false;
        case 27:
        case 28:
            DefaultTuning(Which == 27 ? Effect::InnerShadow : Effect::OuterGlow, 0xFF000000, 0, &Values);
            return Doc->SetStyle(StyleSlot(Values.Kind), ToStyle(Values));
        case 29:
        case 30:
        case 31:
        case 32:
        case 33:
        case 34:
            DefaultTuning(Kinds[Which - 29], Colors[0], 0, &Values);
            if (!Doc->BeginEdit())
                return false;
            if (Doc->Apply(Values))
                return Doc->CommitEdit();
            Doc->CancelEdit();
            return false;
        case 37:
        {
            Image *Pattern = Image::Create(3, 2);
            bool Done = Pattern && Doc->FillPattern(Pattern);
            Drop(Pattern);
            return Done;
        }
        case 38: return Doc->UseQuickMask(true);
        case 40: return Doc->GroupLayer(L"Group");
        case 41: return Doc->Ungroup();
        case 42: return Doc->MergeDown();
        case 43: return Doc->DuplicateLayer(L"Copy");
        case 44: return Doc->PlaceLayer(3, 0, 0);
        case 45: return Doc->DeleteLayer();
        case 46: return Doc->StylesToLayers(NULL);
        case 39:
        {
            Mask *Shape = Block(Doc, MakeBox(0, 0, 40, 20));
            bool Done;
            Style.Shape = Tip::Print;
            Style.Print = Shape;
            Done = Shape && Line.Begin(Doc, Style, StrokeKind::Paint, 10, 10, 1);
            if (Done)
                Line.End();
            Drop(Shape);
            return Done && !Line.Failed();
        }
        default:
            if (!Line.Begin(Doc, Style, Which == 25 ? StrokeKind::Paint : Which == 26 ? StrokeKind::Smudge :
                            StrokeKind::Heal, 10, 10, 1))
                return false;
            Line.MoveTo(30, 20, 1);
            Line.End();
            return !Line.Failed();
    }
}

static void
TestLowMemory()
{
    long Start = LiveBlocks;

    for (int Turn = 0; Turn < 94; Turn++)
    {
        int Which = Turn / 2;
        bool Done = false;
        int Points = 0;
        RefuseOnce = Turn & 1;
        for (long Limit = 1; !Done && Limit < 400; Limit++)
        {
            Document *Doc = Sample();
            Doc->Activate(1);
            if (Which == 46)
            {
                Tuning Values;
                for (int i = 0; i < StyleCount; i++)
                {
                    DefaultTuning(StyleKind(i), 0xFF000000, 0, &Values);
                    Doc->SetStyle(i, ToStyle(Values));
                }
            }
            else if (Which > 40)
                Doc->GroupLayer(L"Group");
            uint32_t Before = Print(Doc);
            Refusals = 0;
            AllocationsLeft = Limit;
            Done = Change(Doc, Which);
            bool Hit = Refusals != 0;
            AllocationsLeft = NeverFail;
            ok(Done || Hit, "Change %d fails with enough memory\n", Which);
            if (!Done)
            {
                ok(Print(Doc) == Before, "Change %d stops halfway at block %d\n", Which, (int)Limit);
                ok(!Doc->Bare(), "Change %d loses an effect at block %d\n", Which, (int)Limit);
                Points++;
            }
            if (!Done && !Hit)
                Done = true;
            Print(Doc);
            while (Doc->Undo())
                ;
            while (Doc->Redo())
                ;
            delete Doc;
        }
        ok(Done && Points, "Change %d never works, or never fails\n", Which);
    }
    RefuseOnce = false;
    ok(LiveBlocks == Start, "%d blocks are lost\n", (int)(LiveBlocks - Start));
}

static void
TestLowMemoryFiles()
{
    Document *Doc = Sample();
    List<uint8_t> Layered, Photoshop;
    long Start = LiveBlocks;

    ok(SaveLayers(Doc, &Layered) && SavePsd(Doc, &Photoshop), "No files\n");
    Start = LiveBlocks;
    for (int Which = 0; Which < 4; Which++)
    {
        bool Done = false;
        long Limit;
        for (Limit = 1; !Done && Limit < 2000; Limit++)
        {
            List<uint8_t> *Out = Allocate(1, 1) ? new List<uint8_t> : NULL;
            Document *Read = NULL;
            LiveBlocks--;
            AllocationsLeft = Limit;
            if (Which == 0)
                Done = SaveLayers(Doc, Out);
            else if (Which == 1)
                Done = SavePsd(Doc, Out);
            else if (Which == 2)
                Done = (Read = LoadLayers(Layered.Data(), (size_t)Layered.Count())) != NULL;
            else
                Done = (Read = LoadPsd(Photoshop.Data(), (size_t)Photoshop.Count(), L"B")) != NULL &&
                       Read->LayerCount() == Doc->LayerCount();
            AllocationsLeft = NeverFail;
            delete Read;
            delete Out;
        }
        ok(Done && Limit > 2, "File work %d never works, or never fails\n", Which);
    }
    ok(LiveBlocks == Start, "%d blocks are lost\n", (int)(LiveBlocks - Start));
    delete Doc;
}

START_TEST(editing)
{
    TestModes();
    TestCover();
    TestClipAndLock();
    TestAdjustmentLayer();
    TestApply();
    TestShapes();
    TestSelections();
    TestQuickMask();
    TestGroupTree();
    TestGroupLook();
    TestGroupsAtRandom();
    TestHistorySize();
    TestStyles();
    TestFill();
    TestSetsInFiles();
    TestFiles();
    TestPhotoshop();
    TestPhotoshopTones();
    TestForeignTones();
    TestLowMemory();
    TestLowMemoryFiles();
}
