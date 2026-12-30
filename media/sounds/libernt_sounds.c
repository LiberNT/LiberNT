/*
 * PROJECT:     LiberNT sound scheme
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Generates the LiberNT system sounds: cc -O2 -o libernt_sounds libernt_sounds.c -lm; ./libernt_sounds <dir>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SR 44100
#define TABLE 2048
#define PI 3.14159265358979323846

typedef struct
{
    int n;
    double *l;
    double *r;
} BUF;

static uint64_t g_seed = 0x9E3779B97F4A7C15ULL;

static double rnd(void)
{
    g_seed ^= g_seed << 13;
    g_seed ^= g_seed >> 7;
    g_seed ^= g_seed << 17;
    return (double)(g_seed >> 11) / 9007199254740992.0;
}

static double hz(const char *name)
{
    static const char *names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    char pitch[3] = {0};
    size_t len = strlen(name);
    int octave = name[len - 1] - '0';
    int i;

    memcpy(pitch, name, len - 1);
    for (i = 0; i < 12; i++)
        if (strcmp(pitch, names[i]) == 0)
            break;
    return 440.0 * pow(2.0, (i + 12 * (octave + 1) - 69) / 12.0);
}

static BUF buf_new(double seconds)
{
    BUF b;
    b.n = (int)(seconds * SR);
    b.l = calloc(b.n, sizeof(double));
    b.r = calloc(b.n, sizeof(double));
    return b;
}

static void buf_free(BUF *b)
{
    free(b->l);
    free(b->r);
}

static void wavetable(double *t, double freq, double cutoff)
{
    double peak = 0;
    int i, n;

    memset(t, 0, TABLE * sizeof(double));
    for (n = 1; n * freq < SR / 2.2; n++)
    {
        double a = (1.0 / n) * exp(-n * freq / cutoff);
        for (i = 0; i < TABLE; i++)
            t[i] += a * sin(2 * PI * n * i / TABLE);
    }
    for (i = 0; i < TABLE; i++)
        if (fabs(t[i]) > peak)
            peak = fabs(t[i]);
    for (i = 0; i < TABLE; i++)
        t[i] /= peak;
}

static void pad(BUF *b, const char **notes, int count, double start, double length, double gain,
                double attack, double release, double cutoff, const char **glide_to)
{
    static const double detune[3] = {-0.006, 0.0, 0.0055};
    double t[TABLE];
    int s0 = (int)(start * SR);
    int total = (int)((length + release) * SR);
    int idx, d, i;

    for (idx = 0; idx < count; idx++)
    {
        double f0 = hz(notes[idx]);
        double f1 = glide_to ? hz(glide_to[idx]) : f0;
        double pan = 0.5 + 0.35 * sin(idx * 2.1);

        wavetable(t, f0, cutoff);
        for (d = 0; d < 3; d++)
        {
            double ph = rnd() * TABLE;
            double amp = gain / (count * 1.6);

            for (i = 0; i < total && s0 + i < b->n; i++)
            {
                double tt = (double)i / SR, env, f, v;

                if (tt < attack)
                    env = pow(sin(0.5 * PI * tt / attack), 2);
                else if (tt < length)
                    env = 1.0;
                else
                    env = 0.5 * (1 + cos(PI * fmin(1.0, (tt - length) / release)));
                f = f0 + (f1 - f0) * fmin(1.0, tt / fmax(length, 1e-3));
                ph = fmod(ph + f * (1 + detune[d]) * TABLE / SR, TABLE);
                v = t[(int)ph] * env * amp;
                b->l[s0 + i] += v * (1 - pan);
                b->r[s0 + i] += v * pan;
            }
        }
    }
}

static void bell(BUF *b, const char *note, double start, double gain, double decay, double pan, double octave)
{
    double f = hz(note);
    int s0 = (int)(start * SR);
    int n = (int)(fmin(decay * 6, 6.0) * SR);
    int i;

    for (i = 0; i < n && s0 + i < b->n; i++)
    {
        double t = (double)i / SR;
        double env = (1 - exp(-t / 0.004)) * exp(-t / decay) * fmin(1.0, (n - i) / (0.02 * SR));
        double v = gain * env * (sin(2 * PI * f * t) + octave * exp(-t / (decay * 0.45)) * sin(2 * PI * 2 * f * t));
        b->l[s0 + i] += v * (1 - pan);
        b->r[s0 + i] += v * pan;
    }
}

static void sweep(BUF *b, double start, double length, double gain, double f_from, double f_to)
{
    int s0 = (int)(start * SR);
    int n = (int)(length * SR);
    double lp = 0;
    int i;

    for (i = 0; i < n && s0 + i < b->n; i++)
    {
        double t = (double)i / n;
        double fc = f_from * pow(f_to / f_from, t);
        double a = 1 - exp(-2 * PI * fc / SR);
        double env = pow(sin(PI * t), 1.5);
        lp += a * (rnd() * 2 - 1 - lp);
        b->l[s0 + i] += lp * env * gain;
        b->r[s0 + i] += lp * env * gain * 0.9;
    }
}

static void comb(const double *x, double *y, int n, int d, double fb)
{
    double *line = calloc(d, sizeof(double));
    double lp = 0;
    int i, j = 0;

    for (i = 0; i < n; i++)
    {
        double o = line[j];
        lp = o * 0.7 + lp * 0.3;
        line[j] = x[i] + lp * fb;
        y[i] += o * 0.25;
        j = (j + 1) % d;
    }
    free(line);
}

static void allpass(double *x, int n, int d)
{
    double *line = calloc(d, sizeof(double));
    int i, j = 0;

    for (i = 0; i < n; i++)
    {
        double o = line[j];
        line[j] = x[i] + o * 0.5;
        x[i] = o - x[i] * 0.5;
        j = (j + 1) % d;
    }
    free(line);
}

static void reverb(BUF *b, double mix, double size)
{
    static const int combs[4] = {1116, 1188, 1277, 1356};
    double *channel[2] = {b->l, b->r};
    int ch, k, i;

    for (ch = 0; ch < 2; ch++)
    {
        int spread = ch ? 23 : 0;
        double *wet = calloc(b->n, sizeof(double));

        for (k = 0; k < 4; k++)
            comb(channel[ch], wet, b->n, (int)((combs[k] + spread) * size), 0.80);
        allpass(wet, b->n, 556 + spread);
        allpass(wet, b->n, 441 + spread);
        for (i = 0; i < b->n; i++)
            channel[ch][i] = channel[ch][i] * (1 - mix) + wet[i] * mix;
        free(wet);
    }
}

static void biquad(double *x, int n, const double bq[5])
{
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    int i;

    for (i = 0; i < n; i++)
    {
        double y = bq[0] * x[i] + bq[1] * x1 + bq[2] * x2 - bq[3] * y1 - bq[4] * y2;
        x2 = x1;
        x1 = x[i];
        y2 = y1;
        y1 = y;
        x[i] = y;
    }
}

static double loudness(const double *l, const double *r, int n)
{
    double shelf[5], highpass[5], *k[2], *blocks, sum = 0, gate;
    int step = SR / 10, size = SR * 4 / 10, count = 0, passed = 0, ch, i, j;
    double K = tan(PI * 1681.974450955533 / SR), Q = 0.7071752369554196;
    double Vh = pow(10.0, 3.999843853973347 / 20), Vb = pow(Vh, 0.4996667741545416);
    double a0 = 1 + K / Q + K * K;

    shelf[0] = (Vh + Vb * K / Q + K * K) / a0;
    shelf[1] = 2 * (K * K - Vh) / a0;
    shelf[2] = (Vh - Vb * K / Q + K * K) / a0;
    shelf[3] = 2 * (K * K - 1) / a0;
    shelf[4] = (1 - K / Q + K * K) / a0;
    K = tan(PI * 38.13547087602444 / SR);
    Q = 0.5003270373238773;
    a0 = 1 + K / Q + K * K;
    highpass[0] = 1;
    highpass[1] = -2;
    highpass[2] = 1;
    highpass[3] = 2 * (K * K - 1) / a0;
    highpass[4] = (1 - K / Q + K * K) / a0;

    if (n < size)
        return -70;
    for (ch = 0; ch < 2; ch++)
    {
        k[ch] = malloc(n * sizeof(double));
        memcpy(k[ch], ch ? r : l, n * sizeof(double));
        biquad(k[ch], n, shelf);
        biquad(k[ch], n, highpass);
    }
    blocks = malloc(((n - size) / step + 1) * sizeof(double));
    for (i = 0; i + size <= n; i += step)
    {
        double z = 0;
        for (ch = 0; ch < 2; ch++)
            for (j = i; j < i + size; j++)
                z += k[ch][j] * k[ch][j] / size;
        blocks[count++] = z;
    }
    for (i = 0; i < count; i++)
        if (-0.691 + 10 * log10(blocks[i] + 1e-30) > -70)
        {
            sum += blocks[i];
            passed++;
        }
    gate = passed ? -0.691 + 10 * log10(sum / passed) - 10 : -70;
    sum = 0;
    passed = 0;
    for (i = 0; i < count; i++)
    {
        double lk = -0.691 + 10 * log10(blocks[i] + 1e-30);
        if (lk > -70 && lk > gate)
        {
            sum += blocks[i];
            passed++;
        }
    }
    free(k[0]);
    free(k[1]);
    free(blocks);
    return passed ? -0.691 + 10 * log10(sum / passed) : -70;
}

static void write_wav(const char *dir, const char *name, BUF *b, double target_lufs, double target_peak, double trim_db)
{
    double peak = 0, floor, scale, lufs;
    int tail = b->n, fade = (int)(0.03 * SR), i;
    char path[1024];
    FILE *f;
    uint32_t data_bytes, riff, v32;
    uint16_t v16;

    for (i = 0; i < b->n; i++)
        peak = fmax(peak, fmax(fabs(b->l[i]), fabs(b->r[i])));
    floor = peak * pow(10.0, -trim_db / 20);
    while (tail > 1 && fabs(b->l[tail - 1]) < floor && fabs(b->r[tail - 1]) < floor)
        tail--;
    for (i = (tail > fade ? tail - fade : 0); i < tail; i++)
    {
        double g = (double)(tail - i) / fade;
        b->l[i] *= g;
        b->r[i] *= g;
    }

    lufs = loudness(b->l, b->r, tail);
    if (lufs > -70)
        scale = pow(10.0, (target_lufs - lufs) / 20);
    else
        scale = pow(10.0, target_peak / 20) / peak;
    if (peak * scale > pow(10.0, -1.0 / 20))
        scale = pow(10.0, -1.0 / 20) / peak;

    snprintf(path, sizeof(path), "%s/%s", dir, name);
    f = fopen(path, "wb");
    if (!f)
    {
        perror(path);
        exit(1);
    }
    data_bytes = (uint32_t)tail * 4;
    riff = 36 + data_bytes;
    fwrite("RIFF", 1, 4, f);
    fwrite(&riff, 4, 1, f);
    fwrite("WAVEfmt ", 1, 8, f);
    v32 = 16;
    fwrite(&v32, 4, 1, f);
    v16 = 1;
    fwrite(&v16, 2, 1, f);
    v16 = 2;
    fwrite(&v16, 2, 1, f);
    v32 = SR;
    fwrite(&v32, 4, 1, f);
    v32 = SR * 4;
    fwrite(&v32, 4, 1, f);
    v16 = 4;
    fwrite(&v16, 2, 1, f);
    v16 = 16;
    fwrite(&v16, 2, 1, f);
    fwrite("data", 1, 4, f);
    fwrite(&data_bytes, 4, 1, f);
    for (i = 0; i < tail; i++)
    {
        int16_t s[2];
        s[0] = (int16_t)lrint(fmax(-32767, fmin(32767, b->l[i] * scale * 32767)));
        s[1] = (int16_t)lrint(fmax(-32767, fmin(32767, b->r[i] * scale * 32767)));
        fwrite(s, 2, 2, f);
    }
    fclose(f);
    printf("%-30s %.2f s\n", name, (double)tail / SR);
}

#define N(...) (const char *[]){__VA_ARGS__}, (int)(sizeof((const char *[]){__VA_ARGS__}) / sizeof(const char *))
#define ALERT -16.0, 0.0, 55.0

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    BUF b;

    b = buf_new(1.0);
    bell(&b, "D6", 0.00, 0.50, 0.10, 0.45, 0.32);
    bell(&b, "G6", 0.09, 0.55, 0.12, 0.55, 0.32);
    reverb(&b, 0.10, 0.6);
    write_wav(dir, "LiberNT_Default.wav", &b, ALERT);
    buf_free(&b);

    b = buf_new(1.0);
    bell(&b, "B5", 0.00, 0.35, 0.12, 0.42, 0.32);
    bell(&b, "G6", 0.00, 0.45, 0.12, 0.58, 0.32);
    reverb(&b, 0.10, 0.6);
    write_wav(dir, "LiberNT_Ding.wav", &b, ALERT);
    buf_free(&b);

    b = buf_new(1.2);
    pad(&b, N("G3", "D4", "B4"), 0.0, 0.20, 0.50, 0.10, 0.15, 700, NULL);
    bell(&b, "D6", 0.02, 0.45, 0.10, 0.45, 0.32);
    bell(&b, "B5", 0.14, 0.40, 0.12, 0.55, 0.32);
    reverb(&b, 0.10, 0.6);
    write_wav(dir, "LiberNT_Balloon.wav", &b, ALERT);
    buf_free(&b);

    b = buf_new(1.2);
    bell(&b, "G5", 0.00, 0.45, 0.10, 0.40, 0.32);
    bell(&b, "B5", 0.08, 0.45, 0.10, 0.50, 0.32);
    bell(&b, "D6", 0.16, 0.50, 0.13, 0.60, 0.32);
    reverb(&b, 0.10, 0.6);
    write_wav(dir, "LiberNT_Notify.wav", &b, ALERT);
    buf_free(&b);

    b = buf_new(1.2);
    pad(&b, N("D3", "A3", "D4"), 0.0, 0.30, 0.45, 0.05, 0.15, 800, NULL);
    bell(&b, "A5", 0.00, 0.50, 0.10, 0.45, 0.32);
    bell(&b, "D6", 0.14, 0.55, 0.13, 0.55, 0.32);
    reverb(&b, 0.10, 0.6);
    write_wav(dir, "LiberNT_Exclamation.wav", &b, ALERT);
    buf_free(&b);

    b = buf_new(1.3);
    pad(&b, N("E3", "B3", "E4", "G4", "B4"), 0.0, 0.35, 0.70, 0.03, 0.20, 650, NULL);
    bell(&b, "B5", 0.00, 0.50, 0.11, 0.50, 0.32);
    bell(&b, "E5", 0.13, 0.55, 0.16, 0.50, 0.32);
    reverb(&b, 0.10, 0.6);
    write_wav(dir, "LiberNT_Critical_Stop.wav", &b, ALERT);
    buf_free(&b);

    b = buf_new(1.2);
    pad(&b, N("G3", "D4", "G4"), 0.0, 0.25, 0.40, 0.10, 0.15, 900, NULL);
    bell(&b, "G5", 0.00, 0.45, 0.10, 0.45, 0.32);
    bell(&b, "D6", 0.12, 0.50, 0.13, 0.55, 0.32);
    reverb(&b, 0.10, 0.6);
    write_wav(dir, "LiberNT_Hardware_Insert.wav", &b, ALERT);
    buf_free(&b);

    b = buf_new(1.2);
    pad(&b, N("G3", "D4", "G4"), 0.0, 0.25, 0.40, 0.10, 0.15, 900, NULL);
    bell(&b, "D6", 0.00, 0.45, 0.10, 0.55, 0.32);
    bell(&b, "G5", 0.12, 0.50, 0.13, 0.45, 0.32);
    reverb(&b, 0.10, 0.6);
    write_wav(dir, "LiberNT_Hardware_Remove.wav", &b, ALERT);
    buf_free(&b);

    b = buf_new(1.4);
    pad(&b, N("E3", "B3", "E4"), 0.0, 0.35, 0.55, 0.05, 0.20, 650, NULL);
    bell(&b, "D6", 0.00, 0.45, 0.09, 0.55, 0.32);
    bell(&b, "B5", 0.11, 0.45, 0.09, 0.50, 0.32);
    bell(&b, "E5", 0.22, 0.50, 0.14, 0.45, 0.32);
    reverb(&b, 0.10, 0.6);
    write_wav(dir, "LiberNT_Hardware_Fail.wav", &b, ALERT);
    buf_free(&b);

    b = buf_new(1.4);
    pad(&b, N("D3", "A3", "D4"), 0.0, 0.45, 0.45, 0.10, 0.20, 700, NULL);
    bell(&b, "D5", 0.00, 0.50, 0.11, 0.45, 0.32);
    bell(&b, "D5", 0.32, 0.50, 0.13, 0.55, 0.32);
    reverb(&b, 0.10, 0.6);
    write_wav(dir, "LiberNT_Battery_Low.wav", &b, ALERT);
    buf_free(&b);

    b = buf_new(1.6);
    pad(&b, N("E3", "B3", "E4"), 0.0, 0.60, 0.55, 0.05, 0.20, 700, NULL);
    bell(&b, "A5", 0.00, 0.50, 0.08, 0.45, 0.32);
    bell(&b, "A5", 0.20, 0.50, 0.08, 0.55, 0.32);
    bell(&b, "E5", 0.40, 0.55, 0.14, 0.50, 0.32);
    reverb(&b, 0.10, 0.6);
    write_wav(dir, "LiberNT_Battery_Critical.wav", &b, ALERT);
    buf_free(&b);

    b = buf_new(1.2);
    bell(&b, "G5", 0.00, 0.40, 0.09, 0.40, 0.32);
    bell(&b, "B5", 0.07, 0.40, 0.09, 0.47, 0.32);
    bell(&b, "D6", 0.14, 0.40, 0.10, 0.53, 0.32);
    bell(&b, "G6", 0.21, 0.45, 0.13, 0.60, 0.32);
    reverb(&b, 0.10, 0.6);
    write_wav(dir, "LiberNT_Print_Complete.wav", &b, ALERT);
    buf_free(&b);

    b = buf_new(1.2);
    sweep(&b, 0.0, 0.45, 0.60, 3000, 300);
    bell(&b, "G4", 0.28, 0.35, 0.12, 0.50, 0.32);
    reverb(&b, 0.10, 0.6);
    write_wav(dir, "LiberNT_Recycle.wav", &b, ALERT);
    buf_free(&b);

    b = buf_new(2.4);
    pad(&b, N("G2", "D3", "G3", "B3", "D4", "A4", "F#5"), 0.0, 0.80, 1.0, 0.20, 0.30, 1000, NULL);
    pad(&b, N("G2", "G3", "C4", "E4", "G4", "D5", "B5"), 0.7, 0.80, 1.0, 0.30, 0.45, 850, NULL);
    reverb(&b, 0.14, 0.7);
    write_wav(dir, "LiberNT_LogOff.wav", &b, -14.0, 0.0, 55.0);
    buf_free(&b);

    b = buf_new(0.6);
    pad(&b, N("G4", "D5"), 0.0, 0.18, 0.6, 0.02, 0.15, 1400, (const char *[]){"D4", "A4"});
    reverb(&b, 0.12, 0.6);
    write_wav(dir, "LiberNT_Minimize.wav", &b, -28.0, -16.0, 55.0);
    buf_free(&b);

    b = buf_new(0.6);
    pad(&b, N("D4", "A4"), 0.0, 0.18, 0.6, 0.02, 0.15, 1400, (const char *[]){"G4", "D5"});
    reverb(&b, 0.12, 0.6);
    write_wav(dir, "LiberNT_Restore.wav", &b, -28.0, -15.0, 55.0);
    buf_free(&b);

    b = buf_new(0.5);
    bell(&b, "G6", 0.0, 0.5, 0.06, 0.5, 0.15);
    reverb(&b, 0.10, 0.5);
    write_wav(dir, "LiberNT_Menu_Command.wav", &b, -28.0, -19.0, 55.0);
    buf_free(&b);

    b = buf_new(0.4);
    bell(&b, "D7", 0.0, 0.5, 0.025, 0.5, 0.1);
    reverb(&b, 0.08, 0.4);
    write_wav(dir, "LiberNT_Navigation.wav", &b, -70.0, -18.0, 55.0);
    buf_free(&b);
    return 0;
}
