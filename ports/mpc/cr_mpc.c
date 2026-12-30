/* SPDX-License-Identifier: GPL-3.0-only
 * Crafty Synth as an MPC plugin: the FM-1's engine (src/host/cr_inst.c) behind the community MPC toolkit's engine
 * interface (external/mpc-vst-plugins/wrapper/engine.h; its VST2 wrapper is what MPC loads). Parameter 0 is the
 * preset (also MPC's PRESET menu), then every patch value in the engine's order (params.json, gen_params.c).
 * User presets and wavetables come from "Crafty Synth.user" in the plugin's data folder: the plugin's file
 * (Mac) or the FM-1's user area, byte for byte. 0.13: WAVs under its Wavetables folder are numbered in
 * TableIndex.txt (src/host/cr_tables.c, the Twisted Tracker's way) and "table1" / "table2" play one in place of a
 * wave's bank: their value is the file's place in the folder by name (0: the bank), the project keeps its path,
 * wave's bank; "random" is Random Patch (src/core cr_patch_random). Copyright (C) 2026 Jamie (TwistedGenetics). */
#define _DEFAULT_SOURCE                         /* strdup, strcasecmp, dirent */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <dirent.h>
#include <sys/stat.h>
#include "engine.h"
#include "cr_inst.h"
#include "cr_tables.h"
#include "cr_wav.h"
#include "cr_mpc_pic.h"
#include "cr_keys.h"
#include "cr_mpc_lists.h"
#include "cr_library.h"
#include "cr_mpc_slots.h"

#define NKEY (CR_NP)
static mpc_list_t LISTS[CR_NP];
static char KEYS[CR_NP][16];
static int ready;

#define POLY_MAX 8
#define NCOL 56
typedef struct {
    cr_inst_t in;
    uint8_t user[CR_USER_BYTES];
    float buf[2 * CR_INST_FRAMES];
    int report;                                 /* after a new patch: the keys still to report (mpc_engine_changed) */
    uint32_t file[2];                           /* the wavetable files the waves play (numbers, 0: the bank) */
    char fpath[2][CR_TABLES_PATH];              /*   ... their paths (kept when missing: the project finds them later) */
    int16_t waves[2][5][CR_WT_N];
    int rkeep;                                  /* RANDOM keeps the tables */
    uint32_t rdepth;                            /* RANDOM's depth, 0..127 (0.16) */
    int list[2], top[2];                        /* 0.17: the wavetable list open, its first row's item */
    int wt[2];                                  /* w1wt / w2wt as last reported (-1: not yet) */
    /* 0.18: polyphony. Voice 0 is the instance's own synth; with the arp off and VOICES above MONO the notes are
     * spread over the voices (each the whole synth but its effects, voice_only), summed, then the effects once
     * (fxs). With the arp on, or MONO, the instance plays as before. */
    int nvoice;                                 /* VOICES: 1 (MONO), 2, 4, 6, 8 */
    int poly;                                   /* the poly path in use */
    cr_synth_t vox[POLY_MAX - 1];               /* voices 1.. (voice 0: in.syn) */
    int16_t *vmem;                              /* their memory (their filters' combs) */
    cr_synth_t fxs;                             /* the effects after the sum */
    int16_t fxmem[CR_SYN_MEM];
    cr_patch_t vpat;                            /* the patch the voices have */
    uint8_t vnote[POLY_MAX];                    /* each voice's note (0xFF: none) */
    uint32_t vage[POLY_MAX], vclock;            /* when each started (the oldest is taken first) */
    int sus;
    uint32_t sus_bits[4];
    float vbuf[2 * CR_INST_FRAMES];
    float carry[2 * CR_CTRL];                   /* 0.23: frames rendered past the last render()'s end (< CR_CTRL) */
    uint32_t ncarry;
    uint32_t sslot;                             /* SAVE TO: a user slot, 64..191 */
    uint8_t col[2][NCOL];                       /* 0.19: a user table's view: its columns as last reported (0xFF: not yet) */
    uint32_t picgen[2], picid[2];               /* 0.20: the 3D picture asked for each wave's file, and which file */
    int tpos[2];                                /* table1 / table2 as last reported (-1: not yet) */
    int shown[2];                               /* the 3D views' bank as last reported (w1shown, w2shown; -1: not yet) */
    uint32_t seed;
} mpc_t;

/* ---- the wavetable files: one numbered list for every instance. 0.21: from the shared VST2 Plugins/Content/
 * Wavetables (beside the plugin folders, as the other Twisted Genetics instruments keep theirs: made on first load),
 * then the plugin's own data/Wavetables (its files show in a folder of their own, "Wavetables") ---- */
static cr_tables_t TABS;
static char TDIR[1024], SDIR[1100];             /* the plugin's own folder; the shared one ("" when there isn't one) */
static int tabs_ready;
#define OWN "Wavetables/"                       /* the own folder's files in the list */
static int tb_namecmp(const void *a, const void *b) { return strcasecmp(*(char *const *)a, *(char *const *)b); }
static void tabs_walk(const char *root, const char *prefix, const char *rel, int depth)
{
    char path[1400], sub[CR_TABLES_PATH], id[CR_TABLES_PATH + 16];
    char *names[512];
    int n = 0, i;
    DIR *d;
    struct dirent *e;
    snprintf(path, sizeof path, rel[0] ? "%s/%s" : "%s", root, rel);
    if (depth > 8 || !(d = opendir(path)))
        return;
    while ((e = readdir(d)) != 0 && n < 512)
        if (e->d_name[0] != '.')
            names[n++] = strdup(e->d_name);
    closedir(d);
    qsort(names, (size_t)n, sizeof names[0], tb_namecmp);  /* new files get their numbers in name order */
    for (i = 0; i < n; i++) {
        struct stat st;
        size_t l = strlen(names[i]);
        snprintf(sub, sizeof sub, rel[0] ? "%s/%s" : "%s%s", rel, names[i]);
        snprintf(path, sizeof path, "%s/%s", root, sub);
        if (!stat(path, &st) && S_ISDIR(st.st_mode))
            tabs_walk(root, prefix, sub, depth + 1);
        else if (l > 4 && !strcasecmp(names[i] + l - 4, ".wav")) {
            snprintf(id, sizeof id, "%s%s", prefix, sub);
            cr_tables_seen(&TABS, id);
        }
        free(names[i]);
    }
}
/* a list path's file on the disk: the shared folder's, else (OWN...) the plugin's own folder's */
static void tab_file(const char *rel, char *out, size_t n)
{
    struct stat st;
    if (SDIR[0]) {
        snprintf(out, n, "%s/%s", SDIR, rel);
        if (!stat(out, &st))
            return;
    }
    if (!strncmp(rel, OWN, strlen(OWN)))
        snprintf(out, n, "%s/%s", TDIR, rel + strlen(OWN));
    else
        snprintf(out, n, "%s/%s", TDIR, rel);   /* (a path from 0.13 - 0.20: the own folder's) */
}
static char DDIR[1024];
static time_t TSCAN;
static void tabs_scan(const char *dir);
static void tabs_rescan(void)                   /* new files in the folder: at most every 20 s */
{
    if (DDIR[0] && time(0) - TSCAN >= 20)
        tabs_scan(DDIR);
}
/* a wave's TABLE FILE value: its file's place by name, 1..; 0: the bank (or a file not on this MPC) */
static int tpos_of(const mpc_t *m, int k)
{
    return cr_tables_present(&TABS, m->file[k]) ? (int)TABS.pos[m->file[k]] + 1 : 0;
}
static void tabs_scan(const char *dir)
{
    char index[1100], buf[4096];
    FILE *f;
    uint32_t n;
    if (!dir)
        return;
    if (dir != DDIR)
        snprintf(DDIR, sizeof DDIR, "%s", dir);
    TSCAN = time(0);
    snprintf(TDIR, sizeof TDIR, "%s/Wavetables", dir);
    mkdir(dir, 0755);                           /* (the official package has no data folder until we make one) */
    mkdir(TDIR, 0755);
    {   /* the shared folder: dir is ".../VST2 Plugins/<plugin folder>/data", so ".../VST2 Plugins/Content/Wavetables" */
        char up[1024], *sl;   /* (SDIR: room for it and "/Content/Wavetables") */
        snprintf(up, sizeof up, "%s", dir);
        SDIR[0] = 0;
        if ((sl = strrchr(up, '/')) != 0 && sl != up) {
            *sl = 0;                            /* the plugin folder */
            if ((sl = strrchr(up, '/')) != 0 && sl != up) {
                struct stat st;
                *sl = 0;                        /* VST2 Plugins */
                snprintf(SDIR, sizeof SDIR, "%s/Content", up);
                mkdir(SDIR, 0755);
                snprintf(SDIR, sizeof SDIR, "%s/Content/Wavetables", up);
                mkdir(SDIR, 0755);
                if (stat(SDIR, &st) || !S_ISDIR(st.st_mode))
                    SDIR[0] = 0;
            }
        }
    }
    snprintf(index, sizeof index, "%s/TableIndex.txt", dir);
    if (!tabs_ready) {
        cr_tables_init(&TABS);
        if ((f = fopen(index, "rb")) != 0) {
            char *t = malloc(1u << 20);
            if (t) {
                n = (uint32_t)fread(t, 1, 1u << 20, f);
                cr_tables_load(&TABS, t, n);
                free(t);
            }
            fclose(f);
        }
        tabs_ready = 1;
    }
    cr_tables_begin(&TABS);
    if (SDIR[0])
        tabs_walk(SDIR, "", "", 0);
    tabs_walk(TDIR, OWN, "", 0);
    cr_tables_done(&TABS);
    if ((n = cr_tables_new_lines(&TABS, buf, sizeof buf)) > 0 && (f = fopen(index, "ab")) != 0) {
        do
            fwrite(buf, 1, n, f);
        while ((n = cr_tables_new_lines(&TABS, buf, sizeof buf)) > 0);
        fclose(f);
    }
}
static uint32_t file_read(void *ctx, uint32_t off, void *buf, uint32_t n)
{
    FILE *f = ctx;
    if (fseek(f, (long)off, SEEK_SET))
        return 0;
    return (uint32_t)fread(buf, 1, n, f);
}
/* wave k plays file id (0: its bank); the path is kept (a missing file plays the bank) */
static void set_file(mpc_t *m, int k, uint32_t id)
{
    static cr_wav_work_t work;
    char path[1400];
    const char *rel = cr_tables_path(&TABS, id);
    FILE *f;
    cr_wav_t w;
    int ok = 0;
    m->file[k] = id;                            /* kept as set (a number not on this MPC shows MISSING) */
    snprintf(m->fpath[k], sizeof m->fpath[k], "%s", rel ? rel : "");
    if (rel && cr_tables_present(&TABS, id)) {
        tab_file(rel, path, sizeof path);
        if ((f = fopen(path, "rb")) != 0) {
            fseek(f, 0, SEEK_END);
            ok = cr_wav_open(&w, file_read, f, (uint32_t)ftell(f)) && cr_wav_bank(&w, 0, m->waves[k], &work);
            fclose(f);
        }
    }
    cr_inst_file_table(&m->in, (uint32_t)k, ok ? (const int16_t (*)[CR_WT_N])m->waves[k] : 0);
    if (ok && DDIR[0] && m->picid[k] != id) {   /* 0.20: its 3D picture, drawn into the skin (cr_mpc_pic.h) */
        m->picgen[k] = pic_request(DDIR, k, (const int16_t (*)[CR_WT_N])m->waves[k]);
        m->picid[k] = id;
    }
}
/* what wave k's 3D view shows (the skin's w<k>shown): 0 a user bank or a wavetable file, else factory bank + 1 */
static int shown_of(const mpc_t *m, int k)
{
    uint32_t b = cr_bank_of(m->in.p.p[k ? CR_W2BANK : CR_W1BANK], k);
    if (m->in.file[k])                          /* a file: in 3D once its picture is written, else its columns */
        return m->picid[k] == m->file[k] && pic_done(k, m->picgen[k]) ? (k ? (int)CR_NBANK : (int)CR_BANK_NOISE) + 1 : 0;
    return b >= CR_NBANK ? 0 : (int)b + 1;
}
/* ---- 0.17: each oscillator's wavetable list: its factory banks (8, or 9 with sine / noise on OSC B), then the
 * files in data/Wavetables in folder order (by path: a folder's files together). One place in it, w<n>wt. ---- */
#define NROW 8
static int nfac(int k) { return k ? (int)CR_NBANK : (int)CR_BANK_NOISE; }
static int wt_count(int k) { return nfac(k) + (int)TABS.nsorted; }
static int wt_of(const mpc_t *m, int k)        /* where the oscillator is in its list */
{
    uint32_t b;
    if (cr_tables_present(&TABS, m->file[k]))
        return nfac(k) + (int)TABS.pos[m->file[k]];
    b = cr_bank_of(m->in.p.p[k ? CR_W2BANK : CR_W1BANK], k);
    return (int)b < nfac(k) ? (int)b : 0;      /* (a user bank from an older patch: shown as the first) */
}
static void wt_name(const mpc_t *m, int k, int i, char *b, int n)   /* "ANALOGUE", "Basses / Growl" */
{
    const char *p;
    int j = 0;
    if (i < 0 || i >= wt_count(k)) {
        b[0] = 0;
        return;
    }
    if (i < nfac(k)) {
        snprintf(b, (size_t)n, "%s", CR_BANK_NAME[i]);
        return;
    }
    p = cr_tables_path(&TABS, cr_tables_at(&TABS, (uint32_t)(i - nfac(k))));
    for (; p && *p && j < n - 4; p++) {         /* the folder's '/' spaced out; ".wav" dropped */
        if (*p == '/') {
            b[j++] = ' ';
            b[j++] = '/';
            b[j++] = ' ';
        } else
            b[j++] = *p;
    }
    b[j] = 0;
    if (j > 4 && !strcasecmp(b + j - 4, ".wav"))
        b[j - 4] = 0;
    (void)m;
}
static void wt_follow(mpc_t *m, int k)          /* the list's window keeps the oscillator's table in sight */
{
    int i = wt_of(m, k), n = wt_count(k);
    if (i < m->top[k])
        m->top[k] = i;
    if (i >= m->top[k] + NROW)
        m->top[k] = i - NROW + 1;
    if (m->top[k] > n - NROW)
        m->top[k] = n - NROW;
    if (m->top[k] < 0)
        m->top[k] = 0;
}
static void wt_set(mpc_t *m, int k, int i)      /* the oscillator plays its list's item i */
{
    int n = wt_count(k);
    i = i < 0 ? 0 : i >= n ? n - 1 : i;
    if (i < nfac(k)) {
        if (m->file[k] || m->fpath[k][0])
            set_file(m, k, 0);
        cr_inst_param(&m->in, k ? CR_W2BANK : CR_W1BANK, cr_bank_val((uint32_t)i, k));
    } else
        set_file(m, k, cr_tables_at(&TABS, (uint32_t)(i - nfac(k))));
    wt_follow(m, k);
}

/* ---- 0.19: a user table's view: the wave at WT POS (its five waves morphed), as 56 columns of 0..32 ---- */
static const int16_t (*user_waves(const mpc_t *m, int k))[CR_WT_N]
{
    uint32_t b;
    if (m->in.file[k] && cr_tables_present(&TABS, m->file[k]))
        return (const int16_t (*)[CR_WT_N])m->waves[k];
    b = cr_bank_of(m->in.p.p[k ? CR_W2BANK : CR_W1BANK], k);
    if (b >= CR_NBANK && b < CR_NBANK + CR_NUBANK) {
        const cr_ubank_t *u = cr_user_bank(m->user, b - CR_NBANK);
        if (u)
            return (const int16_t (*)[CR_WT_N])u->w;
    }
    return 0;
}
static uint8_t view_col(const mpc_t *m, int k, int c)
{
    const int16_t (*w)[CR_WT_N] = user_waves(m, k);
    float pos = (float)m->in.p.p[k ? CR_W2POS : CR_W1POS] / 127.f * 4.f, f, v;
    int a = pos >= 4.f ? 3 : (int)pos, i = (c * CR_WT_N + CR_WT_N / 2) / NCOL;
    if (!w)
        return 16;
    f = pos - (float)a;
    v = ((float)w[a][i] + ((float)w[a + 1][i] - (float)w[a][i]) * f) / 26000.f;
    v = v > 1.f ? 1.f : v < -1.f ? -1.f : v;
    return (uint8_t)(16.f + v * 16.f + (v < 0.f ? -0.5f : 0.5f));
}

/* ---- 0.18: polyphony ---- */
static void all_off(mpc_t *m);
static const int VOICES[5] = {1, 2, 4, 6, 8};
static cr_synth_t *voice(mpc_t *m, int v) { return v ? &m->vox[v - 1] : &m->in.syn; }
static int poly_on(const mpc_t *m) { return m->nvoice > 1 && m->in.p.p[CR_ARP] < 64u; }
static void poly_mode(mpc_t *m, int on)         /* switch the path: every note off, the voices set for it */
{
    int v;
    if (on == m->poly)
        return;
    all_off(m);
    for (v = 0; v < POLY_MAX; v++) {
        cr_synth_all_off(voice(m, v));
        voice(m, v)->voice_only = (uint8_t)on;
        m->vnote[v] = 0xFF;
    }
    m->sus = 0;
    memset(m->sus_bits, 0, sizeof m->sus_bits);
    m->poly = on;
}
static void poly_note(mpc_t *m, uint32_t n, uint32_t vel)
{
    int v, best = -1;
    n &= 0x7Fu;
    if (!vel) {
        if (m->sus) {
            m->sus_bits[n >> 5] |= 1u << (n & 31u);
            return;
        }
        for (v = 0; v < m->nvoice; v++)
            if (m->vnote[v] == n) {
                cr_synth_off(voice(m, v), n);
                m->vnote[v] = 0xFF;
            }
        return;
    }
    m->sus_bits[n >> 5] &= ~(1u << (n & 31u));
    for (v = 0; v < m->nvoice; v++)              /* the same note again: its voice */
        if (m->vnote[v] == n)
            best = v;
    for (v = 0; best < 0 && v < m->nvoice; v++)   /* a silent voice */
        if (m->vnote[v] == 0xFF && !voice(m, v)->env[1].st)
            best = v;
    for (v = 0; best < 0 && v < m->nvoice; v++)   /* else the oldest released one, else the oldest */
        if (m->vnote[v] == 0xFF && (best < 0 || m->vage[v] < m->vage[best]))
            best = v;
    for (v = 0; v < m->nvoice; v++)
        if (best < 0 || (m->vnote[best] != 0xFF && m->vage[v] < m->vage[best]))
            best = v;
    if (m->vnote[best] != 0xFF && m->vnote[best] != n)
        cr_synth_all_off(voice(m, best));         /* stolen: a new note, no glide from the old one */
    voice(m, best)->nheld = 0;
    cr_synth_on(voice(m, best), n, vel);
    m->vnote[best] = (uint8_t)n;
    m->vage[best] = ++m->vclock;
}
static void all_off(mpc_t *m)
{
    int v;
    cr_inst_all_off(&m->in);
    for (v = 1; v < POLY_MAX; v++)
        cr_synth_all_off(voice(m, v));
    memset(m->vnote, 0xFF, sizeof m->vnote);
    m->sus = 0;
    memset(m->sus_bits, 0, sizeof m->sus_bits);
}
/* the voices follow the instance: its patch, banks, controllers, bend and tempo */
static void poly_sync(mpc_t *m)
{
    int v, ch = memcmp(&m->vpat, &m->in.p, sizeof m->vpat) != 0;
    if (ch)
        m->vpat = m->in.p;
    for (v = 1; v < m->nvoice; v++) {
        cr_synth_t *s = voice(m, v), *o = &m->in.syn;
        if (ch)
            cr_synth_patch(s, &m->in.p);
        cr_synth_tables(s, o->t1, o->t2, (int)o->noise2);
        s->modw = o->modw;
        s->expr = o->expr;
        s->aftt = o->aftt;
        s->bend = o->bend;
        s->tempo = o->tempo;
    }
    if (ch)
        cr_synth_patch(&m->fxs, &m->in.p);
    m->fxs.modw = m->in.syn.modw;
    m->fxs.expr = m->in.syn.expr;
    m->fxs.aftt = m->in.syn.aftt;
    m->fxs.tempo = m->in.syn.tempo;
}

/* ---- the presets as the MPC lists them (cr_mpc_slots.h) ---- */
static int slot_get(mpc_t *m, uint32_t slot, cr_patch_t *out)
{
    if (slot < CR_NPRESET)
        return cr_preset_get(m->user, slot, out);
    memcpy(out, CR_LIBRARY[(slot - CR_NPRESET) % CR_NLIB], CR_PATCH_BYTES);
    (void)cr_patch_check(out);
    return 1;
}
static void bank_label(uint32_t bank, char *b)      /* "3", "U12", "B16" */
{
    if (bank < CR_NFACTORY / 8u)
        sprintf(b, "%u", (unsigned)(bank + 1u) & 0xFFu);
    else if (bank < CR_NPRESET / 8u)
        sprintf(b, "U%u", (unsigned)(bank - CR_NFACTORY / 8u + 1u) & 0xFFu);
    else
        sprintf(b, "%c%u", "BSPL"[(bank - CR_NPRESET / 8u) / MPC_SETBANKS % CR_LIB_SETS],
                (unsigned)((bank - CR_NPRESET / 8u) % MPC_SETBANKS + 1u) & 0xFFu);
}
static void slot_label(uint32_t slot, char *b)
{
    uint32_t place, bank = mpc_bank_of(slot, &place);
    bank_label(bank, b);
    sprintf(b + strlen(b), "-%u", (unsigned)(place + 1u) & 0xFFu);
}
static void slot_load(mpc_t *m, uint32_t slot)      /* reported by mpc_engine_changed */
{
    cr_patch_t t;
    if (slot >= MPC_NSLOT || slot == m->in.cur)
        return;
    all_off(m);
    (void)slot_get(m, slot, &t);
    m->in.cur = (uint16_t)slot;
    m->in.dirty = 0;
    cr_inst_use(&m->in, &t);
}

/* SAVE: the working patch into user slot m->sslot, and the user file written back */
static char UFILE[1100];
static void save_slot(mpc_t *m)
{
    uint32_t slot = m->sslot < CR_NFACTORY ? CR_NFACTORY : m->sslot % CR_NPRESET;
    FILE *f;
    cr_patch_t p = m->in.p;
    p.magic = CR_PATCH_MAGIC;
    p.ver = CR_PATCH_VER;
    memcpy(m->user + CR_FL_PRESETS + (slot - CR_NFACTORY) * CR_PATCH_BYTES, &p, CR_PATCH_BYTES);
    if (UFILE[0] && (f = fopen(UFILE, "wb")) != 0) {
        fwrite(m->user, 1, CR_USER_BYTES, f);
        fclose(f);
    }
    m->in.cur = (uint16_t)slot;
    m->in.dirty = 0;
    m->report = 3 + CR_NP + 2;                  /* the preset's place and name moved */
}

static int saved_slot(void *ctx, uint32_t slot) { return cr_user_saved(((mpc_t *)ctx)->user, slot); }
static void random_patch(mpc_t *m)
{
    cr_patch_t t;
    uint32_t k;
    if (!m->seed)
        m->seed = (uint32_t)time(0) * 2654435761u + (uint32_t)(uintptr_t)m;
    (void)cr_preset_get(m->user, cr_rand_slot(&m->seed, saved_slot, m), &t);
    cr_patch_random(&t, &m->in.p, &m->seed, m->rkeep ? CR_RAND_KEEP_TABLES : 0u, m->rdepth, 0u);
    all_off(m);
    cr_inst_use(&m->in, &t);
    m->in.dirty = 1;
    if (!m->rkeep)                              /* as the Tracker: half the time one of your files, else the bank */
        for (k = 0; k < 2u; k++)
            set_file(m, (int)k, cr_rand(&m->seed) % 2u ? cr_tables_random(&TABS, &m->seed) : 0u);
    m->report = 3 + CR_NP + 2;                  /* every value moved */
}

static void tables(void)
{
    uint32_t i;
    if (ready)
        return;
    for (i = 0; i < CR_NP; i++) {
        mpc_list(i, &LISTS[i]);
        mpc_key(CR_KEY[i], KEYS[i]);
    }
    ready = 1;
}
static int param_of(const char *key)
{
    uint32_t i;
    for (i = 0; i < CR_NP; i++)
        if (!strcmp(KEYS[i], key))
            return (int)i;
    return -1;
}
static const char *uname(void *ctx, uint32_t u)
{
    const cr_ubank_t *b = cr_user_bank(((mpc_t *)ctx)->user, u);
    return b ? b->name : "";                    /* empty: "USER 3", the list's own name */
}

/* 0.26: the data folder on the card. SXL on the MPC Sample runs a plugin from a folder in RAM where each file is a link
 * to the card's: a new file made there (the first SAVE) would be gone at power-off. data/README.txt, which the package
 * carries, shows where its link points; anywhere else it is a plain file and dir is kept. */
static const char *card_dir(const char *dir, char *out, size_t n)
{
    char path[1100], *real, *sl;
    struct stat st;
    if (!dir)
        return dir;
    snprintf(path, sizeof path, "%s/README.txt", dir);
    if (lstat(path, &st) || !S_ISLNK(st.st_mode) || !(real = realpath(path, 0)))
        return dir;
    if ((sl = strrchr(real, '/')) != 0 && sl != real && (size_t)(sl - real) < n) {
        *sl = 0;
        strcpy(out, real);
        dir = out;
    }
    free(real);
    return dir;
}
static void *create(const char *dir)
{
    char card[900];
    mpc_t *m = calloc(1, sizeof *m);
    char path[1024];
    FILE *f;
    int k;
    if (!m)
        return 0;
    dir = card_dir(dir, card, sizeof card);
    tables();
    memset(m->user, 0xFF, sizeof m->user);
    if (dir) {
        snprintf(path, sizeof path, "%s/Crafty Synth.user", dir);
        snprintf(UFILE, sizeof UFILE, "%s", path);
        if ((f = fopen(path, "rb")) != 0) {
            if (fread(m->user, 1, sizeof m->user, f) != sizeof m->user)
                memset(m->user, 0xFF, sizeof m->user);
            fclose(f);
        }
    }
    cr_inst_init(&m->in);
    cr_inst_set_user(&m->in, m->user);
    (void)cr_inst_take_patch_changed(&m->in);
    tabs_scan(dir);
    m->shown[0] = m->shown[1] = -1;
    m->tpos[0] = m->tpos[1] = -1;
    m->rdepth = 32u;
    m->wt[0] = m->wt[1] = -1;
    memset(m->col, 0xFF, sizeof m->col);
    m->nvoice = 8;                              /* 0.18: polyphonic unless VOICES is MONO (or the arp is on) */
    m->sslot = CR_NFACTORY;
    memset(m->vnote, 0xFF, sizeof m->vnote);
    m->vmem = calloc((size_t)(POLY_MAX - 1) * CR_SYN_MEM, sizeof *m->vmem);
    for (k = 0; m->vmem && k < POLY_MAX - 1; k++) {
        cr_synth_init(&m->vox[k], m->vmem + (size_t)k * CR_SYN_MEM);
        m->vox[k].voice_only = 1;
    }
    if (!m->vmem)
        m->nvoice = 1;
    cr_synth_init(&m->fxs, m->fxmem);
    m->vpat.magic = 0;
    return m;
}
static void destroy(void *p)
{
    if (p)
        free(((mpc_t *)p)->vmem);
    free(p);
}

static void midi(void *p, const uint8_t *msg, int len)
{
    mpc_t *m = p;
    uint32_t t;
    if (len <= 0 || msg[0] == 0xF0)
        return;
    t = msg[0] & 0xF0u;
    if (poly_on(m)) {                           /* polyphonic: the notes and the sustain pedal are the voices' */
        poly_mode(m, 1);
        if (len >= 3 && (t == 0x90u || t == 0x80u)) {
            uint32_t v = t == 0x90u ? msg[2] & 0x7Fu : 0u;
            poly_note(m, msg[1], v ? (m->in.g.velo ? v : 100u) : 0u);
            return;
        }
        if (len >= 3 && t == 0xB0u && msg[1] == 64u) {
            m->sus = msg[2] >= 64u;
            if (!m->sus) {
                uint32_t n;
                for (n = 0; n < 128u; n++)
                    if (m->sus_bits[n >> 5] & (1u << (n & 31u)))
                        poly_note(m, n, 0);
                memset(m->sus_bits, 0, sizeof m->sus_bits);
            }
            return;
        }
    } else
        poly_mode(m, 0);
    cr_inst_midi(&m->in, msg, (uint32_t)len);
}

/* the state: "CRS1" then the preset (4 hex), dirty (2), the patch (256 hex); 0.13: "|" and each wave's wavetable
 * file's path ("" = the bank), "|" between */
static void state_get(mpc_t *m, char *b, int n)
{
    static const char H[] = "0123456789abcdef";
    const uint8_t *pt = (const uint8_t *)&m->in.p;
    int k = 0;
    uint32_t i;
    if (n < 4 + 6 + 2 * (int)CR_PATCH_BYTES + 3 + 2 * (int)CR_TABLES_PATH)
        return;
    memcpy(b, "CRS1", 4);
    k = 4;
    k += sprintf(b + k, "%04x%02x", m->in.cur, m->in.dirty);
    for (i = 0; i < CR_PATCH_BYTES; i++) {
        b[k++] = H[pt[i] >> 4];
        b[k++] = H[pt[i] & 15];
    }
    b[k] = 0;
    if (m->fpath[0][0] || m->fpath[1][0])
        sprintf(b + k, "|%s|%s", m->fpath[0], m->fpath[1]);
}
static int hex(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }
static void state_set(mpc_t *m, const char *s)
{
    cr_patch_t pt;
    uint8_t *b = (uint8_t *)&pt;
    unsigned cur = 0, dirty = 0;
    uint32_t i;
    if (strlen(s) < 10 + 2 * CR_PATCH_BYTES || memcmp(s, "CRS1", 4) || sscanf(s + 4, "%4x%2x", &cur, &dirty) != 2)
        return;
    for (i = 0; i < CR_PATCH_BYTES; i++) {
        int a = hex(s[10 + 2 * i]), c = hex(s[11 + 2 * i]);
        if (a < 0 || c < 0)
            return;
        b[i] = (uint8_t)(a << 4 | c);
    }
    if (cr_patch_check(&pt))
        return;
    all_off(m);
    cr_inst_use(&m->in, &pt);
    m->in.cur = (uint16_t)(cur % MPC_NSLOT);
    m->in.dirty = (uint8_t)(dirty != 0);
    (void)cr_inst_take_patch_changed(&m->in);
    {   /* 0.13: the wavetable files, by path (their numbers may differ on another MPC) */
        const char *p = s + 10 + 2 * CR_PATCH_BYTES;
        int k;
        for (k = 0; k < 2; k++) {
            char rel[CR_TABLES_PATH];
            size_t l = 0;
            if (*p == '|')
                for (p++; *p && *p != '|' && l < sizeof rel - 1u; p++)
                    rel[l++] = *p;
            rel[l] = 0;
            if (l) {
                uint32_t id = cr_tables_find(&TABS, rel);
                if (!id || !cr_tables_present(&TABS, id)) {   /* a 0.13 - 0.20 project: the own folder's file */
                    char own[CR_TABLES_PATH + 16];
                    snprintf(own, sizeof own, OWN "%s", rel);
                    if (cr_tables_present(&TABS, cr_tables_find(&TABS, own)))
                        id = cr_tables_find(&TABS, own);
                }
                set_file(m, k, id);
                if (!id)                        /* not in this index: kept, plays the bank */
                    snprintf(m->fpath[k], sizeof m->fpath[k], "%s", rel);
            } else if (m->file[k] || m->fpath[k][0])
                set_file(m, k, 0);
        }
    }
}

static void set_param(void *p, const char *key, const char *val)
{
    mpc_t *m = p;
    int id;
    if (!strcmp(key, "state")) {
        state_set(m, val);
        return;
    }
    if (!strcmp(key, "pbank") || !strcmp(key, "pslot")) {   /* bank 0..87 x slot 1..8 */
        int v = (int)(atof(val) + 0.5), b, s;
        uint32_t place;
        b = (int)mpc_bank_of(m->in.cur, &place);
        s = (int)place;
        if (key[1] == 'b')
            b = v < 0 ? 0 : v > (int)MPC_NBANK - 1 ? (int)MPC_NBANK - 1 : v;
        else
            s = v < 1 ? 0 : v > 8 ? 7 : v - 1;
        slot_load(m, mpc_slot_at((uint32_t)b, (uint32_t)s));
        return;
    }
    if (!strcmp(key, "table1") || !strcmp(key, "table2")) {
        int v = (int)(atof(val) + 0.5), k = key[5] - '1';
        if (v < 0 || v > (int)CR_TABLES_MAX || v == tpos_of(m, k))
            return;
        if (v > (int)TABS.nsorted)              /* past the last file: the last one */
            v = (int)TABS.nsorted;
        set_file(m, k, v ? cr_tables_at(&TABS, (uint32_t)v - 1u) : 0u);
        tabs_rescan();                          /* files added since: their places (reported if this one's moved) */
        return;
    }
    if ((key[0] == 'w' && (key[1] == '1' || key[1] == '2')) && !strncmp(key + 2, "wt", 2)) {   /* the wavetable list */
        int k = key[1] - '1', v = (int)(atof(val) + 0.5);
        if (!key[4]) {                          /* w<n>wt: the dial */
            if (v != wt_of(m, k))
                wt_set(m, k, v);
            tabs_rescan();
        } else if (atof(val) > 0.5)             /* the box's arrows */
            wt_set(m, k, wt_of(m, k) + (!strcmp(key + 4, "_next") ? 1 : -1));
        return;
    }
    if (key[0] == 'w' && (key[1] == '1' || key[1] == '2') && !strcmp(key + 2, "list")) {
        int k = key[1] - '1';
        m->list[k] = atoi(val) == 1;
        if (m->list[k]) {
            tabs_rescan();
            wt_follow(m, k);
        }
        return;
    }
    if (key[0] == 'w' && (key[1] == '1' || key[1] == '2') && !strncmp(key + 2, "row_", 4)) {   /* a row tapped */
        int k = key[1] - '1', r = atoi(key + 6);
        if (atof(val) > 0.5 && r >= 1 && r <= NROW && m->top[k] + r - 1 < wt_count(k))
            wt_set(m, k, m->top[k] + r - 1);
        return;
    }
    if (!strcmp(key, "random")) {               /* a trigger: it springs back to 0 */
        if (atof(val) > 0.5)
            random_patch(m);
        return;
    }
    if (!strcmp(key, "rkeep")) {
        m->rkeep = atoi(val) == 1;
        return;
    }
    if (!strcmp(key, "voices")) {               /* 0.18: MONO, 2, 4, 6, 8 */
        int i = atoi(val), nv = VOICES[i < 0 ? 0 : i > 4 ? 4 : i];
        if (!m->vmem)
            nv = 1;
        if (nv != m->nvoice) {
            all_off(m);
            m->nvoice = nv;
        }
        return;
    }
    if (!strcmp(key, "sslot")) {                /* SAVE TO: U1-1 .. U16-8 */
        int v = (int)(atof(val) + 0.5);
        m->sslot = CR_NFACTORY + (uint32_t)(v < 0 ? 0 : v > (int)CR_NUSER - 1 ? (int)CR_NUSER - 1 : v);
        return;
    }
    if (!strcmp(key, "ssave")) {                /* a trigger */
        if (atof(val) > 0.5)
            save_slot(m);
        return;
    }
    if (!strcmp(key, "rdepth")) {
        int v = (int)(atof(val) + 0.5);
        m->rdepth = (uint32_t)(v < 0 ? 0 : v > 127 ? 127 : v);
        return;
    }
    if (!strcmp(key, "preset")) {
        int n = (int)(atof(val) + 0.5);
        if (n >= 0)
            slot_load(m, (uint32_t)n);
        return;
    }
    if ((id = param_of(key)) < 0)
        return;
    if (LISTS[id].n) {
        int i = atoi(val);
        if (i >= 0 && i < LISTS[id].n)
            cr_inst_param(&m->in, (uint32_t)id, LISTS[id].rep[i]);
    } else {
        int v = (int)(atof(val) + 0.5);         /* a knob: 0..127, rounded */
        cr_inst_param(&m->in, (uint32_t)id, (uint32_t)(v < 0 ? 0 : v > 127 ? 127 : v));
    }
}

static int get_param(void *p, const char *key, char *buf, int n)
{
    mpc_t *m = p;
    const char *us;
    int id;
    if (!strcmp(key, "state")) {
        state_get(m, buf, n);
        return (int)strlen(buf);
    }
    if (!strcmp(key, "preset"))
        return snprintf(buf, (size_t)n, "%d", m->in.cur);
    if (!strcmp(key, "table1") || !strcmp(key, "table2"))
        return snprintf(buf, (size_t)n, "%d", tpos_of(m, key[5] - '1'));
    if (!strcmp(key, "table1_display") || !strcmp(key, "table2_display")) {   /* "GROWL", "BANK", "MISSING" */
        int k = key[5] - '1';
        char lab[64];
        if (!m->file[k] && !m->fpath[k][0])
            return snprintf(buf, (size_t)n, "BANK");
        if (!m->file[k] || !cr_tables_present(&TABS, m->file[k]))
            return snprintf(buf, (size_t)n, "MISSING");
        cr_tables_label(&TABS, m->file[k], lab, sizeof lab);
        return snprintf(buf, (size_t)n, "%s", lab);
    }
    if (!strcmp(key, "random"))
        return snprintf(buf, (size_t)n, "0");
    if (key[0] == 'w' && (key[1] == '1' || key[1] == '2')) {   /* the wavetable list */
        int k = key[1] - '1';
        if (!strcmp(key + 2, "wt"))
            return snprintf(buf, (size_t)n, "%d", wt_of(m, k));
        if (!strcmp(key + 2, "wt_display")) {
            if (m->fpath[k][0] && !cr_tables_present(&TABS, m->file[k]))
                return snprintf(buf, (size_t)n, "MISSING FILE");
            wt_name(m, k, wt_of(m, k), buf, n);
            return (int)strlen(buf);
        }
        if (!strcmp(key + 2, "wt_prev") || !strcmp(key + 2, "wt_next"))
            return snprintf(buf, (size_t)n, "0");
        if (!strcmp(key + 2, "list"))
            return snprintf(buf, (size_t)n, "%d", m->list[k]);
        if (!strncmp(key + 2, "row_", 4)) {
            int r = atoi(key + 6), i = m->top[k] + r - 1;
            if (strstr(key, "_on"))
                return snprintf(buf, (size_t)n, "%d", i == wt_of(m, k) ? 1 : 0);
            wt_name(m, k, i, buf, n);           /* (its text, also as "_display") */
            return (int)strlen(buf);
        }
    }
    if (!strcmp(key, "w1shown") || !strcmp(key, "w2shown"))
        return snprintf(buf, (size_t)n, "%d", shown_of(m, key[1] - '1'));
    if (!strcmp(key, "rkeep"))
        return snprintf(buf, (size_t)n, "%d", m->rkeep);
    if (!strcmp(key, "voices")) {
        int i;
        for (i = 0; i < 4 && VOICES[i] < m->nvoice; i++)
            ;
        return snprintf(buf, (size_t)n, "%d", i);
    }
    if (!strcmp(key, "ssave"))
        return snprintf(buf, (size_t)n, "0");
    if (key[0] == 'w' && (key[1] == '1' || key[1] == '2') && key[2] == 'c' && key[3] == '_') {   /* a view column */
        int k = key[1] - '1', c = atoi(key + 4) - 1;
        return snprintf(buf, (size_t)n, "%d", c >= 0 && c < NCOL ? (int)view_col(m, k, c) : 16);
    }
    if (!strcmp(key, "sslot"))
        return snprintf(buf, (size_t)n, "%u", (unsigned)(m->sslot - CR_NFACTORY));
    if (!strcmp(key, "sslot_display")) {        /* "U1-1 MY SAW", "U1-2 (EMPTY)" */
        char lab[8];
        cr_patch_t pt;
        cr_preset_label(m->sslot, lab);
        if (cr_preset_get(m->user, m->sslot, &pt))
            return snprintf(buf, (size_t)n, "%s %s", lab, pt.name);
        return snprintf(buf, (size_t)n, "%s EMPTY", lab);
    }
    if (!strcmp(key, "rdepth"))
        return snprintf(buf, (size_t)n, "%u", (unsigned)m->rdepth);
    if (!strcmp(key, "rdepth_display"))
        return snprintf(buf, (size_t)n, "%u%%", (unsigned)((m->rdepth * 100u + 63u) / 127u));
    if (!strcmp(key, "pbank") || !strcmp(key, "pslot")) {
        uint32_t place, b = mpc_bank_of(m->in.cur, &place);
        return snprintf(buf, (size_t)n, "%u", (unsigned)(key[1] == 'b' ? b : place + 1u));
    }
    if (!strcmp(key, "pbank_display")) {        /* "3" (factory bank 3), "U12" (user bank 12), "B4" (the library's bass) */
        char lab[16];
        uint32_t place;
        bank_label(mpc_bank_of(m->in.cur, &place), lab);
        return snprintf(buf, (size_t)n, "%s", lab);
    }
    if (!strncmp(key, "preset:", 7) || !strcmp(key, "preset_display")) {   /* "U1-1 MY SAW" */
        int s = key[6] == ':' ? atoi(key + 7) : m->in.cur;
        char lab[24];
        cr_patch_t pt;
        int real;
        if (s < 0 || s >= (int)MPC_NSLOT)
            return 0;
        slot_label((uint32_t)s, lab);
        real = slot_get(m, (uint32_t)s, &pt);
        return snprintf(buf, (size_t)n, "%s %s", lab, real ? pt.name : "(empty)");
    }
    us = strstr(key, "_display");
    if (us && !us[8]) {                         /* a value as the FM-1 shows it */
        char k[24];
        size_t kl = (size_t)(us - key);
        if (kl >= sizeof k)
            return 0;
        memcpy(k, key, kl);
        k[kl] = 0;
        if ((id = param_of(k)) < 0)
            return 0;
        cr_param_text(&m->in.p, (uint32_t)id, buf, 1, uname, m);
        return (int)strlen(buf);
    }
    if ((id = param_of(key)) < 0)
        return 0;
    if (LISTS[id].n)
        return snprintf(buf, (size_t)n, "%d", LISTS[id].of[m->in.p.p[id]]);
    return snprintf(buf, (size_t)n, "%d", m->in.p.p[id]);
}

/* 0.23: SAMPLE_ACCURATE asks for any count from 1 to 128 frames (the block split at its MIDI). The engine steps its
 * envelopes and LFOs every CR_CTRL frames, a whole step each time it is asked for one, so a block that isn't a whole
 * number of steps ran them fast: each split moved the modulation on by up to 3 frames. It now always renders whole
 * steps and keeps the frames past the end for the next call; an event lands within 3 frames (68 us) of its place */
static void render_steps(mpc_t *m, uint32_t frames)
{
    int i;
    poly_mode(m, poly_on(m));
    cr_inst_render(&m->in, m->buf, frames);    /* (polyphonic: voice 0, dry) */
    if (m->poly) {
        int v;
        poly_sync(m);
        for (v = 1; v < m->nvoice; v++) {
            if (m->vnote[v] == 0xFF && !voice(m, v)->env[1].st)
                continue;                       /* silent: nothing to add */
            cr_synth_render(voice(m, v), m->vbuf, frames);
            for (i = 0; i < 2 * (int)frames; i++)
                m->buf[i] += m->vbuf[i];
        }
        cr_synth_fx(&m->fxs, m->buf, frames);
    }
}

static int16_t s16(float v)
{
    float x = v * 32767.f;
    return (int16_t)(x > 32767.f ? 32767 : x < -32768.f ? -32768 : (int)x);
}

static void render(void *p, int16_t *out, int frames)
{
    mpc_t *m = p;
    uint32_t i, n, from, need, len;
    if (frames > (int)CR_INST_FRAMES)
        frames = (int)CR_INST_FRAMES;
    if (frames <= 0)
        return;
    n = (uint32_t)frames;
    from = m->ncarry < n ? m->ncarry : n;       /* first what the last call rendered ahead */
    for (i = 0; i < 2 * from; i++)
        out[i] = s16(m->carry[i]);
    for (i = 0; i < 2 * (m->ncarry - from); i++)
        m->carry[i] = m->carry[i + 2 * from];
    m->ncarry -= from;
    need = n - from;
    if (!need)
        return;
    len = (need + CR_CTRL - 1) / CR_CTRL * CR_CTRL;   /* (<= 128: a whole number of steps) */
    render_steps(m, len);
    for (i = 0; i < 2 * need; i++)
        out[2 * from + i] = s16(m->buf[i]);
    m->ncarry = len - need;
    for (i = 0; i < 2 * m->ncarry; i++)
        m->carry[i] = m->buf[2 * need + i];
}

static void song_pos(void *p, double ppq, double bpm, int playing, int frames)
{
    (void)frames;
    cr_inst_transport(&((mpc_t *)p)->in, ppq, (float)bpm, playing);
}

/* a parameter changed from inside (a MIDI CC on the track, a program change): the MPC's screen follows */
int mpc_engine_changed(void *p, char *key, int len)
{
    static const char *const PK[3] = {"preset", "pbank", "pslot"};
    mpc_t *m = p;
    uint32_t id;
    int k;
    if (cr_inst_take_patch_changed(&m->in))
        m->report = 3 + CR_NP + 2;              /* a new patch: every value moved */
    if (m->report > 0) {                        /* (after RANDOM, the two table files too) */
        int k = 3 + (int)CR_NP + 2 - m->report--;
        snprintf(key, (size_t)len, "%s", k < 3 ? PK[k] : k < 3 + (int)CR_NP ? KEYS[k - 3] : k == 3 + (int)CR_NP ? "table1" : "table2");
        return 1;
    }
    for (k = 0; k < 2; k++)                     /* the wavetable list's place (a bank, a file, new files) */
        if (wt_of(m, k) != m->wt[k]) {
            m->wt[k] = wt_of(m, k);
            wt_follow(m, k);
            snprintf(key, (size_t)len, "w%dwt", k + 1);
            return 1;
        }
    for (k = 0; k < 2; k++)                     /* a file's place by name moved (new files in the folder) */
        if (tpos_of(m, k) != m->tpos[k]) {
            m->tpos[k] = tpos_of(m, k);
            snprintf(key, (size_t)len, "table%d", k + 1);
            return 1;
        }
    for (k = 0; k < 2; k++)                     /* a user table's view: the columns that moved */
        if (!shown_of(m, k)) {
            int c;
            for (c = 0; c < NCOL; c++) {
                uint8_t v = view_col(m, k, c);
                if (v != m->col[k][c]) {
                    m->col[k][c] = v;
                    snprintf(key, (size_t)len, "w%dc_%d", k + 1, c + 1);
                    return 1;
                }
            }
        }
    for (k = 0; k < 2; k++) {                   /* the 3D views follow the bank (or file) that plays */
        int s = shown_of(m, k);
        if (s != m->shown[k]) {
            m->shown[k] = s;
            snprintf(key, (size_t)len, "w%dshown", k + 1);
            return 1;
        }
    }
    if ((id = cr_inst_take_changed(&m->in)) == 0)
        return 0;
    snprintf(key, (size_t)len, "%s", KEYS[id - 1u]);
    return 1;
}

static const mpc_engine_t ENGINE = {create, destroy, midi, set_param, get_param, render, 0, song_pos};
const mpc_engine_t *mpc_engine(void) { return &ENGINE; }
