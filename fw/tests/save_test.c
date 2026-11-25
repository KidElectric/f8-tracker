/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 FM-8 contributors */
/* Projects in the flash (fw/core/store/save.c) on a fake flash with the FM-1's rules: a save loads back byte for
 * byte; a save cut off at any write leaves the slot's last save; the copies cycle; garbage is free room; a project
 * too big is refused with nothing written.   sh fw/tests/run_save.sh */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plat.h"
#include "seq/model.h"
#include "store/save.h"
#include "fake_flash.h"

int save_fresh_ok(void);
static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static fm8_project_t want;
static uint32_t rng = 1;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static void some_project(int seed)      /* a few of everything changed */
{
    model_new();
    rng = (uint32_t)seed * 2654435761u + 1;
    snprintf(prj.name, FM8_NAME, "SONG%d", seed);
    prj.tempo = (uint16_t)(90 + seed);
    for (int r = 0; r < 12; r++) for (int t = 0; t < 8; t++) if (rnd() & 1) prj.song[r * 3][t] = (uint8_t)(rnd() % 40);
    for (int c = 0; c < 40; c++) for (int i = 0; i < 16; i++) if (rnd() & 1) prj.chains[c].phrase[i] = (uint8_t)(rnd() % 60);
    for (int p = 0; p < 60; p++) for (int s = 0; s < 16; s++) if (rnd() % 3 == 0) {
        prj.phrases[p].s[s].note = (uint8_t)(rnd() % 128); prj.phrases[p].s[s].inst = (uint8_t)(rnd() % 8);
        prj.phrases[p].s[s].fx[1].cmd = (uint8_t)(rnd() % 50); prj.phrases[p].s[s].fx[1].val = (uint8_t)rnd();
    }
    for (int i = 0; i < 8; i++) { model_inst_default(&prj.insts[i], 1 + i % 5); prj.insts[i].cutoff = (uint8_t)rnd(); }
    prj.tables[0x83].s[2].fx[0].cmd = 3; prj.grooves[1].t[0] = 4;
    prj.insts[0].type = IT_NONE;        /* (instrument 0 made other than model_new's) */
    prj.key = (uint8_t)(seed % 12); prj.scale = (uint8_t)(seed % 16);
    prj.scales[seed % 16].en[2] = 1; prj.scales[seed % 16].det[5] = (int16_t)(seed % 100);   /* (a scale moved) */
    prj.chords[seed % 16][1] = (int8_t)-(seed % 9); prj.chords[seed % 16][5] = FM8_CHORD_OFF;   /* (a chord moved) */
    prj.midi_map_chan = (uint8_t)(1 + seed % 16);       /* (MIDI mappings: a few, saved as a count and those) */
    prj.n_maps = (uint8_t)(1 + seed % 5);
    for (int i = 0; i < prj.n_maps; i++) {
        fm8_map_t *m = &prj.maps[i];
        m->cc = (uint8_t)(rnd() & 0xFF); m->lo = (uint8_t)rnd(); m->hi = (uint8_t)rnd(); m->flo = 0; m->fhi = 0xFF;
        uint32_t off = (uint32_t)(rnd() % (uint32_t)((uint8_t *)prj.maps - (uint8_t *)&prj));
        m->off[0] = (uint8_t)off; m->off[1] = (uint8_t)(off >> 8); m->off[2] = (uint8_t)(off >> 16);
    }
}

int main(void)
{
    model_new();
    CHECK(save_fresh_ok(), "save.c's idea of a new project is not model_new's (update fresh())");
    save_slot_t L[SAVE_SLOTS];

    /* empty flash, and one of 0x00 (as written by something else) or random: nothing listed, nothing loads */
    for (int f = 0; f < 3; f++) {
        ff_reset(f == 0 ? 0xFF : 0x00);
        if (f == 2) for (uint32_t i = 0x93000; i < 0xFF000; i++) ff_mem[i] = (uint8_t)rnd();
        save_scan(L);
        int any = 0; for (int s = 0; s < SAVE_SLOTS; s++) any |= L[s].used;
        CHECK(!any, "flash fill %d: a slot listed", f);
        CHECK(save_boot() < 0, "flash fill %d: something loaded at boot", f);
        some_project(7);
        CHECK(save_write(3) == SAVE_OK, "flash fill %d: the save failed", f);
        memcpy(&want, &prj, sizeof prj);
        model_new();
        CHECK(save_load(3) == SAVE_OK && !memcmp(&prj, &want, sizeof prj), "flash fill %d: not loaded back byte for byte", f);
    }

    /* the list, the boot load (the newest) */
    ff_reset(0xFF);
    some_project(1); CHECK(save_write(0) == SAVE_OK, "save 0");
    some_project(2); CHECK(save_write(5) == SAVE_OK, "save 5");
    memcpy(&want, &prj, sizeof prj);
    save_scan(L);
    CHECK(L[0].used && L[5].used && !L[1].used && L[0].ok && !strcmp(L[5].name, "SONG2"), "the list: %d %d %d %s",
          L[0].used, L[5].used, L[1].used, L[5].name);
    model_new();
    CHECK(save_boot() == 5 && !memcmp(&prj, &want, sizeof prj) && save_current() == 5, "boot: not the newest (slot 5)");

    /* overwriting one slot again and again: the copies cycle, every save loads, the other slot stays */
    for (int k = 0; k < 60; k++) {
        some_project(100 + k);
        CHECK(save_write(5) == SAVE_OK, "overwrite %d failed", k);
    }
    memcpy(&want, &prj, sizeof prj);
    model_new();
    CHECK(save_load(5) == SAVE_OK && !memcmp(&prj, &want, sizeof prj), "after 60 overwrites: not the last");
    some_project(1); memcpy(&want, &prj, sizeof prj); model_new();
    CHECK(save_load(0) == SAVE_OK && !memcmp(&prj, &want, sizeof prj), "slot 0 changed by slot 5's saves");

    /* a power cut at every write of a save: the slot loads either the old or (only when whole) the new */
    some_project(2000); CHECK(save_write(9) == SAVE_OK, "save 9");
    fm8_project_t *old = malloc(sizeof *old); memcpy(old, &prj, sizeof prj);
    some_project(2001);
    fm8_project_t *nu = malloc(sizeof *nu); memcpy(nu, &prj, sizeof prj);
    ff_fail_after = -1; ff_writes = 0;
    { uint8_t *keep = malloc(sizeof ff_mem); memcpy(keep, ff_mem, sizeof ff_mem);
      CHECK(save_write(9) == SAVE_OK, "the full save");
      uint32_t total = ff_writes;
      int bad = 0;
      for (uint32_t cut = 0; cut <= total; cut++) {
          memcpy(ff_mem, keep, sizeof ff_mem);
          memcpy(&prj, nu, sizeof prj);
          ff_fail_after = (int)cut;
          int rc = save_write(9);
          ff_fail_after = -1;
          model_new();
          int lr = save_load(9);
          int is_old = !memcmp(&prj, old, sizeof prj), is_new = !memcmp(&prj, nu, sizeof prj);
          if (lr != SAVE_OK || !(is_old || is_new) || (rc == SAVE_OK && !is_new)) { bad++; printf("  cut after %u writes: save %d load %d old %d new %d\n", cut, rc, lr, is_old, is_new); }
      }
      CHECK(!bad, "power cuts: %d of %u left slot 9 wrong", bad, total + 1);
      free(keep); }
    free(old); free(nu);

    /* too big: every phrase full, every instrument changed: refused, nothing written */
    ff_reset(0xFF);
    some_project(3); CHECK(save_write(2) == SAVE_OK, "save 2");
    memcpy(&want, &prj, sizeof prj);
    for (int p = 0; p < FM8_PHRASES; p++) for (int s = 0; s < 16; s++) prj.phrases[p].s[s].note = (uint8_t)(s + p);
    ff_writes = 0;
    CHECK(save_write(2) == SAVE_E_BIG && ff_writes == 0, "too big: %u writes", ff_writes);
    model_new();
    CHECK(save_load(2) == SAVE_OK && !memcmp(&prj, &want, sizeof prj), "too big: the old save changed");

    /* the instruments' library: saved and loaded with the table; slots apart; many overwrites; power cuts */
    {
        static fm8_inst_t wi; static fm8_table_t wt;
        ff_reset(0xFF);
        inst_slot_t IL[INST_SLOTS];
        inst_lib_scan(IL);
        int any = 0; for (int i = 0; i < INST_SLOTS; i++) any |= IL[i].used;
        CHECK(!any, "library: an empty flash lists instruments");
        model_new();
        model_inst_default(&prj.insts[5], IT_FMSYNTH); memcpy(prj.insts[5].name, "BELL", 4); prj.insts[5].cutoff = 0x42;
        prj.tables[5].s[3].fx[0].cmd = 7; prj.tables[5].s[3].fx[0].val = 9;
        wi = prj.insts[5]; wt = prj.tables[5];
        CHECK(inst_lib_write(17, 5) == SAVE_OK, "library: save 17");
        model_inst_default(&prj.insts[9], IT_SAMPLER); memcpy(prj.insts[9].name, "KIT2", 4);
        CHECK(inst_lib_write(18, 9) == SAVE_OK && inst_lib_write(119, 9) == SAVE_OK && inst_lib_write(0, 9) == SAVE_OK,
              "library: saves 18, 119, 0");
        inst_lib_scan(IL);
        CHECK(IL[17].used && IL[17].type == IT_FMSYNTH && !strncmp(IL[17].name, "BELL", 4) && IL[18].used &&
              IL[18].type == IT_SAMPLER && IL[119].used && IL[0].used && !IL[16].used, "library: the list");
        model_new();
        CHECK(inst_lib_load(17, 40) == SAVE_OK && !memcmp(&prj.insts[40], &wi, sizeof wi) &&
              !memcmp(&prj.tables[40], &wt, sizeof wt), "library: 17 not loaded back with its table");
        CHECK(inst_lib_load(16, 40) == SAVE_E_NONE, "library: an empty slot loaded");
        for (int k = 0; k < 50; k++) { prj.insts[9].cutoff = (uint8_t)k; CHECK(inst_lib_write(18 + k % 3, 9) == SAVE_OK, "overwrite %d", k); }
        CHECK(inst_lib_load(17, 41) == SAVE_OK && !memcmp(&prj.insts[41], &wi, sizeof wi), "library: 17 changed by its neighbours' saves");
        /* a cut at every write of a save of 17: 17 loads the old or the whole new */
        uint8_t *keep = malloc(sizeof ff_mem); memcpy(keep, ff_mem, sizeof ff_mem);
        fm8_inst_t nu = wi; nu.cutoff = 0x99;
        prj.insts[5] = nu;
        ff_writes = 0; CHECK(inst_lib_write(17, 5) == SAVE_OK, "library: the full save");
        uint32_t total = ff_writes; int bad = 0;
        for (uint32_t cut = 0; cut <= total; cut++) {
            memcpy(ff_mem, keep, sizeof ff_mem);
            ff_fail_after = (int)cut; int rc = inst_lib_write(17, 5); ff_fail_after = -1;
            memset(&prj.insts[42], 0, sizeof prj.insts[42]);
            int lr = inst_lib_load(17, 42);
            int is_old = !memcmp(&prj.insts[42], &wi, sizeof wi), is_new = !memcmp(&prj.insts[42], &nu, sizeof nu);
            int n18 = inst_lib_load(18, 43) == SAVE_OK;
            if (lr != SAVE_OK || !(is_old || is_new) || (rc == SAVE_OK && !is_new) || !n18) bad++;
        }
        CHECK(!bad, "library power cuts: %d of %u wrong", bad, total + 1);
        free(keep);
        /* garbage there: nothing listed, saves work */
        for (uint32_t i = 0xD7000; i < 0xE0000; i++) ff_mem[i] = (uint8_t)rnd();
        inst_lib_scan(IL); any = 0; for (int i = 0; i < INST_SLOTS; i++) any |= IL[i].used;
        CHECK(!any, "library: garbage listed");
        CHECK(inst_lib_write(60, 5) == SAVE_OK && inst_lib_load(60, 44) == SAVE_OK, "library: a save over garbage");
        /* deleting: the slot empty, its neighbours kept */
        CHECK(inst_lib_write(61, 5) == SAVE_OK && inst_lib_delete(60) == SAVE_OK, "library: save 61, delete 60");
        inst_lib_scan(IL);
        CHECK(!IL[60].used && IL[61].used && inst_lib_load(60, 45) == SAVE_E_NONE, "library: 60 not deleted, or 61 lost");
    }

    /* deleting a project: the slot empty (all its copies), the others kept */
    ff_reset(0xFF);
    some_project(5); save_write(4); save_write(4); some_project(6); save_write(6);
    CHECK(save_delete(4) == SAVE_OK, "delete 4");
    save_scan(L);
    CHECK(!L[4].used && L[6].used && save_load(4) == SAVE_OK && save_load(6) == SAVE_OK, "after deleting 4: %d %d", L[4].used, L[6].used);

    /* A save the firmware cannot vouch for is never loaded as data. This matters more since FORMAT 3 -> 4: the FX
     * commands were renumbered, so an old save's command bytes mean different commands now, and the layout check
     * cannot see it (no struct changed size) -- the format byte is what retires them. Two cases, and the second
     * is the one reachable from here: a whole header of another format is refused by loadable() (SAVE_E_FORMAT),
     * while a damaged one fails read_hdr and reads as an empty slot, so the load makes a NEW project rather than
     * the old one's data. (Writing a valid old-format header would need save.c's own CRC, which is private.) */
    ff_reset(0xFF);
    some_project(3);
    CHECK(save_write(2) == SAVE_OK, "write for the format check");
    save_scan(L);
    char saved_name[FM8_NAME];
    memcpy(saved_name, L[2].name, FM8_NAME);
    /* the slot's newest copy: the copies rotate, so find the header that names slot 2 */
    uint8_t *hdr = 0;
    for (int c = 0; c < 23; c++) {
        uint32_t a = c < 17 ? 0x93000u + (uint32_t)c * 0x4000u : 0xE5000u + (uint32_t)(c - 17) * 0x4000u;
        uint8_t *p = (uint8_t *)plat_flash_ptr(a);
        if (p && p[0] == 'F' && p[1] == 'M' && p[2] == '8' && p[3] == 'P' && p[5] == 2) hdr = p;
    }
    CHECK(hdr != 0 && saved_name[0], "the slot's header (magic FM8P, slot 2) and its name");
    if (hdr) {
        hdr[4] = 3;                         /* (the format before this one; its header CRC no longer matches) */
        save_scan(L);
        CHECK(!L[2].ok, "a save this firmware cannot vouch for reads as loadable");
        CHECK(save_load(2) == SAVE_OK, "loading a damaged slot should make a new project, not fail");
        CHECK(memcmp(prj.name, saved_name, FM8_NAME) != 0, "a damaged save's project was loaded as data");
    }

    /* An older format's save, its header whole (re-stamped and its CRC made again, as the older firmware wrote
     * it): before a release old saves are retired, not converted -- so it is listed (filled, not loadable),
     * refused as OLDER FORMAT, never what boot loads, and REC's delete clears it. */
    ff_reset(0xFF);
    some_project(11);
    CHECK(save_write(7) == SAVE_OK, "write for the older-format check");
    {
        uint8_t *h = 0;
        for (int c = 0; c < 23; c++) {
            uint32_t a = c < 17 ? 0x93000u + (uint32_t)c * 0x4000u : 0xE5000u + (uint32_t)(c - 17) * 0x4000u;
            uint8_t *p = (uint8_t *)plat_flash_ptr(a);
            if (p && !memcmp(p, "FM8P", 4) && p[5] == 7) h = p;
        }
        CHECK(h != 0, "the older-format check's header");
        if (h) {
            const uint32_t hn = 4 + 4 + 16 + FM8_NAME;   /* (the header up to its own CRC: save.c's hdr_t) */
            h[4] = (uint8_t)(h[4] - 1);                  /* (the format before this one) */
            uint32_t c = 0xFFFFFFFFu;
            for (uint32_t i = 0; i < hn; i++) {
                c ^= h[i];
                for (int k = 0; k < 8; k++) c = c & 1u ? (c >> 1) ^ 0xEDB88320u : c >> 1;
            }
            c = ~c;
            memcpy(h + hn, &c, 4);
            save_scan(L);
            CHECK(L[7].used && !L[7].ok, "an older format's save: listed %d, loadable %d (want filled, not loadable)",
                  L[7].used, L[7].ok);
            CHECK(save_load(7) == SAVE_E_FORMAT, "an older format's save was not refused as OLDER FORMAT");
            CHECK(save_boot() != 7, "boot loaded an older format's save");
            CHECK(save_delete(7) == SAVE_OK, "an older format's save could not be deleted");
            save_scan(L);
            CHECK(!L[7].used, "an older format's save still listed after its delete");
        }
    }

    /* a typical project's size */
    some_project(4);
    printf("save: a project of 40 chains, 60 phrases, 8 instruments takes %u of %u bytes\n", save_size(), SAVE_ROOM);
    printf("save: %s\n", fails ? "FAILED" : "all passed");
    return fails ? 1 : 0;
}
