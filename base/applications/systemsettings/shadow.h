/*
 * PROJECT:     LiberNT Settings
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shadow of a rounded box
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <vector>

struct ShadowMask
{
    int Left, Top, Width, Height;
    std::vector<BYTE> Levels;
};

/* Widths of the three boxes that make up the Gaussian of a blur of 4 px or more */
static void
ShadowBoxes(double blur, int (&boxes)[3])
{
    int width = std::max<int>(1, (int)floor(blur / 2.0 * 3.0 * sqrt(2.0 * acos(-1.0)) / 4.0 + 0.5));

    boxes[0] = boxes[1] = width;
    boxes[2] = width + (width % 2 ? 0 : 1);
}

/* Blurs a line with the three boxes, centred; what lies outside the line is empty */
static void
BlurLine(std::vector<double> &line, std::vector<double> &work, const int (&boxes)[3])
{
    size_t length = line.size(), spread = (size_t)boxes[0] + boxes[1] + boxes[2] - 3;

    line.resize(length + spread, 0.0);
    work.resize(length + spread);
    for (int box : boxes)
    {
        double sum = 0.0;

        for (size_t i = 0; i < line.size(); i++)
        {
            sum += line[i];
            if (i >= (size_t)box)
                sum -= line[i - box];
            work[i] = sum / box;
        }
        line.swap(work);
    }
    line.erase(line.begin(), line.begin() + spread / 2);
    line.resize(length);
}

/* Edge kernel of a blur under 4 px */
static std::vector<double>
ShadowKernel(double blur)
{
    /* Edge profiles of a rounded box's shadow under 4 px of blur, measured in Chrome */
    static const double Small[4][3] = { { 0, 0, 0 }, { 25, 0, 0 }, { 67, 13, 0 }, { 90, 35, 9 } };
    std::vector<double> kernel(7, 0.0);
    int low = (int)floor(blur), high = std::min<int>(low + 1, 3);
    double part = blur - low, taps[3];

    /* FIXME: blurs between the measured whole pixels interpolate their kernels */
    for (int i = 0; i < 3; i++)
    {
        double a = (Small[low][i] - (i < 2 ? Small[low][i + 1] : 0.0)) / 255.0;
        double b = (Small[high][i] - (i < 2 ? Small[high][i + 1] : 0.0)) / 255.0;

        taps[i] = a + (b - a) * part;
    }
    kernel[3] = 1.0 - 2.0 * (taps[0] + taps[1] + taps[2]);
    for (int i = 0; i < 3; i++)
        kernel[2 - i] = kernel[4 + i] = taps[i];
    return kernel;
}

static void
BlurLine(std::vector<double> &line, std::vector<double> &work, const std::vector<double> &kernel)
{
    int length = (int)line.size(), centre = (int)kernel.size() / 2;

    work.resize(length);
    for (int x = 0; x < length; x++)
    {
        double sum = 0.0;

        for (int k = 0; k < (int)kernel.size(); k++)
        {
            int from = x + k - centre;

            if (from >= 0 && from < length)
                sum += line[from] * kernel[k];
        }
        work[x] = sum;
    }
    line.swap(work);
}

static double
BoxCoverage(double x, double y, double width, double height, double radius)
{
    double coverX = std::max<double>(0.0, std::min<double>(x + 1.0, width) - std::max<double>(x, 0.0));
    double coverY = std::max<double>(0.0, std::min<double>(y + 1.0, height) - std::max<double>(y, 0.0));
    int hits = 0;

    if (coverX <= 0.0 || coverY <= 0.0)
        return 0.0;
    if ((x + 1.0 > radius && x < width - radius) || (y + 1.0 > radius && y < height - radius))
        return coverX * coverY;
    for (int sy = 0; sy < 8; sy++)
    {
        for (int sx = 0; sx < 8; sx++)
        {
            double px = x + (sx + 0.5) / 8.0, py = y + (sy + 0.5) / 8.0;
            double cx = std::min<double>(std::max<double>(px, radius), width - radius);
            double cy = std::min<double>(std::max<double>(py, radius), height - radius);

            hits += px >= 0.0 && py >= 0.0 && px <= width && py <= height &&
                    (px - cx) * (px - cx) + (py - cy) * (py - cy) <= radius * radius;
        }
    }
    return hits / 64.0;
}

static ShadowMask
MakeShadow(float x, float y, float boxWidth, float boxHeight, float radius, float offset, float blur)
{
    bool wide = blur >= 4.0f;
    int boxes[3] = { 1, 1, 1 };
    std::vector<double> kernel, line, work;
    ShadowMask shadow;

    if (wide)
        ShadowBoxes(blur, boxes);
    else
        kernel = ShadowKernel(blur);

    int reach = (wide ? boxes[0] + boxes[1] + boxes[2] - 2 : (int)kernel.size()) / 2 + 1;
    double corner = std::min<double>((double)radius, std::min<double>(boxWidth, boxHeight) / 2.0);

    shadow.Left = (int)floor(x) - reach;
    shadow.Top = (int)floor(y + offset) - reach;
    shadow.Width = (int)ceil(x + boxWidth) + reach - shadow.Left;
    shadow.Height = (int)ceil(y + boxHeight + offset) + reach - shadow.Top;
    shadow.Levels.resize((size_t)shadow.Width * shadow.Height);

    std::vector<double> mask(shadow.Levels.size());

    for (int row = 0; row < shadow.Height; row++)
    {
        line.resize(shadow.Width);
        for (int column = 0; column < shadow.Width; column++)
            line[column] = BoxCoverage(shadow.Left + column - x, shadow.Top + row - y - offset, boxWidth, boxHeight, corner);
        if (wide)
            BlurLine(line, work, boxes);
        else
            BlurLine(line, work, kernel);
        std::copy(line.begin(), line.end(), mask.begin() + (size_t)row * shadow.Width);
    }
    for (int column = 0; column < shadow.Width; column++)
    {
        line.resize(shadow.Height);
        for (int row = 0; row < shadow.Height; row++)
            line[row] = mask[(size_t)row * shadow.Width + column];
        if (wide)
            BlurLine(line, work, boxes);
        else
            BlurLine(line, work, kernel);
        for (int row = 0; row < shadow.Height; row++)
            shadow.Levels[(size_t)row * shadow.Width + column] =
                (BYTE)lround(std::min<double>(1.0, std::max<double>(0.0, line[row])) * 255.0);
    }
    return shadow;
}
