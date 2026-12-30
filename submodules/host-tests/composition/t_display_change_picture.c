/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Windows keep their picture when the displays change
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "display_change.h"

static VOID Run(const char *Case, BOOL Device, BOOL Painting)
{
    PWND_REDIRECT r = Open(Device);
    ULONG Generation = r->Generation, Round;

    Fill(r->psurf, 0x112233);
    Fill(r->psurfFront, 0x112233);
    r->FrontValid = TRUE;
    r->BackDirtyValid = FALSE;
    g_Redirects[0].PaintCount = Painting;
    for (Round = 1; Round <= 2; Round++)
    {
        IntCompositionOnDisplayChangeBegin();
        HOST_CHECK_MSG(r->BackGlobalShare == 0 && r->psurfFront == NULL, "%s %u: a buffer of the old display is left", Case, Round);
        IntCompositionOnDisplayChangeEnd(TRUE);
        HOST_CHECK_MSG(Different(r->psurf, 0x112233) == 0, "%s %u: %u pixels of the window are lost", Case, Round,
                       Different(r->psurf, 0x112233));
        HOST_CHECK_MSG(r->FrontValid == !Painting, "%s %u: shown at once %d", Case, Round, r->FrontValid);
        if (!Painting)
            HOST_CHECK_MSG(Different(r->psurfFront, 0x112233) == 0, "%s %u: %u shown pixels are lost", Case, Round,
                           Different(r->psurfFront, 0x112233));
        HOST_CHECK_MSG((r->BackGlobalShare == SHARE) == Device && (r->FrontGlobalShare == SHARE) == Device,
                       "%s %u: the new buffers have the wrong kind", Case, Round);
        HOST_CHECK_MSG(r->Generation != Generation, "%s %u: the compositor can't see the new buffer", Case, Round);
        HOST_CHECK_MSG(UsedBuffers() == 2, "%s %u: %u buffers in use", Case, Round, UsedBuffers());
        HOST_CHECK_MSG(Display.cPdevRefs == 1, "%s %u: %d references", Case, Round, Display.cPdevRefs);
        Generation = r->Generation;
    }
    g_Redirects[0].PaintCount = 0;
}

/* A shown OpenGL frame changes places with the picture before it: the old one is in the window's buffer then */
static VOID RunOpenGl(BOOL Drawn, BOOL Painting)
{
    PWND_REDIRECT r = Open(FALSE);
    ULONG Index, Wrong = 0, WrongShown = 0;
    PULONG Pixels;

    g_GlWindows[0] = &Window;
    Fill(r->psurf, 0x112233);
    Fill(r->psurfFront, 0x445566);
    r->FrontValid = TRUE;
    r->BackDirtyValid = FALSE;
    if (Drawn)
    {
        const RECTL Row = {0, 1, CX, 2};

        Pixels = r->psurf->SurfObj.pvScan0;
        for (Index = CX; Index < 2 * CX; Index++)
            Pixels[Index] = 0x778899;
        IntCompositionDamageBacking(r->psurf, &Row);
    }
    g_Redirects[0].PaintCount = Painting;
    IntCompositionOnDisplayChangeBegin();
    IntCompositionOnDisplayChangeEnd(TRUE);
    HOST_CHECK(r->FrontValid == !Painting && !g_Redirects[0].PictureLost);
    if (r->psurf == NULL || (!Painting && r->psurfFront == NULL))
        HostFail("OpenGL, drawn %d, painting %d: a buffer is gone", Drawn, Painting);
    for (Index = 0; Index < PIXELS; Index++)
    {
        ULONG Color = Drawn && Index / CX == 1 ? 0x778899 : 0x445566;

        Wrong += ((PULONG)r->psurf->SurfObj.pvScan0)[Index] != Color;
        WrongShown += !Painting && ((PULONG)r->psurfFront->SurfObj.pvScan0)[Index] != Color;
    }
    HOST_CHECK_MSG(Wrong == 0 && WrongShown == 0, "OpenGL, drawn %d, painting %d: %u pixels and %u shown pixels are older",
                   Drawn, Painting, Wrong, WrongShown);
    g_Redirects[0].PaintCount = 0;
    g_GlWindows[0] = NULL;
}

int main(void)
{
    Run("system memory", FALSE, FALSE);
    Run("display memory", TRUE, FALSE);
    Run("system memory, painting", FALSE, TRUE);
    Run("display memory, painting", TRUE, TRUE);
    RunOpenGl(FALSE, FALSE);
    RunOpenGl(TRUE, FALSE);
    RunOpenGl(FALSE, TRUE);
    RunOpenGl(TRUE, TRUE);
    return HOST_CHECK_DONE();
}
