/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The curve between a volume control's position and its level
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <math.h>

#define VOLUME_STEPS 51

/* The amplitude to the power 1 / 1.75 is a straight line over the position; this meets the levels measured on Windows 11 */
static inline double volume_floor(float min_db, float max_db)
{
    return pow(10.0, ((double)min_db - max_db) / 35.0);
}

static inline float volume_level_from_position(float position, float min_db, float max_db)
{
    double floor = volume_floor(min_db, max_db);
    float level;

    if (position <= 0.0f)
        return min_db;
    if (position >= 1.0f)
        return max_db;
    level = (float)(max_db + 35.0 * log10(floor + (1.0 - floor) * position));
    return level < min_db ? min_db : level > max_db ? max_db : level;
}

static inline float volume_position_from_level(float level, float min_db, float max_db)
{
    double floor = volume_floor(min_db, max_db);

    if (level <= min_db)
        return 0.0f;
    if (level >= max_db)
        return 1.0f;
    return (float)((pow(10.0, ((double)level - max_db) / 35.0) - floor) / (1.0 - floor));
}

/* Windows 11 gives step 12 for position 0.25: halfway goes down */
static inline unsigned int volume_step_from_position(float position)
{
    return (unsigned int)ceil((double)position * (VOLUME_STEPS - 1) - 0.5 - 1e-4);
}
