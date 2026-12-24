/*
 * PROJECT:     LiberNT build tools
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Synthesizes the General MIDI instruments of the software synthesizer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PI 3.14159265358979323846
#define RATE 22050
#define SAMPLE_GAP 46
#define MAX_PARTIALS 48
#define ARRAYSIZE(a) (sizeof(a) / sizeof((a)[0]))

enum
{
    GEN_FILTER = 8, GEN_VIBRATO_PITCH = 6, GEN_MOD_ENV_FILTER = 11, GEN_CHORUS = 15, GEN_REVERB = 16,
    GEN_PAN = 17, GEN_VIBRATO_DELAY = 23, GEN_VIBRATO_RATE = 24, GEN_MOD_DECAY = 28, GEN_MOD_SUSTAIN = 29,
    GEN_ATTACK = 34, GEN_DECAY = 36, GEN_SUSTAIN = 37, GEN_RELEASE = 38, GEN_INSTRUMENT = 41, GEN_KEY_RANGE = 43,
    GEN_ATTENUATION = 48, GEN_SAMPLE = 53, GEN_SAMPLE_MODES = 54, GEN_SCALE_TUNING = 56, GEN_EXCLUSIVE_CLASS = 57,
};

typedef enum { HARMONIC, ODD, ORGAN, BELL, BAR, PIPE } SERIES;

typedef struct
{
    SERIES Series;
    float Slope;        /* the partial n has the level n^-Slope */
    float Brightness;   /* partials above this frequency in Hz fade */
    float Damping;      /* extra decay of each partial, per second and partial */
    float Pluck;        /* position of the pluck or strike, 0 for none */
    float Formant;      /* center of a resonance in Hz, 0 for none */
    float Noise;        /* level of the noise in the attack */
    float Breath;       /* level of the noise that stays */
    float Detune;       /* spread of the players in cents, 0 for a single one */
    float Length;       /* seconds before the loop */
} TONE;

typedef struct
{
    const char *Name;
    uint8_t Tone;
    float Attack, Decay, Sustain, Release; /* seconds, and decibels below the peak for the sustain */
    int Vibrato;                           /* cents */
    int Level;                             /* attenuation in decibels */
} PROGRAM;

enum
{
    T_PIANO, T_EPIANO, T_CLAV, T_CELESTA, T_BELL, T_MARIMBA, T_XYLO, T_DRAWBAR, T_ROCKORGAN, T_CHURCH, T_REED,
    T_NYLON, T_STEEL, T_JAZZ, T_MUTED, T_DRIVE, T_ABASS, T_EBASS, T_SLAP, T_SYNBASS, T_VIOLIN, T_CELLO, T_STRINGS,
    T_CHOIR, T_TRUMPET, T_TROMBONE, T_HORN, T_BRASS, T_SAX, T_OBOE, T_CLARINET, T_FLUTE, T_PAN, T_SQUARE, T_SAW,
    T_PAD, T_GLASS, T_SITAR, T_KOTO, T_PIPES, T_DRUM, T_NOISE, T_COUNT
};

static const TONE Tones[T_COUNT] =
{
    [T_PIANO]     = { HARMONIC, 1.1f, 3200, 0.55f, 0.12f, 0, 0.05f, 0, 1.2f, 0.55f },
    [T_EPIANO]    = { ODD, 2.0f, 2600, 0.9f, 0, 2100, 0.02f, 0, 0, 0.45f },
    [T_CLAV]      = { HARMONIC, 0.7f, 4200, 0.3f, 0.09f, 1500, 0.03f, 0, 0, 0.3f },
    [T_CELESTA]   = { BELL, 1.6f, 6000, 1.5f, 0, 0, 0.02f, 0, 0, 0.35f },
    [T_BELL]      = { BELL, 0.9f, 7000, 0.7f, 0, 0, 0.02f, 0, 0, 0.6f },
    [T_MARIMBA]   = { BAR, 1.8f, 3000, 6.0f, 0, 0, 0.05f, 0, 0, 0.25f },
    [T_XYLO]      = { BAR, 0.9f, 6000, 5.0f, 0, 0, 0.08f, 0, 0, 0.2f },
    [T_DRAWBAR]   = { ORGAN, 0.9f, 5000, 0, 0, 0, 0.02f, 0, 0, 0.05f },
    [T_ROCKORGAN] = { ORGAN, 0.5f, 6500, 0, 0, 0, 0.05f, 0, 6, 0.05f },
    [T_CHURCH]    = { PIPE, 0.8f, 6000, 0, 0, 0, 0.03f, 0.006f, 5, 0.1f },
    [T_REED]      = { HARMONIC, 0.8f, 3500, 0, 0, 900, 0.01f, 0.004f, 4, 0.08f },
    [T_NYLON]     = { HARMONIC, 1.5f, 2200, 1.3f, 0.2f, 220, 0.06f, 0, 0, 0.4f },
    [T_STEEL]     = { HARMONIC, 1.0f, 4500, 0.8f, 0.14f, 0, 0.07f, 0, 1.5f, 0.45f },
    [T_JAZZ]      = { HARMONIC, 1.7f, 1800, 0.8f, 0.25f, 0, 0.03f, 0, 0, 0.4f },
    [T_MUTED]     = { HARMONIC, 1.3f, 1800, 4.0f, 0.1f, 0, 0.08f, 0, 0, 0.2f },
    [T_DRIVE]     = { HARMONIC, 0.55f, 3800, 0, 0.13f, 1100, 0.05f, 0.004f, 3, 0.15f },
    [T_ABASS]     = { HARMONIC, 1.7f, 900, 1.5f, 0.18f, 0, 0.09f, 0, 0, 0.4f },
    [T_EBASS]     = { HARMONIC, 1.4f, 1400, 0.9f, 0.16f, 0, 0.05f, 0, 0, 0.4f },
    [T_SLAP]      = { HARMONIC, 0.8f, 3000, 1.2f, 0.08f, 0, 0.16f, 0, 0, 0.35f },
    [T_SYNBASS]   = { HARMONIC, 0.95f, 2000, 0.5f, 0, 0, 0, 0, 3, 0.25f },
    [T_VIOLIN]    = { HARMONIC, 0.95f, 4200, 0, 0, 2600, 0.03f, 0.01f, 0, 0.12f },
    [T_CELLO]     = { HARMONIC, 1.05f, 2600, 0, 0, 700, 0.03f, 0.01f, 0, 0.12f },
    [T_STRINGS]   = { HARMONIC, 1.0f, 3400, 0, 0, 1800, 0.01f, 0.012f, 14, 0.1f },
    [T_CHOIR]     = { HARMONIC, 1.3f, 2600, 0, 0, 750, 0, 0.02f, 13, 0.1f },
    [T_TRUMPET]   = { HARMONIC, 0.55f, 3600, 0, 0, 1300, 0.02f, 0.003f, 0, 0.1f },
    [T_TROMBONE]  = { HARMONIC, 0.7f, 2200, 0, 0, 550, 0.02f, 0.003f, 0, 0.1f },
    [T_HORN]      = { HARMONIC, 1.3f, 1300, 0, 0, 400, 0.01f, 0.003f, 0, 0.1f },
    [T_BRASS]     = { HARMONIC, 0.7f, 3200, 0, 0, 1000, 0.02f, 0.004f, 9, 0.1f },
    [T_SAX]       = { HARMONIC, 0.8f, 3000, 0, 0, 800, 0.03f, 0.012f, 0, 0.1f },
    [T_OBOE]      = { HARMONIC, 0.5f, 3200, 0, 0, 1200, 0.01f, 0.004f, 0, 0.1f },
    [T_CLARINET]  = { ODD, 0.9f, 2800, 0, 0, 0, 0.01f, 0.005f, 0, 0.1f },
    [T_FLUTE]     = { HARMONIC, 2.3f, 3000, 0, 0, 0, 0.05f, 0.025f, 0, 0.12f },
    [T_PAN]       = { ODD, 2.4f, 2500, 0, 0, 0, 0.14f, 0.06f, 0, 0.12f },
    [T_SQUARE]    = { ODD, 1.0f, 6000, 0, 0, 0, 0, 0, 0, 0.02f },
    [T_SAW]       = { HARMONIC, 1.0f, 6000, 0, 0, 0, 0, 0, 5, 0.02f },
    [T_PAD]       = { HARMONIC, 1.6f, 2400, 0, 0, 0, 0, 0.004f, 16, 0.05f },
    [T_GLASS]     = { BELL, 1.3f, 6000, 0, 0, 0, 0, 0.006f, 9, 0.1f },
    [T_SITAR]     = { HARMONIC, 0.6f, 4500, 0.5f, 0.07f, 2300, 0.05f, 0, 5, 0.5f },
    [T_KOTO]      = { HARMONIC, 1.0f, 4000, 1.4f, 0.1f, 0, 0.06f, 0, 0, 0.4f },
    [T_PIPES]     = { HARMONIC, 0.45f, 3600, 0, 0, 1000, 0, 0.004f, 5, 0.05f },
    [T_DRUM]      = { BAR, 1.2f, 1500, 9.0f, 0, 0, 0.25f, 0, 0, 0.3f },
    [T_NOISE]     = { HARMONIC, 3.0f, 200, 0, 0, 0, 0.5f, 0.5f, 0, 0.05f },
};

static const PROGRAM Programs[128] =
{
    { "Grand Piano", T_PIANO, 0.001f, 9, 100, 0.35f, 0, 0 }, { "Bright Piano", T_PIANO, 0.001f, 8, 100, 0.3f, 0, 0 },
    { "Electric Grand", T_PIANO, 0.001f, 7, 100, 0.35f, 0, 1 }, { "Honky-tonk", T_PIANO, 0.001f, 6, 100, 0.3f, 0, 1 },
    { "Electric Piano 1", T_EPIANO, 0.001f, 7, 100, 0.3f, 0, 0 }, { "Electric Piano 2", T_EPIANO, 0.001f, 6, 100, 0.3f, 0, 0 },
    { "Harpsichord", T_CLAV, 0.001f, 4, 100, 0.15f, 0, 3 }, { "Clavinet", T_CLAV, 0.001f, 3, 100, 0.1f, 0, 3 },
    { "Celesta", T_CELESTA, 0.001f, 3, 100, 0.6f, 0, 2 }, { "Glockenspiel", T_BELL, 0.001f, 2.5f, 100, 0.8f, 0, 4 },
    { "Music Box", T_CELESTA, 0.001f, 3, 100, 1, 0, 2 }, { "Vibraphone", T_CELESTA, 0.002f, 6, 100, 1, 6, 1 },
    { "Marimba", T_MARIMBA, 0.001f, 1.2f, 100, 0.3f, 0, 0 }, { "Xylophone", T_XYLO, 0.001f, 0.7f, 100, 0.2f, 0, 1 },
    { "Tubular Bells", T_BELL, 0.001f, 7, 100, 2, 0, 3 }, { "Dulcimer", T_STEEL, 0.001f, 3, 100, 0.5f, 0, 1 },
    { "Drawbar Organ", T_DRAWBAR, 0.005f, 1, 0, 0.06f, 0, 5 }, { "Percussive Organ", T_DRAWBAR, 0.002f, 0.4f, 5, 0.06f, 0, 4 },
    { "Rock Organ", T_ROCKORGAN, 0.004f, 1, 0, 0.06f, 8, 6 }, { "Church Organ", T_CHURCH, 0.04f, 1, 0, 0.35f, 0, 5 },
    { "Reed Organ", T_REED, 0.05f, 1, 0, 0.12f, 0, 5 }, { "Accordion", T_REED, 0.03f, 1, 0, 0.1f, 5, 5 },
    { "Harmonica", T_REED, 0.03f, 1, 0, 0.1f, 9, 5 }, { "Tango Accordion", T_REED, 0.03f, 1, 0, 0.1f, 4, 5 },
    { "Nylon Guitar", T_NYLON, 0.001f, 4, 100, 0.2f, 0, 0 }, { "Steel Guitar", T_STEEL, 0.001f, 5, 100, 0.2f, 0, 1 },
    { "Jazz Guitar", T_JAZZ, 0.001f, 4.5f, 100, 0.2f, 0, 0 }, { "Clean Guitar", T_STEEL, 0.001f, 5.5f, 100, 0.2f, 0, 1 },
    { "Muted Guitar", T_MUTED, 0.001f, 0.6f, 100, 0.1f, 0, 1 }, { "Overdriven Guitar", T_DRIVE, 0.002f, 9, 12, 0.15f, 5, 6 },
    { "Distortion Guitar", T_DRIVE, 0.002f, 12, 8, 0.15f, 5, 6 }, { "Guitar Harmonics", T_CELESTA, 0.001f, 3, 100, 0.4f, 0, 4 },
    { "Acoustic Bass", T_ABASS, 0.001f, 3, 100, 0.15f, 0, 0 }, { "Finger Bass", T_EBASS, 0.001f, 4.5f, 100, 0.12f, 0, 0 },
    { "Pick Bass", T_EBASS, 0.001f, 4, 100, 0.12f, 0, 0 }, { "Fretless Bass", T_EBASS, 0.01f, 5, 100, 0.15f, 5, 0 },
    { "Slap Bass 1", T_SLAP, 0.001f, 3, 100, 0.1f, 0, 0 }, { "Slap Bass 2", T_SLAP, 0.001f, 2.5f, 100, 0.1f, 0, 0 },
    { "Synth Bass 1", T_SYNBASS, 0.001f, 2.5f, 20, 0.1f, 0, 0 }, { "Synth Bass 2", T_SYNBASS, 0.001f, 3, 14, 0.1f, 0, 0 },
    { "Violin", T_VIOLIN, 0.06f, 1, 0, 0.15f, 14, 3 }, { "Viola", T_VIOLIN, 0.07f, 1, 0, 0.15f, 13, 3 },
    { "Cello", T_CELLO, 0.07f, 1, 0, 0.18f, 12, 2 }, { "Contrabass", T_CELLO, 0.08f, 1, 0, 0.18f, 8, 1 },
    { "Tremolo Strings", T_STRINGS, 0.08f, 1, 0, 0.25f, 18, 3 }, { "Pizzicato Strings", T_NYLON, 0.001f, 0.5f, 100, 0.15f, 0, 1 },
    { "Harp", T_NYLON, 0.001f, 4, 100, 0.8f, 0, 1 }, { "Timpani", T_DRUM, 0.001f, 2, 100, 0.6f, 0, 0 },
    { "Strings 1", T_STRINGS, 0.12f, 1, 0, 0.35f, 5, 3 }, { "Strings 2", T_STRINGS, 0.25f, 1, 0, 0.5f, 5, 3 },
    { "Synth Strings 1", T_STRINGS, 0.12f, 1, 0, 0.5f, 0, 4 }, { "Synth Strings 2", T_PAD, 0.25f, 1, 0, 0.6f, 0, 2 },
    { "Choir Aahs", T_CHOIR, 0.12f, 1, 0, 0.35f, 9, 2 }, { "Voice Oohs", T_CHOIR, 0.1f, 1, 0, 0.3f, 9, 3 },
    { "Synth Voice", T_CHOIR, 0.08f, 1, 0, 0.3f, 4, 3 }, { "Orchestra Hit", T_BRASS, 0.001f, 0.6f, 100, 0.3f, 0, 0 },
    { "Trumpet", T_TRUMPET, 0.025f, 0.5f, 2, 0.1f, 6, 4 }, { "Trombone", T_TROMBONE, 0.035f, 0.5f, 2, 0.12f, 5, 3 },
    { "Tuba", T_HORN, 0.04f, 0.5f, 2, 0.12f, 0, 0 }, { "Muted Trumpet", T_OBOE, 0.025f, 0.5f, 2, 0.1f, 6, 5 },
    { "French Horn", T_HORN, 0.05f, 0.5f, 2, 0.18f, 3, 1 }, { "Brass Section", T_BRASS, 0.03f, 0.5f, 2, 0.15f, 3, 3 },
    { "Synth Brass 1", T_SAW, 0.02f, 0.6f, 5, 0.2f, 0, 5 }, { "Synth Brass 2", T_BRASS, 0.05f, 0.6f, 4, 0.25f, 0, 3 },
    { "Soprano Sax", T_SAX, 0.03f, 1, 0, 0.1f, 10, 4 }, { "Alto Sax", T_SAX, 0.03f, 1, 0, 0.1f, 10, 3 },
    { "Tenor Sax", T_SAX, 0.03f, 1, 0, 0.1f, 10, 3 }, { "Baritone Sax", T_SAX, 0.03f, 1, 0, 0.1f, 8, 2 },
    { "Oboe", T_OBOE, 0.03f, 1, 0, 0.08f, 9, 5 }, { "English Horn", T_OBOE, 0.04f, 1, 0, 0.1f, 9, 5 },
    { "Bassoon", T_OBOE, 0.04f, 1, 0, 0.1f, 6, 4 }, { "Clarinet", T_CLARINET, 0.03f, 1, 0, 0.08f, 3, 3 },
    { "Piccolo", T_FLUTE, 0.03f, 1, 0, 0.08f, 10, 2 }, { "Flute", T_FLUTE, 0.04f, 1, 0, 0.1f, 12, 1 },
    { "Recorder", T_FLUTE, 0.03f, 1, 0, 0.08f, 5, 1 }, { "Pan Flute", T_PAN, 0.04f, 1, 0, 0.12f, 7, 1 },
    { "Blown Bottle", T_PAN, 0.05f, 1, 0, 0.15f, 0, 1 }, { "Shakuhachi", T_PAN, 0.05f, 1, 0, 0.15f, 15, 1 },
    { "Whistle", T_FLUTE, 0.03f, 1, 0, 0.08f, 13, 2 }, { "Ocarina", T_FLUTE, 0.03f, 1, 0, 0.08f, 9, 1 },
    { "Square Lead", T_SQUARE, 0.003f, 1, 0, 0.08f, 5, 6 }, { "Saw Lead", T_SAW, 0.003f, 1, 0, 0.08f, 5, 6 },
    { "Calliope Lead", T_PAN, 0.02f, 1, 0, 0.12f, 5, 1 }, { "Chiff Lead", T_CLARINET, 0.005f, 0.5f, 4, 0.1f, 5, 2 },
    { "Charang Lead", T_DRIVE, 0.003f, 6, 8, 0.12f, 6, 6 }, { "Voice Lead", T_CHOIR, 0.05f, 1, 0, 0.2f, 8, 2 },
    { "Fifths Lead", T_SAW, 0.005f, 1, 0, 0.1f, 4, 6 }, { "Bass and Lead", T_SAW, 0.002f, 2, 6, 0.1f, 0, 5 },
    { "New Age Pad", T_GLASS, 0.08f, 6, 10, 1, 0, 3 }, { "Warm Pad", T_PAD, 0.3f, 1, 0, 0.8f, 0, 1 },
    { "Polysynth Pad", T_SAW, 0.05f, 2, 4, 0.6f, 0, 6 }, { "Choir Pad", T_CHOIR, 0.35f, 1, 0, 0.9f, 4, 2 },
    { "Bowed Pad", T_GLASS, 0.5f, 1, 0, 1, 0, 3 }, { "Metallic Pad", T_BELL, 0.2f, 6, 8, 1, 0, 5 },
    { "Halo Pad", T_CHOIR, 0.5f, 1, 0, 1.2f, 0, 3 }, { "Sweep Pad", T_PAD, 0.8f, 1, 0, 1.2f, 0, 1 },
    { "Rain", T_CELESTA, 0.01f, 3, 100, 1, 0, 3 }, { "Soundtrack", T_PAD, 0.4f, 1, 0, 1, 0, 1 },
    { "Crystal", T_BELL, 0.002f, 3, 100, 1, 0, 4 }, { "Atmosphere", T_NYLON, 0.002f, 4, 100, 0.9f, 0, 1 },
    { "Brightness", T_SAW, 0.02f, 4, 10, 0.9f, 0, 6 }, { "Goblins", T_PAD, 0.5f, 1, 0, 1.2f, 20, 1 },
    { "Echoes", T_GLASS, 0.05f, 4, 12, 1.2f, 0, 3 }, { "Sci-fi", T_BELL, 0.05f, 4, 15, 1, 12, 5 },
    { "Sitar", T_SITAR, 0.001f, 4, 100, 0.3f, 0, 4 }, { "Banjo", T_KOTO, 0.001f, 1.6f, 100, 0.15f, 0, 1 },
    { "Shamisen", T_KOTO, 0.001f, 1.8f, 100, 0.15f, 0, 1 }, { "Koto", T_KOTO, 0.001f, 3.5f, 100, 0.4f, 0, 1 },
    { "Kalimba", T_MARIMBA, 0.001f, 1.6f, 100, 0.3f, 0, 0 }, { "Bagpipe", T_PIPES, 0.03f, 1, 0, 0.08f, 0, 6 },
    { "Fiddle", T_VIOLIN, 0.04f, 1, 0, 0.12f, 14, 3 }, { "Shanai", T_OBOE, 0.03f, 1, 0, 0.1f, 12, 5 },
    { "Tinkle Bell", T_BELL, 0.001f, 1.5f, 100, 0.7f, 0, 4 }, { "Agogo", T_BELL, 0.001f, 0.6f, 100, 0.3f, 0, 3 },
    { "Steel Drums", T_CELESTA, 0.002f, 2, 100, 0.4f, 0, 1 }, { "Woodblock", T_XYLO, 0.001f, 0.25f, 100, 0.1f, 0, 0 },
    { "Taiko Drum", T_DRUM, 0.001f, 1.2f, 100, 0.4f, 0, 0 }, { "Melodic Tom", T_DRUM, 0.001f, 0.8f, 100, 0.3f, 0, 0 },
    { "Synth Drum", T_DRUM, 0.001f, 0.7f, 100, 0.3f, 0, 0 }, { "Reverse Cymbal", T_NOISE, 1.2f, 0.2f, 100, 0.1f, 0, 6 },
    { "Fret Noise", T_NOISE, 0.005f, 0.2f, 100, 0.05f, 0, 9 }, { "Breath Noise", T_NOISE, 0.05f, 0.5f, 100, 0.1f, 0, 9 },
    { "Seashore", T_NOISE, 1.5f, 3, 6, 1.5f, 0, 6 }, { "Bird Tweet", T_FLUTE, 0.01f, 0.3f, 100, 0.1f, 80, 3 },
    { "Telephone", T_SQUARE, 0.001f, 1, 0, 0.05f, 60, 8 }, { "Helicopter", T_NOISE, 0.1f, 1, 0, 0.3f, 0, 5 },
    { "Applause", T_NOISE, 0.4f, 1, 0, 0.6f, 0, 6 }, { "Gunshot", T_NOISE, 0.001f, 0.6f, 100, 0.4f, 0, 0 },
};

typedef struct
{
    uint8_t First, Last, Exclusive;
    int8_t Pan;
    float Length, Start, End, Sweep, ToneDecay, Tone, Metal, MetalDecay, Noise, NoiseDecay, NoiseLow, NoiseHigh;
} DRUM;

static const DRUM Drums[] =
{
    { 27, 27, 0, 0, 0.15f, 2600, 1900, 0.02f, 0.03f, 1, 0, 1, 0.1f, 0.02f, 1000, 6000 },
    { 28, 30, 0, 0, 0.2f, 500, 300, 0.02f, 0.03f, 0.5f, 0, 1, 0.8f, 0.05f, 800, 5000 },
    { 31, 31, 0, 0, 0.1f, 1800, 1700, 0.02f, 0.015f, 1, 0, 1, 0.3f, 0.01f, 1500, 6000 },
    { 32, 34, 0, 0, 0.1f, 2300, 2300, 0.02f, 0.02f, 1, 0.3f, 0.03f, 0, 1, 1000, 6000 },
    { 35, 35, 0, 0, 0.5f, 110, 45, 0.04f, 0.16f, 1, 0, 1, 0.12f, 0.012f, 200, 3000 },
    { 36, 36, 0, 0, 0.45f, 150, 52, 0.03f, 0.13f, 1, 0, 1, 0.18f, 0.01f, 500, 5000 },
    { 37, 37, 0, 0, 0.12f, 1700, 1500, 0.01f, 0.02f, 0.9f, 0, 1, 0.4f, 0.012f, 1500, 7000 },
    { 38, 38, 0, 0, 0.35f, 240, 180, 0.03f, 0.07f, 0.6f, 0, 1, 0.7f, 0.09f, 700, 9000 },
    { 39, 39, 0, 0, 0.35f, 900, 900, 0.03f, 0.01f, 0.05f, 0, 1, 1, 0.07f, 800, 4000 },
    { 40, 40, 0, 0, 0.3f, 300, 210, 0.02f, 0.05f, 0.5f, 0, 1, 0.8f, 0.075f, 1200, 10000 },
    { 41, 41, 0, -25, 0.7f, 130, 80, 0.08f, 0.22f, 1, 0, 1, 0.15f, 0.03f, 200, 2500 },
    { 42, 42, 1, 15, 0.12f, 0, 0, 1, 1, 0, 0.5f, 0.025f, 0.6f, 0.025f, 6000, 11000 },
    { 43, 43, 0, -15, 0.65f, 155, 95, 0.08f, 0.2f, 1, 0, 1, 0.15f, 0.03f, 200, 2500 },
    { 44, 44, 1, 15, 0.16f, 0, 0, 1, 1, 0, 0.5f, 0.035f, 0.5f, 0.035f, 5000, 11000 },
    { 45, 45, 0, -5, 0.6f, 185, 115, 0.07f, 0.18f, 1, 0, 1, 0.15f, 0.03f, 200, 3000 },
    { 46, 46, 1, 15, 0.8f, 0, 0, 1, 1, 0, 0.5f, 0.22f, 0.6f, 0.2f, 6000, 11000 },
    { 47, 47, 0, 5, 0.55f, 215, 140, 0.07f, 0.17f, 1, 0, 1, 0.15f, 0.03f, 200, 3000 },
    { 48, 48, 0, 15, 0.5f, 255, 170, 0.06f, 0.15f, 1, 0, 1, 0.15f, 0.03f, 200, 3000 },
    { 49, 49, 0, 20, 1.6f, 0, 0, 1, 1, 0, 0.45f, 0.5f, 0.8f, 0.42f, 3000, 11000 },
    { 50, 50, 0, 25, 0.45f, 300, 205, 0.06f, 0.14f, 1, 0, 1, 0.15f, 0.03f, 200, 3000 },
    { 51, 51, 0, -20, 1.2f, 0, 0, 1, 1, 0, 0.8f, 0.35f, 0.25f, 0.2f, 5000, 11000 },
    { 52, 52, 0, -20, 1.3f, 0, 0, 1, 1, 0, 0.7f, 0.35f, 0.8f, 0.3f, 1500, 9000 },
    { 53, 53, 0, -20, 1.2f, 1050, 1050, 1, 0.3f, 0.6f, 0.6f, 0.35f, 0.05f, 0.1f, 5000, 11000 },
    { 54, 54, 0, 10, 0.3f, 0, 0, 1, 1, 0, 0.7f, 0.06f, 0.7f, 0.06f, 5000, 11000 },
    { 55, 55, 0, 15, 0.9f, 0, 0, 1, 1, 0, 0.45f, 0.25f, 0.8f, 0.2f, 4000, 11000 },
    { 56, 56, 0, 10, 0.35f, 560, 560, 1, 0.08f, 0.9f, 0.35f, 0.06f, 0, 1, 500, 5000 },
    { 57, 57, 0, -20, 1.5f, 0, 0, 1, 1, 0, 0.5f, 0.45f, 0.8f, 0.38f, 3500, 11000 },
    { 58, 58, 0, 15, 0.7f, 70, 70, 1, 0.2f, 0.3f, 0.6f, 0.2f, 0.5f, 0.15f, 1000, 5000 },
    { 59, 59, 0, -20, 1.1f, 0, 0, 1, 1, 0, 0.75f, 0.3f, 0.35f, 0.2f, 5000, 11000 },
    { 60, 60, 0, 25, 0.25f, 460, 400, 0.02f, 0.06f, 1, 0, 1, 0.12f, 0.01f, 500, 4000 },
    { 61, 61, 0, 25, 0.3f, 330, 280, 0.02f, 0.08f, 1, 0, 1, 0.12f, 0.01f, 500, 4000 },
    { 62, 62, 0, -25, 0.18f, 370, 340, 0.02f, 0.035f, 1, 0, 1, 0.2f, 0.01f, 500, 4000 },
    { 63, 63, 0, -25, 0.35f, 340, 290, 0.02f, 0.1f, 1, 0, 1, 0.1f, 0.01f, 500, 4000 },
    { 64, 64, 0, -25, 0.4f, 230, 190, 0.02f, 0.12f, 1, 0, 1, 0.1f, 0.01f, 400, 3000 },
    { 65, 65, 0, 20, 0.35f, 480, 420, 0.03f, 0.1f, 1, 0.15f, 0.06f, 0.1f, 0.02f, 1000, 6000 },
    { 66, 66, 0, 20, 0.4f, 330, 290, 0.03f, 0.12f, 1, 0.15f, 0.06f, 0.1f, 0.02f, 1000, 6000 },
    { 67, 67, 0, -20, 0.35f, 1250, 1250, 1, 0.1f, 0.9f, 0.25f, 0.06f, 0, 1, 1000, 6000 },
    { 68, 68, 0, -20, 0.4f, 850, 850, 1, 0.1f, 0.9f, 0.25f, 0.06f, 0, 1, 1000, 6000 },
    { 69, 69, 0, -20, 0.15f, 0, 0, 1, 1, 0, 0, 1, 1, 0.035f, 4500, 10000 },
    { 70, 70, 0, 20, 0.1f, 0, 0, 1, 1, 0, 0, 1, 1, 0.02f, 5500, 11000 },
    { 71, 71, 2, 20, 0.25f, 2500, 2450, 1, 0.3f, 0.8f, 0, 1, 0.1f, 0.2f, 2000, 5000 },
    { 72, 72, 2, 20, 0.5f, 2450, 2350, 1, 0.4f, 0.8f, 0, 1, 0.1f, 0.3f, 2000, 5000 },
    { 73, 73, 3, -20, 0.12f, 0, 0, 1, 1, 0, 0, 1, 1, 0.04f, 2500, 7000 },
    { 74, 74, 3, -20, 0.4f, 0, 0, 1, 1, 0, 0, 1, 1, 0.16f, 2500, 7000 },
    { 75, 75, 0, 10, 0.12f, 2500, 2480, 0.01f, 0.025f, 1, 0, 1, 0.05f, 0.005f, 2000, 8000 },
    { 76, 76, 0, 15, 0.15f, 1100, 1050, 0.01f, 0.03f, 1, 0, 1, 0.1f, 0.006f, 1000, 6000 },
    { 77, 77, 0, 15, 0.18f, 750, 720, 0.01f, 0.035f, 1, 0, 1, 0.1f, 0.006f, 1000, 6000 },
    { 78, 78, 4, -15, 0.2f, 700, 850, 0.05f, 0.08f, 0.9f, 0, 1, 0.1f, 0.05f, 500, 3000 },
    { 79, 79, 4, -15, 0.4f, 600, 450, 0.1f, 0.15f, 0.9f, 0, 1, 0.1f, 0.1f, 500, 3000 },
    { 80, 80, 5, 20, 0.15f, 0, 0, 1, 1, 0, 1, 0.03f, 0, 1, 1000, 6000 },
    { 81, 81, 5, 20, 1.2f, 3600, 3600, 1, 0.4f, 0.4f, 0.7f, 0.4f, 0, 1, 1000, 6000 },
    { 82, 87, 0, 0, 0.15f, 0, 0, 1, 1, 0, 0, 1, 1, 0.04f, 4000, 10000 },
};

typedef struct { uint8_t *Data; size_t Size, Room; } BUFFER;
typedef struct { char Name[20]; uint32_t Start, End, LoopStart, LoopEnd; uint8_t Key; int8_t Correction; } SAMPLE;

static BUFFER Wave, Phdr, Pbag, Pgen, Inst, Ibag, Igen;
static SAMPLE Samples[512];
static unsigned int SampleCount;
static const uint8_t ZoneKeys[] = { 36, 52, 64, 76, 90 };
static uint32_t Seed = 0x4C4E5431;

static void
Append(BUFFER *Buffer, const void *Data, size_t Size)
{
    if (Buffer->Size + Size > Buffer->Room)
    {
        Buffer->Room = (Buffer->Size + Size) * 2;
        Buffer->Data = realloc(Buffer->Data, Buffer->Room);
        if (!Buffer->Data)
        {
            fprintf(stderr, "mkgmbank: out of memory\n");
            exit(1);
        }
    }
    memcpy(Buffer->Data + Buffer->Size, Data, Size);
    Buffer->Size += Size;
}

static void
Append16(BUFFER *Buffer, unsigned int Value)
{
    uint8_t Bytes[2] = { (uint8_t)Value, (uint8_t)(Value >> 8) };

    Append(Buffer, Bytes, sizeof(Bytes));
}

static void
Append32(BUFFER *Buffer, uint32_t Value)
{
    Append16(Buffer, Value & 0xFFFF);
    Append16(Buffer, Value >> 16);
}

static void
AppendName(BUFFER *Buffer, const char *Name)
{
    char Field[20] = "";

    snprintf(Field, sizeof(Field), "%.19s", Name);
    Append(Buffer, Field, sizeof(Field));
}

static void
Generator(BUFFER *Buffer, unsigned int Type, int Value)
{
    Append16(Buffer, Type);
    Append16(Buffer, (unsigned int)Value & 0xFFFF);
}

static int
Timecents(double Seconds)
{
    return (int)floor(1200 * log2(Seconds) + 0.5);
}

static double
Random(void)
{
    Seed = Seed * 1664525 + 1013904223;
    return (Seed >> 8) / 8388608.0 - 1;
}

/* Noise between two frequencies. It repeats after Length samples, so that a loop has no seam. */
static void
AddNoise(double *Out, unsigned int Length, double Low, double High, double Level)
{
    double LowState = 0, HighState = 0, LowFactor, HighFactor, Value, Sum = 0;
    double *Raw = malloc(Length * sizeof(*Raw)), *Shaped = calloc(Length, sizeof(*Shaped));
    unsigned int i;

    if (!Raw || !Shaped)
        exit(1);
    LowFactor = 1 - exp(-2 * PI * Low / RATE);
    HighFactor = High >= RATE / 2 ? 1 : 1 - exp(-2 * PI * High / RATE);
    for (i = 0; i < Length; i++)
        Raw[i] = Random();
    for (i = 0; i < 2 * Length; i++)
    {
        HighState += HighFactor * (Raw[i % Length] - HighState);
        LowState += LowFactor * (HighState - LowState);
        Value = HighState - LowState;
        Shaped[i % Length] = Value;
    }
    for (i = 0; i < Length; i++)
        Sum += Shaped[i] * Shaped[i];
    Sum = sqrt(Sum / Length);
    for (i = 0; i < Length; i++)
        Out[i] += Shaped[i] / (Sum + 1e-9) * Level;
    free(Raw);
    free(Shaped);
}

static unsigned int
StoreSample(const char *Name, const double *Data, unsigned int Length, unsigned int LoopStart, unsigned int Key,
            int Correction, double Level)
{
    SAMPLE *Sample = &Samples[SampleCount];
    double Sum = 0, Peak = 0, Scale;
    unsigned int i;

    for (i = 0; i < Length; i++)
    {
        Sum += Data[i] * Data[i];
        if (fabs(Data[i]) > Peak)
            Peak = fabs(Data[i]);
    }
    Scale = 0.95 / Peak;
    if (Level > 0 && Level / sqrt(Sum / Length) < Scale)
        Scale = Level / sqrt(Sum / Length);

    snprintf(Sample->Name, sizeof(Sample->Name), "%.19s", Name);
    Sample->Start = (uint32_t)(Wave.Size / 2);
    Sample->End = Sample->Start + Length;
    Sample->LoopStart = Sample->Start + LoopStart;
    Sample->LoopEnd = Sample->End;
    Sample->Key = (uint8_t)Key;
    Sample->Correction = (int8_t)Correction;
    for (i = 0; i < Length; i++)
        Append16(&Wave, (unsigned int)(int)floor(Data[i] * Scale * 32767 + 0.5));
    /* The interpolation reads past the end, where the loop goes on */
    for (i = 0; i < SAMPLE_GAP; i++)
        Append16(&Wave, LoopStart < Length && LoopStart ?
                        (unsigned int)(int)floor(Data[LoopStart + i % (Length - LoopStart)] * Scale * 32767 + 0.5) : 0);
    return SampleCount++;
}

static double
PartialRatio(SERIES Series, unsigned int Index, double *Level)
{
    static const double Bell[] = { 1, 2.0, 2.76, 3.0, 4.07, 5.4, 6.8, 8.93, 11.34 };
    static const double Bar[] = { 1, 3.93, 9.24, 16.27 };
    static const double Organ[] = { 0.5, 1, 1.5, 2, 3, 4, 5, 6, 8 };
    static const double Pipe[] = { 0.5, 1, 2, 3, 4, 6, 8, 12 };

    *Level = 1;
    switch (Series)
    {
        case ODD:
            return 2 * Index + 1;
        case BELL:
            return Index < ARRAYSIZE(Bell) ? Bell[Index] : 0;
        case BAR:
            return Index < ARRAYSIZE(Bar) ? Bar[Index] : 0;
        case ORGAN:
            return Index < ARRAYSIZE(Organ) ? Organ[Index] : 0;
        case PIPE:
            return Index < ARRAYSIZE(Pipe) ? Pipe[Index] : 0;
        default:
            return Index + 1;
    }
}

static unsigned int
MakeTone(const char *Name, const TONE *Tone, unsigned int Key)
{
    unsigned int Loop, Attack, Length, Players = Tone->Detune > 0 ? 3 : 1, Index, Player, i;
    double Pitch = 440 * pow(2, ((int)Key - 69) / 12.0), LoopTime, *Data, *Noise, Cycles;

    /* Players that drift against each other need a loop as long as their beat */
    LoopTime = Tone->Detune > 4 ? 0.9 : Tone->Breath > 0 || Tone->Series == BELL || Tone->Series == BAR ? 0.35 : 0.06;
    Cycles = ceil(Pitch * LoopTime);
    Loop = (unsigned int)floor(Cycles * RATE / Pitch + 0.5);
    Attack = (unsigned int)(Tone->Length * RATE);
    Length = Attack + Loop;
    Data = calloc(Length, sizeof(*Data));
    Noise = calloc(Loop, sizeof(*Noise));
    if (!Data || !Noise)
        exit(1);

    for (Index = 0; Index < MAX_PARTIALS; Index++)
    {
        double Level, Ratio = PartialRatio(Tone->Series, Index, &Level);

        if (Ratio == 0 || Pitch * Ratio > RATE * 0.45)
            break;
        Level *= pow(Ratio < 1 ? 1 : Ratio, -Tone->Slope) / (1 + pow(Pitch * Ratio / Tone->Brightness, 2));
        if (Tone->Pluck > 0)
            Level *= 0.15 + fabs(sin(PI * Ratio * Tone->Pluck));
        if (Tone->Formant > 0)
            Level *= 1 + 2.5 * exp(-pow(log2(Pitch * Ratio / Tone->Formant) / 0.6, 2));
        for (Player = 0; Player < Players; Player++)
        {
            double Cents = Players > 1 ? ((int)Player - 1) * Tone->Detune : 0;
            /* A whole number of cycles in the loop keeps every partial seamless */
            double LoopCycles = floor(Pitch * Ratio * pow(2, Cents / 1200) * Loop / RATE + 0.5);
            double Step = 2 * PI * LoopCycles / Loop, Phase = PI * Random();
            double Decay = Tone->Damping * (1 + Ratio) * (0.6 + Key / 90.0);

            for (i = 0; i < Length; i++)
                Data[i] += Level / Players * sin(Phase + Step * i) * exp(-Decay * (i < Attack ? i : Attack) / RATE);
        }
    }

    if (Tone->Noise > 0 || Tone->Breath > 0)
    {
        double Sum = 0;

        for (i = 0; i < Length; i++)
            Sum += Data[i] * Data[i];
        AddNoise(Noise, Loop, 300, Tone->Brightness * 1.5, sqrt(Sum / Length));
        for (i = 0; i < Length; i++)
            Data[i] += Noise[(i + Loop - Attack % Loop) % Loop] *
                       (Tone->Breath * 4 + Tone->Noise * 6 * exp(-(double)i / RATE / 0.015));
    }
    free(Noise);

    i = StoreSample(Name, Data, Length, Attack, Key,
                    (int)floor(1200 * log2(Pitch / (Cycles * RATE / Loop)) + 0.5), 0.2);
    free(Data);
    return i;
}

static unsigned int
MakeDrum(const DRUM *Drum)
{
    static const double Metal[] = { 2050, 3040, 3690, 5230, 5400, 8000, 9100 };
    unsigned int Length = (unsigned int)(Drum->Length * RATE), i, j;
    double *Data = calloc(Length, sizeof(*Data)), *Noise = calloc(Length, sizeof(*Noise)), Phase = 0, Time, Fade;
    char Name[20];

    if (!Data || !Noise)
        exit(1);
    AddNoise(Noise, Length, Drum->NoiseLow, Drum->NoiseHigh, 0.35);
    for (i = 0; i < Length; i++)
    {
        Time = (double)i / RATE;
        Fade = i > Length - 200 ? (Length - i) / 200.0 : 1;
        Phase += 2 * PI * (Drum->End + (Drum->Start - Drum->End) * exp(-Time / Drum->Sweep)) / RATE;
        Data[i] = Drum->Tone * sin(Phase) * exp(-Time / Drum->ToneDecay);
        for (j = 0; Drum->Metal > 0 && j < ARRAYSIZE(Metal); j++)
            Data[i] += Drum->Metal * 0.2 * sin(2 * PI * Metal[j] * Time + j) * exp(-Time / Drum->MetalDecay);
        Data[i] = (Data[i] + Drum->Noise * Noise[i] * exp(-Time / Drum->NoiseDecay)) * Fade;
    }
    snprintf(Name, sizeof(Name), "Drum %u", Drum->First);
    i = StoreSample(Name, Data, Length, 0, 60, 0, 0);
    free(Noise);
    free(Data);
    return i;
}

static void
BeginInstrument(const char *Name)
{
    AppendName(&Inst, Name);
    Append16(&Inst, (unsigned int)(Ibag.Size / 4));
}

static void
BeginZone(BUFFER *Bag, const BUFFER *Generators)
{
    Append16(Bag, (unsigned int)(Generators->Size / 4));
    Append16(Bag, 0);
}

static void
AddPreset(const char *Name, unsigned int Program, unsigned int Bank, unsigned int Instrument)
{
    AppendName(&Phdr, Name);
    Append16(&Phdr, Program);
    Append16(&Phdr, Bank);
    Append16(&Phdr, (unsigned int)(Pbag.Size / 4));
    Append32(&Phdr, 0);
    Append32(&Phdr, 0);
    Append32(&Phdr, 0);
    BeginZone(&Pbag, &Pgen);
    Generator(&Pgen, GEN_INSTRUMENT, (int)Instrument);
}

static void
AddProgram(unsigned int Number, unsigned int FirstSample)
{
    const PROGRAM *Program = &Programs[Number];
    unsigned int Zone, Low = 0, High;

    BeginInstrument(Program->Name);
    for (Zone = 0; Zone < ARRAYSIZE(ZoneKeys); Zone++)
    {
        High = Zone + 1 < ARRAYSIZE(ZoneKeys) ? (ZoneKeys[Zone] + ZoneKeys[Zone + 1]) / 2 : 127;
        BeginZone(&Ibag, &Igen);
        Generator(&Igen, GEN_KEY_RANGE, (int)(Low | High << 8));
        if (Program->Vibrato)
        {
            Generator(&Igen, GEN_VIBRATO_PITCH, Program->Vibrato);
            Generator(&Igen, GEN_VIBRATO_DELAY, Timecents(0.25));
            Generator(&Igen, GEN_VIBRATO_RATE, -550);
        }
        if (Program->Sustain >= 100)
        {
            Generator(&Igen, GEN_FILTER, 11500);
            Generator(&Igen, GEN_MOD_ENV_FILTER, 1800);
            Generator(&Igen, GEN_MOD_DECAY, Timecents(Program->Decay * 0.7));
            Generator(&Igen, GEN_MOD_SUSTAIN, 1000);
        }
        Generator(&Igen, GEN_REVERB, 60);
        Generator(&Igen, GEN_ATTACK, Timecents(Program->Attack));
        Generator(&Igen, GEN_DECAY, Timecents(Program->Decay * (Program->Sustain >= 100 ? 1.8 - Zone * 0.3 : 1)));
        Generator(&Igen, GEN_SUSTAIN, (int)(Program->Sustain * 10));
        Generator(&Igen, GEN_RELEASE, Timecents(Program->Release));
        Generator(&Igen, GEN_ATTENUATION, (Program->Level + (Program->Sustain >= 100 ? 3 : 0)) * 10);
        Generator(&Igen, GEN_SAMPLE_MODES, 1);
        Generator(&Igen, GEN_SAMPLE, (int)(FirstSample + Zone));
        Low = High + 1;
    }
    AddPreset(Program->Name, Number, 0, Number);
}

static void
AddDrumKit(void)
{
    unsigned int First = SampleCount, Index;

    for (Index = 0; Index < ARRAYSIZE(Drums); Index++)
        MakeDrum(&Drums[Index]);
    BeginInstrument("Standard Kit");
    for (Index = 0; Index < ARRAYSIZE(Drums); Index++)
    {
        BeginZone(&Ibag, &Igen);
        Generator(&Igen, GEN_KEY_RANGE, Drums[Index].First | Drums[Index].Last << 8);
        Generator(&Igen, GEN_REVERB, 40);
        Generator(&Igen, GEN_PAN, Drums[Index].Pan * 10);
        Generator(&Igen, GEN_RELEASE, Timecents(Drums[Index].Length));
        Generator(&Igen, GEN_ATTENUATION, Drums[Index].Metal > 0 ? 80 : 40);
        Generator(&Igen, GEN_SCALE_TUNING, 0);
        if (Drums[Index].Exclusive)
            Generator(&Igen, GEN_EXCLUSIVE_CLASS, Drums[Index].Exclusive);
        Generator(&Igen, GEN_SAMPLE_MODES, 0);
        Generator(&Igen, GEN_SAMPLE, (int)(First + Index));
    }
    AddPreset("Standard Kit", 0, 128, 128);
}

static void
AppendChunk(BUFFER *Buffer, const char *Id, const BUFFER *Content)
{
    Append(Buffer, Id, 4);
    Append32(Buffer, (uint32_t)Content->Size);
    Append(Buffer, Content->Data, Content->Size);
    if (Content->Size & 1)
        Append(Buffer, "", 1);
}

static void
AppendText(BUFFER *Buffer, const char *Id, const char *Text)
{
    BUFFER Content = { 0 };

    Append(&Content, Text, strlen(Text) + 1);
    if (Content.Size & 1)
        Append(&Content, "", 1);
    AppendChunk(Buffer, Id, &Content);
    free(Content.Data);
}

static int
WriteBank(const char *Path)
{
    BUFFER Info = { 0 }, Data = { 0 }, Presets = { 0 }, Header = { 0 }, Empty = { 0 }, Version = { 0 }, File = { 0 };
    unsigned int i;
    FILE *Out;
    int Failed;

    Append(&Info, "INFO", 4);
    Append16(&Version, 2);
    Append16(&Version, 1);
    AppendChunk(&Info, "ifil", &Version);
    AppendText(&Info, "isng", "EMU8000");
    AppendText(&Info, "INAM", "LiberNT General MIDI");
    AppendText(&Info, "ICOP", "Copyright 2026 LiberNT, GPL-2.0-or-later");

    Append(&Data, "sdta", 4);
    AppendChunk(&Data, "smpl", &Wave);

    /* Each list ends with a record that only closes the one before */
    AppendName(&Phdr, "EOP");
    Append32(&Phdr, 0);
    Append16(&Phdr, (unsigned int)(Pbag.Size / 4));
    for (i = 0; i < 3; i++)
        Append32(&Phdr, 0);
    BeginZone(&Pbag, &Pgen);
    Generator(&Pgen, 0, 0);
    AppendName(&Inst, "EOI");
    Append16(&Inst, (unsigned int)(Ibag.Size / 4));
    BeginZone(&Ibag, &Igen);
    Generator(&Igen, 0, 0);
    for (i = 0; i < 5; i++)
        Append16(&Empty, 0);
    for (i = 0; i < SampleCount; i++)
    {
        AppendName(&Header, Samples[i].Name);
        Append32(&Header, Samples[i].Start);
        Append32(&Header, Samples[i].End);
        Append32(&Header, Samples[i].LoopStart);
        Append32(&Header, Samples[i].LoopEnd);
        Append32(&Header, RATE);
        Append(&Header, &Samples[i].Key, 1);
        Append(&Header, &Samples[i].Correction, 1);
        Append16(&Header, 0);
        Append16(&Header, 1);
    }
    AppendName(&Header, "EOS");
    for (i = 0; i < 13; i++)
        Append16(&Header, 0);

    Append(&Presets, "pdta", 4);
    AppendChunk(&Presets, "phdr", &Phdr);
    AppendChunk(&Presets, "pbag", &Pbag);
    AppendChunk(&Presets, "pmod", &Empty);
    AppendChunk(&Presets, "pgen", &Pgen);
    AppendChunk(&Presets, "inst", &Inst);
    AppendChunk(&Presets, "ibag", &Ibag);
    AppendChunk(&Presets, "imod", &Empty);
    AppendChunk(&Presets, "igen", &Igen);
    AppendChunk(&Presets, "shdr", &Header);

    Append(&File, "RIFF", 4);
    Append32(&File, (uint32_t)(4 + 8 + Info.Size + 8 + Data.Size + 8 + Presets.Size));
    Append(&File, "sfbk", 4);
    AppendChunk(&File, "LIST", &Info);
    AppendChunk(&File, "LIST", &Data);
    AppendChunk(&File, "LIST", &Presets);

    Out = fopen(Path, "wb");
    if (!Out)
    {
        perror(Path);
        return 1;
    }
    Failed = fwrite(File.Data, 1, File.Size, Out) != File.Size;
    Failed |= fclose(Out) != 0;
    if (Failed)
        perror(Path);
    return Failed;
}

int
main(int argc, char **argv)
{
    unsigned int First[T_COUNT], Tone, Zone, Number, Sample;
    char Name[20];

    if (argc != 2)
    {
        fprintf(stderr, "usage: mkgmbank <output>\n");
        return 1;
    }

    for (Tone = 0; Tone < T_COUNT; Tone++)
    {
        for (Zone = 0; Zone < ARRAYSIZE(ZoneKeys); Zone++)
        {
            snprintf(Name, sizeof(Name), "Tone %u-%u", Tone, ZoneKeys[Zone]);
            Sample = MakeTone(Name, &Tones[Tone], ZoneKeys[Zone]);
            if (!Zone)
                First[Tone] = Sample;
        }
    }
    for (Number = 0; Number < ARRAYSIZE(Programs); Number++)
        AddProgram(Number, First[Programs[Number].Tone]);
    AddDrumKit();
    return WriteBank(argv[1]);
}
