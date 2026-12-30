/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The shadow of a rounded box in Settings is its outline blurred in both directions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <shadow.h>

static std::vector<double>
Convolve(const std::vector<double> &First, const std::vector<double> &Second)
{
    std::vector<double> Result(First.size() + Second.size() - 1, 0.0);

    for (size_t i = 0; i < First.size(); i++)
    {
        for (size_t j = 0; j < Second.size(); j++)
            Result[i + j] += First[i] * Second[j];
    }
    return Result;
}

static std::vector<double>
ReferenceKernel(float Blur)
{
    if (Blur < 4.0f)
        return ShadowKernel(Blur);

    int Boxes[3];

    ShadowBoxes(Blur, Boxes);
    ok(Boxes[0] == Boxes[1] && (Boxes[2] & 1) && Boxes[2] - Boxes[0] <= 1, "Blur %d/1000: boxes of %d, %d and %d\n",
       (int)(Blur * 1000), Boxes[0], Boxes[1], Boxes[2]);

    std::vector<double> First(Boxes[0], 1.0 / Boxes[0]), Last(Boxes[2], 1.0 / Boxes[2]);

    return Convolve(Convolve(First, First), Last);
}

static void
CheckShadow(UINT Dpi, float Width, float Height, float Radius, float Offset, float Blur)
{
    const float Scale = Dpi / 96.0f, X = 96.0f * Scale, Y = 96.0f * Scale;
    ShadowMask Shadow = MakeShadow(X, Y, Width, Height, Radius, Offset, Blur);
    std::vector<double> Kernel = ReferenceKernel(Blur);
    const int Centre = (int)Kernel.size() / 2;
    const double Corner = std::min<double>(Radius, std::min<double>(Width, Height) / 2.0);
    std::vector<double> Rows((size_t)Shadow.Width * Shadow.Height, 0.0);
    UINT Wrong = 0, Used = 0;

    ok(Shadow.Left + Centre + 1 == (int)floor(X) && Shadow.Top + Centre + 1 == (int)floor(Y + Offset),
       "Dpi %u blur %d/1000: the shadow starts at %d,%d\n", Dpi, (int)(Blur * 1000), Shadow.Left, Shadow.Top);
    for (int Row = 0; Row < Shadow.Height; Row++)
    {
        for (int Column = 0; Column < Shadow.Width; Column++)
        {
            double Cover = BoxCoverage(Shadow.Left + Column - X, Shadow.Top + Row - Y - Offset, Width, Height, Corner);

            for (int k = 0; Cover != 0.0 && k < (int)Kernel.size(); k++)
            {
                const int To = Column + k - Centre;

                if (To >= 0 && To < Shadow.Width)
                    Rows[(size_t)Row * Shadow.Width + To] += Cover * Kernel[k];
            }
        }
    }
    for (int Row = 0; Row < Shadow.Height; Row++)
    {
        for (int Column = 0; Column < Shadow.Width; Column++)
        {
            const int Level = Shadow.Levels[(size_t)Row * Shadow.Width + Column];
            double Sum = 0.0;

            for (int k = 0; k < (int)Kernel.size(); k++)
            {
                const int From = Row + k - Centre;

                if (From >= 0 && From < Shadow.Height)
                    Sum += Rows[(size_t)From * Shadow.Width + Column] * Kernel[k];
            }
            /* A sum halfway between two levels can round either way, so one level of difference is right */
            if (abs(Level - (int)lround(std::min<double>(1.0, std::max<double>(0.0, Sum)) * 255.0)) > 1)
                Wrong++;
            if (Level)
                Used++;
        }
    }
    ok(Used != 0 && Wrong == 0, "Dpi %u blur %d/1000: %u of %u pixels differ from the blurred outline\n", Dpi,
       (int)(Blur * 1000), Wrong, (UINT)Shadow.Levels.size());
}

START_TEST(SettingsShadow)
{
    static const UINT Dpis[] = { 96, 120, 144, 168, 192, 216, 240, 288, 384 };
    static const float Edges[] = { 0.0f, 1.0f, 2.0f, 3.0f, 3.5f, 3.999f, 4.0f, 4.001f, 4.5f, 5.0f };

    for (UINT i = 0; i < _countof(Dpis); i++)
    {
        const float Scale = Dpis[i] / 96.0f;

        CheckShadow(Dpis[i], 194.0f * Scale, 32.0f * Scale, 4.0f * Scale, Scale, 2.0f * Scale);
        CheckShadow(Dpis[i], 194.0f * Scale, 32.0f * Scale, 4.0f * Scale, 0.0f, Scale);
        CheckShadow(Dpis[i], 40.0f * Scale, 20.0f * Scale, 10.0f * Scale, Scale, 3.0f * Scale);
        CheckShadow(Dpis[i], 60.0f * Scale, 40.0f * Scale, 8.0f * Scale, 4.0f * Scale, 12.0f * Scale);
    }
    CheckShadow(96, 60.0f, 40.0f, 8.0f, 18.0f, 48.0f);
    CheckShadow(216, 135.0f, 90.0f, 18.0f, 40.5f, 108.0f);
    for (UINT i = 0; i < _countof(Edges); i++)
        CheckShadow(96, 60.25f, 33.5f, 4.0f, 1.5f, Edges[i]);
}
