/* SPDX-License-Identifier: GPL-3.0-only
 * 0.27: the presets the MPC lists: 0..191 the FM-1's (64 factory, 128 user), then the library: four sets of 125, each
 * 15 banks of 8 and one of 5: B (bass), S (stabs, keys), P (pads), L (leads, FX). Copyright (C) 2026 Jamie. */
#pragma once
#include <stdint.h>
#define MPC_NSLOT (CR_NPRESET + CR_NLIB)
#define MPC_SETBANKS ((CR_LIB_SET + 7u) / 8u)
#define MPC_NBANK (CR_NPRESET / 8u + CR_LIB_SETS * MPC_SETBANKS)

/* a preset -> its bank and place in it */
static inline uint32_t mpc_bank_of(uint32_t s, uint32_t *place)
{
    uint32_t k;
    if (s < CR_NPRESET) {
        *place = s % 8u;
        return s / 8u;
    }
    s -= CR_NPRESET;
    k = s % CR_LIB_SET;
    *place = k % 8u;
    return CR_NPRESET / 8u + s / CR_LIB_SET * MPC_SETBANKS + k / 8u;
}
/* and back; past a set's last preset: the last one */
static inline uint32_t mpc_slot_at(uint32_t bank, uint32_t place)
{
    uint32_t k;
    if (bank < CR_NPRESET / 8u)
        return bank * 8u + place;
    bank -= CR_NPRESET / 8u;
    k = bank % MPC_SETBANKS * 8u + place;
    return CR_NPRESET + bank / MPC_SETBANKS * CR_LIB_SET + (k < CR_LIB_SET ? k : CR_LIB_SET - 1u);
}
