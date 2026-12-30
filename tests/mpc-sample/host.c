/* SPDX-License-Identifier: GPL-3.0-only
 * Loads the packaged Crafty Synth as a VST2 host on the MPC Sample does (44.1 kHz, 128 frames; run.sh lays the folder
 * out as SXL and Melodee stage it). "names" prints the parameters, one
 * a line; "run" plays it, "save" / "load" check a user preset outlives the staged copy. Copyright (C) 2026 Jamie. */
#include <dlfcn.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
typedef struct AE { int32_t magic; intptr_t (*disp)(struct AE *, int32_t, int32_t, intptr_t, void *, float); void *old;
    void (*set)(struct AE *, int32_t, float); float (*get)(struct AE *, int32_t); int32_t nprog, npar, nin, nout, flags;
    intptr_t r1, r2; int32_t delay, a, b; float c; void *obj, *user; int32_t uid, ver;
    void (*run)(struct AE *, float **, float **, int32_t); void *d; char pad[64]; } AE;
typedef struct { int32_t type, size, delta, flags, len, off; unsigned char d[4]; char x[4]; } ME;
typedef struct { int32_t n; intptr_t r; ME *e[2]; } EV;
static struct { double pos, rate, ns, ppq, tempo, bar, cs, ce; int32_t num, den, so, sr, scn, flags; } T =
    {0, 44100, 0, 0, 174, 0, 0, 0, 4, 4, 0, 0, 0, (1 << 9) | (1 << 10) | (1 << 11) | (1 << 13)};
static intptr_t host(AE *e, int32_t op, int32_t i, intptr_t v, void *p, float o)
{ (void)e; (void)i; (void)v; (void)p; (void)o; return op == 1 ? 2400 : op == 7 ? (intptr_t)&T : op == 16 ? 44100 : op == 17 ? 128 : 0; }
static AE *E;
static float L[128], R[128], *OUT[2] = {L, R}, *IN[2] = {L, R};
static double worst, total; static long blocks;
static void midi(int a, int b, int c)
{ ME m = {1, sizeof(ME), 0, 0, 0, 0, {(unsigned char)a, (unsigned char)b, (unsigned char)c, 0}, {0}}; EV v = {1, 0, {&m, 0}}; E->disp(E, 25, 0, 0, &v, 0); }
static double play(int n)
{ double pk = 0; int i, k; struct timespec a, b;
  for (i = 0; i < n; i++) { clock_gettime(CLOCK_MONOTONIC, &a); E->run(E, IN, OUT, 128); clock_gettime(CLOCK_MONOTONIC, &b);
    { double t = (double)(b.tv_sec - a.tv_sec) * 1e6 + (double)(b.tv_nsec - a.tv_nsec) / 1e3; total += t; blocks++; if (t > worst) worst = t; }
    T.pos += 128; T.ppq = T.pos / 44100.0 * T.tempo / 60.0;
    for (k = 0; k < 128; k++) { if (!isfinite(L[k]) || !isfinite(R[k])) { puts("FAIL not finite"); exit(1); } pk = fmax(pk, fmax(fabsf(L[k]), fabsf(R[k]))); } }
  return pk; }
static int par(const char *n) { char b[256]; int i; for (i = 0; i < E->npar; i++) { b[0] = 0; E->disp(E, 8, i, 0, b, 0); if (!strcmp(b, n)) return i; } printf("FAIL no parameter %s\n", n); exit(1); }
static const char *text(int i) { static char b[256]; b[0] = 0; E->disp(E, 7, i, 0, b, 0); return b; }
#define OK(c, ...) do { printf("%s ", (c) ? "ok  " : "FAIL"); printf(__VA_ARGS__); puts(""); if (!(c)) bad = 1; } while (0)
int main(int c, char **v)
{
    int bad = 0, i, silent = 0; double lo = 9, hi = 0;
    void *h = c > 2 ? dlopen(v[1], RTLD_NOW | RTLD_LOCAL) : 0;
    AE *(*entry)(void *) = h ? (AE * (*)(void *))dlsym(h, "VSTPluginMain") : 0;
    if (!entry || !(E = entry((void *)host)) || E->magic != 0x56737450) { printf("FAIL load: %s\n", dlerror()); return 1; }
    E->disp(E, 0, 0, 0, 0, 0); E->disp(E, 10, 0, 0, 0, 44100.f); E->disp(E, 11, 0, 128, 0, 0); E->disp(E, 12, 0, 1, 0, 0);
    if (!strcmp(v[2], "names")) { for (i = 0; i < E->npar; i++) { char b[256] = ""; E->disp(E, 8, i, 0, b, 0); puts(b); } return 0; }
    if (!strcmp(v[2], "save")) {
        E->disp(E, 2, 0, 12, 0, 0); play(4);
        E->set(E, par("CUTOFF"), 0.3f); E->set(E, par("SAVE TO"), 5.f / 127.f); play(4);
        E->set(E, par("SAVE"), 1.f); play(8); E->set(E, par("SAVE"), 0.f);
        printf("cutoff %s\n", text(par("CUTOFF"))); return 0; }
    if (!strcmp(v[2], "load")) { E->disp(E, 2, 0, 64 + 5, 0, 0); play(8); printf("cutoff %s\n", text(par("CUTOFF"))); return 0; }
    if (!strcmp(v[2], "wave")) { int t = par("WAVETABLE 1"), n = par("TABLE 1 ON"), q; double p;
        for (q = 0; q < 12; q++) { E->set(E, n, 1.f); play(8); E->set(E, n, 0.f); play(4); }
        midi(0x90, 48, 110); p = play(170); OK(strstr(text(t), "Test Saw") && p > 0.01, "a WAV on the card plays: %s (%.3f)", text(t), p); return bad; }
    OK(E->flags & (1 << 8), "an instrument"); OK(E->nprog == 692, "692 presets listed");
    for (i = 0; i < 64; i++) { double p; E->disp(E, 2, 0, i, 0, 0); play(4); midi(0x90, 48, 110); p = play(170); midi(0x80, 48, 0); play(40);
        if (p < 0.003) { char n[256] = ""; E->disp(E, 29, i, -1, n, 0); printf("     quiet: %d %s (%.4f)\n", i, n, p); silent++; } if (p < lo) lo = p; if (p > hi) hi = p; }
    OK(!silent, "all 64 factory presets sound (peaks %.3f to %.3f)", lo, hi);
    { char a[64]; int t = par("WAVETABLE 1"), n = par("TABLE 1 ON"); snprintf(a, sizeof a, "%s", text(t));
      E->set(E, n, 1.f); play(8); OK(strcmp(a, text(t)), "NEXT steps the wavetable: %s to %s", a, text(t));
      snprintf(a, sizeof a, "%s", text(t)); E->set(E, n, 0.f); play(4); E->set(E, n, 1.f); play(8); OK(strcmp(a, text(t)), "and again: %s", text(t)); }
    {   /* 0.27: the library: every one named and loud, BANK and SLOT reach it, edited and saved to a user slot, kept in a project */
        char n[256], a[64], b[64]; void *s = 0; int q, bk = par("BANK"), sl = par("SLOT"), pr = par("PRESET"); long l; char *k; double p; silent = 0; lo = 9; hi = 0;
        for (i = 192; i < 692; i++) { n[0] = 0; E->disp(E, 29, i, -1, n, 0); E->disp(E, 2, 0, i, 0, 0); play(4);
            if (E->disp(E, 3, 0, 0, 0, 0) != i || strcmp(n, text(pr))) { printf("FAIL preset %d is '%s', shows '%s'\n", i, n, text(pr)); bad = 1; }
            midi(0x90, 48, 110); p = play(170); midi(0x80, 48, 0); midi(0xB0, 120, 0); play(20); if (p < 0.01) { printf("     quiet: %s (%.4f)\n", n, p); silent++; } if (p < lo) lo = p; if (p > hi) hi = p; }
        OK(!silent, "all 500 library presets sound (peaks %.3f to %.3f)", lo, hi);
        for (q = 0, i = 24; i < 88; i++) { int want = (i - 24) / 16 * 125 + (i - 24) % 16 * 8 + 192; E->set(E, sl, 0.f); E->set(E, bk, (float)i / 87.f); play(2); q += E->disp(E, 3, 0, 0, 0, 0) == want; }
        OK(q == 64, "BANK reaches the library's 64 banks (%s last)", text(bk));
        E->set(E, sl, 1.f); play(2); OK(E->disp(E, 3, 0, 0, 0, 0) == 691, "SLOT stops at the last preset: %s", text(pr));
        E->disp(E, 2, 0, 200, 0, 0); play(4); snprintf(a, sizeof a, "%s", text(pr)); l = (long)E->disp(E, 23, 0, 0, &s, 0); k = malloc((size_t)l); memcpy(k, s, (size_t)l);
        E->disp(E, 2, 0, 3, 0, 0); play(4); E->disp(E, 24, 0, l, k, 0); play(4); OK(!strcmp(a, text(pr)), "a project keeps its library preset: %s", text(pr));
        E->set(E, par("SAVE TO"), 9.f / 127.f); play(2); E->set(E, par("SAVE"), 1.f); play(4); E->set(E, par("SAVE"), 0.f); play(2); snprintf(b, sizeof b, "%s", text(pr));
        OK(!strncmp(b, "U2-2 ", 5) && !strcmp(b + 5, strchr(a, ' ') + 1), "a library preset saves to a user slot: %s", b); }
    { void *s = 0; float x = 0.42f; int q = par("CUTOFF"); intptr_t n; char *k; E->set(E, q, x); play(4); n = E->disp(E, 23, 0, 0, &s, 0); k = malloc((size_t)n); memcpy(k, s, (size_t)n);
      E->set(E, q, 1.f); play(4); E->disp(E, 24, 0, n, k, 0); play(4); OK(fabsf(E->get(E, q) - x) < 0.01f, "a project restores its sound (%d bytes)", (int)n); }
    printf("     %ld blocks, mean %.0f us, worst %.0f us of 2902 (this machine)\n", blocks, total / (double)blocks, worst);
    E->disp(E, 12, 0, 0, 0, 0); E->disp(E, 1, 0, 0, 0, 0);
    return bad;
}
