/* SPDX-License-Identifier: GPL-3.0-only
 * Crafty Synth's host-rate converter (src/host/cr_src.c), measured: a sine from the engine's 44.1 kHz to the host's
 * rate - what's left that isn't the sine (images, aliases), the level across the band, the delay; and the 4-point
 * Hermite the plugins used before, the same way. Copyright (C) 2026 Jamie (TwistedGenetics). */
#include "cr_src.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define N 8192
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL " __VA_ARGS__); printf("\n"); fails++; } } while (0)

static float out[N + 4096];

/* the sine through one or the other: N output samples (after the history has filled) */
static void run(double host, double f0, int hermite, cr_src_t *s)
{
    double ph = 0.0, w = 2.0 * M_PI * f0 / 44100.0, pos = 0.0;
    float h[4] = {0, 0, 0, 0};
    int i, k;
    cr_src_init(s, host);
    for (i = 0; i < N + 4096; i++) {
        float l, r;
        if (hermite) {
            pos += 44100.0 / host;
            while (pos >= 1.0) {
                pos -= 1.0;
                for (k = 0; k < 3; k++) h[k] = h[k + 1];
                h[3] = (float)sin(ph);
                ph += w;
            }
            {
                const float t = (float)pos, y0 = h[0], y1 = h[1], y2 = h[2], y3 = h[3];
                const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
                l = ((c3 * t + c2) * t + c1) * t + y1;
            }
        } else {
            uint32_t n = cr_src_begin(s);
            while (n--) {
                cr_src_push(s, (float)sin(ph), 0.f);
                ph += w;
            }
            cr_src_out(s, &l, &r);
        }
        out[i] = l;
    }
}

/* Blackman-Harris windowed DFT of the last N: the tone's level (dB) and the loudest thing 200 Hz or more from it (dBc) */
static void measure(double host, double f0, double *level, double *spur, double *spurHz)
{
    static double win[N];
    const float *x = out + 4096;
    double top = 0.0, best = 0.0, wsum = 0.0;
    int b, i;
    for (i = 0; i < N; i++) {
        const double a = 2.0 * M_PI * i / (N - 1);
        win[i] = 0.35875 - 0.48829 * cos(a) + 0.14128 * cos(2 * a) - 0.01168 * cos(3 * a);
        wsum += win[i];
    }
    *spurHz = 0.0;
    for (b = 1; b < N / 2; b++) {
        const double f = b * host / N;
        double re = 0.0, im = 0.0, m;
        const double dw = 2.0 * M_PI * b / N;
        double c = 1.0, s = 0.0, cs = cos(dw), sn = sin(dw);
        for (i = 0; i < N; i++) {
            const double v = (double)x[i] * win[i], c2 = c * cs - s * sn;
            re += v * c;
            im -= v * s;
            s = s * cs + c * sn;
            c = c2;
        }
        m = sqrt(re * re + im * im) * 2.0 / wsum;
        if (fabs(f - f0) < 200.0) {
            if (m > top) top = m;
        } else if (m > best) {
            best = m;
            *spurHz = f;
        }
    }
    {   /* the tone's level at its exact frequency (the bins scallop) */
        double re = 0.0, im = 0.0;
        for (i = 0; i < N; i++) {
            re += (double)x[i] * win[i] * cos(2.0 * M_PI * f0 / host * i);
            im -= (double)x[i] * win[i] * sin(2.0 * M_PI * f0 / host * i);
        }
        top = sqrt(re * re + im * im) * 2.0 / wsum;
    }
    *level = 20.0 * log10(top + 1e-30);
    *spur = 20.0 * log10(best / (top + 1e-30) + 1e-30);
}

int main(void)
{
    static cr_src_t s;
    static const double rates[4] = {48000.0, 96000.0, 32000.0, 44100.0};
    static const double tones[6] = {1000.0, 5000.0, 10000.0, 15000.0, 18000.0, 20000.0};
    int ri, ti;
    for (ri = 0; ri < 4; ri++)
        for (ti = 0; ti < 6; ti++) {
            const double host = rates[ri], f0 = tones[ti];
            double lv, sp, sf, hl, hs, hf;
            if (f0 >= 0.5 * host - 2000.0)
                continue;
            run(host, f0, 0, &s);
            measure(host, f0, &lv, &sp, &sf);
            run(host, f0, 1, &s);
            measure(host, f0, &hl, &hs, &hf);
            printf("src %5.1f kHz, tone %4.1f kHz: level %+5.2f dB, worst other %6.1f dBc at %5.2f kHz | Hermite %+5.2f dB, %6.1f dBc at %5.2f kHz\n",
                   host / 1000, f0 / 1000, lv, sp, sf / 1000, hl, hs, hf / 1000);
            if (f0 <= 18000.0 && host != 44100.0) {
                CHECK(sp < -85.0, "%.0f Hz at %.0f: a spur at %.1f dBc", f0, host, sp);
                CHECK(fabs(lv) < (f0 <= 15000.0 ? 0.05 : 0.5), "%.0f Hz at %.0f: level %.2f dB", f0, host, lv);
            }
            if (host == 44100.0)
                CHECK(fabs(lv) < 0.01 && sp < -100.0, "44.1 kHz isn't passed through (%.2f dB, %.1f dBc)", lv, sp);
        }
    {   /* the delay: an impulse comes out cr_src_latency() host samples later (within a sample) */
        int i, at = -1;
        float best = 0.f;
        cr_src_init(&s, 48000.0);
        for (i = 0; i < 400; i++) {
            float l, r;
            uint32_t n = cr_src_begin(&s), k;
            for (k = 0; k < n; k++)
                cr_src_push(&s, i == 100 && k == 0 ? 1.f : 0.f, 0.f);
            cr_src_out(&s, &l, &r);
            if (fabsf(l) > best) { best = fabsf(l); at = i - 100; }
        }
        printf("src: an impulse at 48 kHz comes out %d samples later (latency %.1f)\n", at, cr_src_latency(48000.0));
        CHECK(fabs(at - cr_src_latency(48000.0)) <= 1.0, "delay %d vs %.1f", at, cr_src_latency(48000.0));
    }
    if (fails)
        return 1;
    printf("ok   src: band-limited to the host's rate (%u taps x %u phases)\n", CR_SRC_TAPS, CR_SRC_PHASES);
    return 0;
}
