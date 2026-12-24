/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* The project in RAM, its defaults and the names the screens show (model.h). */
#include <string.h>
#include "model.h"
#include "../plat.h"

f8_project_t prj PLAT_POOL;

static const char CMD_NAMES[][4] = {
    "---",
    "ARP", "CHA", "DEL", "GRV", "HOP", "KIL", "RND", "RNL", "RET", "REP", "NTH", "PSL", "PBN",
    "PVB", "PVX", "SNG", "SED", "TBL", "THO", "TIC", "TBX", "TPO", "TSP", "OFF",
    "GGR", "RTO", "RMX", "ARC",
    "SCA", "SCG", "CHD", "ADD", "CRD",
    "VMV", "VT1", "VT2", "VT3", "VT4", "VT5", "VT6", "VT7", "VT8", "VMX", "VDE", "VRE",
    "XMT", "XMM", "XMF", "XMW", "XMR", "XDT", "XDF", "XDW", "XDR",
    "XRS", "XRD", "XRM", "XRF", "XRW", "XRZ", "DJC", "DJR", "DJT",
    "VOL", "PIT", "FIN", "CUT", "RES", "AMP", "LIM", "PAN", "DRY", "CHO", "DEL", "REV", "FLT",
};
/* one name (index == the command) up to the modulation slots, which MOD_CMD names instead. A command added
 * to the enum above FX_MOD0 without a name here would shift every name after it: this is the assert that
 * stops that, and flow_test sweeps the ids besides. */
_Static_assert(sizeof CMD_NAMES / sizeof CMD_NAMES[0] == FX_MOD0, "CMD_NAMES must name 0 .. FX_MOD0 - 1");
static const char MOD_CMD[8][3] = { "EA", "AT", "HO", "DE", "ET", "LA", "LF", "LT" };
static const char ENGINE_NAMES[][4] = {
    "SHP", "SIZ", "MUL", "WRP", "MIR",
    "ALG", "FM1", "FM2", "FM3", "FM4", "FMA", "FMB", "FMC", "FMD",
    "PLY", "STA", "LOP", "LEN", "SLI", "DEG",
    "CCA", "CCB", "CCC", "CCD", "CCE", "CCF", "CCG", "CCH", "CCI", "CCJ", "PGM",
    "MSH", "TIM", "COL", "RDX",
    "MDL", "DEC", "TON", "EXT", "LEV",
    "SHF", "SWM", "WID", "SUB",
    "ROT",
    "RTG", "RVR", "GTG", "BND", "OCT", "SCU", "FLS", "SMX",
};
_Static_assert(sizeof ENGINE_NAMES / sizeof ENGINE_NAMES[0] == FX_COUNT - FX_MOD_END,
               "ENGINE_NAMES must name FX_MOD_END .. FX_COUNT - 1");

const char *f8_cmd_name(int cmd)
{
    static char buf[4][4];
    static int n;
    if (cmd <= 0 || cmd >= FX_COUNT) return CMD_NAMES[0];
    if (cmd < FX_MOD0) return CMD_NAMES[cmd];
    if (cmd < FX_MOD_END) {
        char *b = buf[n++ & 3];
        int k = cmd - FX_MOD0;
        b[0] = MOD_CMD[k & 7][0];
        b[1] = MOD_CMD[k & 7][1];
        b[2] = (char)('1' + (k >> 3));
        b[3] = 0;
        return b;
    }
    return ENGINE_NAMES[cmd - FX_MOD_END];
}

/* ---- the command's name spelled out ----
 * The help popup's title, over its description (the M8's "RANDOMIZE LEFT", over what it does). The same three
 * blocks CMD_NAMES/MOD_CMD/ENGINE_NAMES divide the ids into, and short on purpose: the popup draws this name
 * and its help together in two 40-column rows. */
static const char *const CMD_FULL[] = {
    "NONE",
    "ARPEGGIO", "CHANCE", "DELAY", "GROOVE", "HOP", "KILL", "RANDOM", "RANDOMIZE LEFT", "RETRIG", "REPEAT",
    "NTH TRIGGER", "PITCH SLIDE", "PITCH BEND",
    "VIBRATO", "EXTREME VIBRATO", "SONG HOP", "RANDOM SEED", "TABLE", "TABLE HOP", "TABLE TIC", "AUX TABLE",
    "TEMPO", "TRANSPOSE", "NOTE OFF",
    "GLOBAL GROOVE", "REPEAT TO", "REMIX", "ARP CONFIG",
    "TRACK SCALE", "SONG SCALE", "CHORD", "ADDED NOTE", "BANK CHORD",
    "MAIN VOLUME", "TRACK 1 VOL", "TRACK 2 VOL", "TRACK 3 VOL", "TRACK 4 VOL",
    "TRACK 5 VOL", "TRACK 6 VOL", "TRACK 7 VOL", "TRACK 8 VOL", "MOD FX VOL", "DELAY VOL", "REVERB VOL",
    "MOD FX TYPE", "MOD FX DEPTH", "MOD FX FREQ", "MOD FX WIDTH", "MOD FX TO REVERB",
    "DELAY TIME", "DELAY FEEDBACK", "DELAY WIDTH", "DELAY TO REVERB",
    "REVERB SIZE", "REVERB DECAY", "REVERB MOD DEPTH", "REVERB MOD FREQ", "REVERB WIDTH", "REVERB FREEZE",
    "DJ FILTER CUTOFF", "DJ FILTER RES", "DJ FILTER TYPE",
    "VOLUME", "PITCH", "FINE TUNE", "CUTOFF", "RESONANCE", "AMP", "LIMITER", "PAN", "DRY LEVEL",
    "CHORUS SEND", "DELAY SEND", "REVERB SEND", "FILTER TYPE",
};
_Static_assert(sizeof CMD_FULL / sizeof CMD_FULL[0] == FX_MOD0, "CMD_FULL must match CMD_NAMES");
static const char *const MOD_FULL[8] = {
    "ENV AMOUNT", "ENV ATTACK", "ENV HOLD", "ENV DECAY", "ENV RETRIG", "LFO AMOUNT", "LFO FREQ", "LFO TRIG",
};
static const char *const ENGINE_FULL[] = {
    "WAVSYNTH SHAPE", "WAVSYNTH SIZE", "WAVSYNTH MULT", "WAVSYNTH WARP", "WAVSYNTH MIRROR",
    "FM ALGORITHM", "FM MOD 1", "FM MOD 2", "FM MOD 3", "FM MOD 4",
    "FM OP A", "FM OP B", "FM OP C", "FM OP D",
    "PLAY MODE", "SAMPLE START", "LOOP START", "SAMPLE LENGTH", "SLICE", "DEGRADE",
    "MIDI CC A", "MIDI CC B", "MIDI CC C", "MIDI CC D", "MIDI CC E",
    "MIDI CC F", "MIDI CC G", "MIDI CC H", "MIDI CC I", "MIDI CC J", "PROGRAM CHANGE",
    "MACROSYN SHAPE", "MACROSYN TIMBRE", "MACROSYN COLOR", "MACROSYN REDUX",
    "DRUMSYN MODEL", "DRUMSYN DECAY", "DRUMSYN TONE", "DRUMSYN EXTRA", "DRUMSYN LEVEL",
    "HYPERSYN SHIFT", "HYPERSYN SWARM", "HYPERSYN WIDTH", "HYPERSYN SUBOSC",
    "PHRASE ROTATION",
    "RETRIG RATE", "REVERSE", "GATE", "PITCH BEND", "OCTAVE SHIFT", "SCALE UP", "FILTER SWEEP", "SENDS TO MAX",
};
_Static_assert(sizeof ENGINE_FULL / sizeof ENGINE_FULL[0] == FX_COUNT - FX_MOD_END, "ENGINE_FULL must match");

const char *f8_cmd_name_full(int cmd)
{
    static char b[2][20];
    static int n;
    if (cmd <= 0 || cmd >= FX_COUNT) return "NONE";
    if (cmd < FX_MOD0) return CMD_FULL[cmd];
    if (cmd < FX_MOD_END) {              /* "ENV ATTACK 2" */
        int k = cmd - FX_MOD0;
        const char *m = MOD_FULL[k & 7];
        char *p = b[n++ & 1];
        size_t len = strlen(m);
        if (len > sizeof b[0] - 3) len = sizeof b[0] - 3;
        memcpy(p, m, len);
        p[len] = ' ';
        p[len + 1] = (char)('1' + (k >> 3));
        p[len + 2] = 0;
        return p;
    }
    return ENGINE_FULL[cmd - FX_MOD_END];
}

/* ---- what a command does ----
 * One description a command, and the only help text there is: the help popup draws the spelled-out name and
 * this over it, and the footer draws this alone. Three blocks, as above, so a description cannot land on the
 * wrong command. Each string is bounded by the footer's 40-column row, and flow_test checks that. */
static const char *const CMD_DESC[] = {
    "",
    "3 NOTES: THE BASE, +X, +Y SEMITONES", "PLAY THE NOTE X/F AND THE FX Y/F", "DELAY THIS ROW XX TICKS",
    "THE TRACK'S GROOVE NUMBER XX", "NEXT PHRASE FROM ROW Y; FF STOPS", "CUT THE NOTE AFTER XX TICKS",
    "RANDOMIZE THE LAST FX: X LEFT, Y RIGHT", "RANDOMIZE THE FX COLUMN TO THE LEFT",
    "RETRIG EVERY Y TICKS; X SETS THE VOL", "REPEAT THE LAST FX, +XX A STEP; 00 OFF",
    "EVERY XTH LOOP THE NOTE, YTH THE FX", "GLIDE THE NOTES OVER XX TICKS",
    "BEND XX A TICK (80-FF BENDS DOWN)", "VIBRATO: SPEED X, DEPTH Y", "DEEPER VIBRATO: SPEED X, DEPTH Y",
    "HOP XX SONG ROWS FROM HERE", "SEED THIS TRACK'S RANDOM DRAWS: XX", "PLAY TABLE XX FOR THE INSTRUMENT",
    "HOP THE TABLE TO ROW X", "A TABLE ROW EVERY XX TICKS", "PLAY TABLE XX ALONGSIDE THIS ONE",
    "TEMPO XX (HEX BPM)", "TRANSPOSE THE SONG XX SEMITONES", "NOTE OFF AFTER XX TICKS",
    "GROOVE XX ON EVERY TRACK", "WHERE AN ACTIVE REPEAT STOPS: XX", "THE LEFT TRACKS' PLAYHEAD TO ROW Y",
    "ARP MODE X, A NOTE EVERY Y TICKS",
    "KEY X, SCALE Y FOR THE TRACK; FF CLEARS", "KEY X, SCALE Y FOR THE SONG; FF CLEARS",
    "THE NOTE PLUS X AND Y SCALE STEPS", "ONE MORE NOTE, XX STEPS UP OR DOWN",
    "BANK CHORD X ON THE NOTES; FF OFF",
    "THE MAIN MIX'S VOLUME", "THE MIXER'S VOLUME FOR IT", "THE MIXER'S VOLUME FOR IT",
    "THE MIXER'S VOLUME FOR IT", "THE MIXER'S VOLUME FOR IT", "THE MIXER'S VOLUME FOR IT",
    "THE MIXER'S VOLUME FOR IT", "THE MIXER'S VOLUME FOR IT", "THE MIXER'S VOLUME FOR IT",
    "THE MOD FX RETURN'S VOLUME", "THE DELAY RETURN'S VOLUME", "THE REVERB RETURN'S VOLUME",
    "MOD FX: 0 CHORUS 1 FLANGER 2 PHASER", "THE MOD FX'S DEPTH", "THE MOD FX'S RATE", "THE MOD FX'S STEREO WIDTH",
    "THE MOD FX'S WET SENT ON TO THE REVERB",
    "TIME L X, R Y, IN BEATS", "THE DELAY'S FEEDBACK", "THE DELAY'S STEREO WIDTH",
    "THE DELAY'S WET SENT ON TO THE REVERB",
    "THE REVERB'S ROOM SIZE", "THE REVERB'S DECAY", "HOW FAR THE REVERB'S LINES SWING",
    "HOW FAST THE REVERB'S LINES SWING", "THE REVERB'S STEREO WIDTH", "FREEZE THE REVERB: 00 OFF, ELSE ON",
    "DJ FILTER: <80 LOW, 80 OFF, >80 HIGH", "THE DJ FILTER'S RESONANCE", "DJ FILTER: 0 LP/HP 1 LP/BS 2 BS/HP",
    "THE INSTRUMENT'S VOLUME", "PITCH XX SEMITONES", "FINE TUNE IN 1/256 SEMITONE", "THE FILTER'S CUTOFF",
    "THE FILTER'S RESONANCE", "AMP: CLIP SIN FOLD WRAP POST", "LIMIT 0-8: CLIP SIN FOLD WRAP POST.. W3",
    "PAN BETWEEN THE CHANNELS", "THE INSTRUMENT'S DRY LEVEL", "THE INSTRUMENT'S CHORUS SEND",
    "THE INSTRUMENT'S DELAY SEND", "THE INSTRUMENT'S REVERB SEND", "FILTER: OFF LP HP BP BS LP>HP ZLP ZHP",
};
_Static_assert(sizeof CMD_DESC / sizeof CMD_DESC[0] == FX_MOD0, "CMD_DESC must match CMD_NAMES");
static const char *const MOD_DESC[8] = {
    "THE SLOT'S AMOUNT", "THE ENVELOPE'S ATTACK", "THE ENVELOPE'S HOLD", "THE ENVELOPE'S DECAY",
    "RETRIGGER THE ENVELOPE", "THE LFO'S AMOUNT", "THE LFO'S FREQUENCY", "TRIGGER AT PHASE XX",
};
static const char *const ENGINE_DESC[] = {
    "THE WAVSYNTH'S SHAPE", "THE WAVSYNTH'S SIZE", "THE WAVSYNTH'S MULT", "THE WAVSYNTH'S WARP",
    "THE WAVSYNTH'S MIRROR",
    "THE FM ALGORITHM", "THE FM MODULATOR'S LEVEL", "THE FM MODULATOR'S LEVEL", "THE FM MODULATOR'S LEVEL",
    "THE FM MODULATOR'S LEVEL", "THE FM OPERATOR'S LEVEL", "THE FM OPERATOR'S LEVEL",
    "THE FM OPERATOR'S LEVEL", "THE FM OPERATOR'S LEVEL",
    "HOW THE SAMPLE PLAYS", "PLAY THE SAMPLE FROM XX NOW", "WHERE THE SAMPLE LOOPS",
    "HOW MUCH OF THE SAMPLE PLAYS", "PLAY SLICE XX NOW", "DEGRADE TO XX BITS",
    "SEND THAT CC SLOT'S VALUE NOW", "SEND THAT CC SLOT'S VALUE NOW", "SEND THAT CC SLOT'S VALUE NOW",
    "SEND THAT CC SLOT'S VALUE NOW", "SEND THAT CC SLOT'S VALUE NOW", "SEND THAT CC SLOT'S VALUE NOW",
    "SEND THAT CC SLOT'S VALUE NOW", "SEND THAT CC SLOT'S VALUE NOW", "SEND THAT CC SLOT'S VALUE NOW",
    "SEND THAT CC SLOT'S VALUE NOW", "PROGRAM CHANGE XX NOW",
    "THE MACROSYN'S SHAPE", "THE MACROSYN'S TIMBRE", "THE MACROSYN'S COLOR", "THE MACROSYN'S SAMPLE RATE",
    "THE DRUM'S MODEL; RESTRIKES A HIT", "THE DRUM'S DECAY", "THE DRUM'S TONE", "THE DRUM'S EXTRA",
    "THE DRUM'S LEVEL",
    "FADE THE CHORD'S TONES 1-3 TO 4-6", "DETUNE EACH TONE'S TWO SAWS", "SPREAD THE SAWS LEFT AND RIGHT",
    "SUB: <80 2 OCTAVES DOWN, >=80 ONE",
    "THE TRACK'S PHRASE FROM ROW XX; FF OFF",
    "RETRIG 01-06 1/32 16 8 8T 4 4T, FF OFF", "PLAY THE ROW BACKWARDS WHILE ON",
    "01 RE-STRIKE 1/32, 02 CHOP, 03 BOTH", "BEND: 01 UP, 02 DOWN, 00 LET GO",
    "SHIFT XX SEMITONES (80-FF DOWN); 00 NONE", "PLAY THE NEXT SCALE UP WHILE 01",
    "01 LP 02 HP; WOB 1X 1/4 2X 1/8 3X 1/16",
    "HOLD AT MAX: 01 CHO 02 DEL 04 REV",
};
_Static_assert(sizeof ENGINE_DESC / sizeof ENGINE_DESC[0] == FX_COUNT - FX_MOD_END, "ENGINE_DESC must match");

const char *f8_cmd_desc(int cmd)
{
    if (cmd <= 0 || cmd >= FX_COUNT) return "";
    if (cmd < FX_MOD0) return CMD_DESC[cmd];
    if (cmd < FX_MOD_END) return MOD_DESC[(cmd - FX_MOD0) & 7];
    return ENGINE_DESC[cmd - FX_MOD_END];
}

/* ---- MIDI IN's names (model.h) ---- */
const char *f8_sync_in_name(int v)
{
    /* one name a BIT COMBINATION, so the table cannot drift from the bits (MS_CLOCK|MS_TRANSPORT|MS_SPP).
     * 4 and 5 (the song position without transport) move nowhere: the M8's own list has no such mode, and the
     * settings page keeps the song position implying transport so they cannot be picked. */
    static const char *N[8] = { "OFF", "CLOCK", "TRANSPORT", "CLK+TR",
                                "SPP", "CLK+SPP", "TRANS+SPP", "CLK+TR+SPP" };
    return N[v & 7];
}
const char *f8_tmode_name(int m)
{
    static const char *N[3] = { "MONO", "LEGATO", "POLY" };
    return m >= 0 && m < 3 ? N[m] : "?";
}

/* ---- the send effects' names and their pages' rows ----
 * One row a parameter the effect has, in the order its page draws it. A byte of prj.fx_p that no row names is a
 * byte that effect does not have, and no field is drawn for it: a parameter shown but ignored is the dead-value
 * shape (FMSYNTH's MOD1-4, prj.quantize) and this table is what keeps the page, the DSP and the tests agreeing. */
const char *f8_fx_name(int e)
{
    static const char *N[FXE_COUNT] = { "MOD FX", "DELAY", "REVERB" };
    return e >= 0 && e < FXE_COUNT ? N[e] : "?";
}
const char *f8_mx_name(int t)
{
    static const char *N[MX_COUNT] = { "CHORUS", "FLANGER", "PHASER" };
    return t >= 0 && t < MX_COUNT ? N[t] : "?";
}
/* the time digit's length, spelled out: TIME is beats and sixteenths of a beat, so "10" is one beat. Used by the
 * page's own readout, which shows the frames it came to at the current tempo (and so shows the clamp). */
static const struct { uint8_t p; const char *name; } FX_ROWS[FXE_COUNT][FXP_COUNT] = {
    { { FXP_TYPE, "MOD TYPE" }, { FXP_DEPTH, "MOD DEPTH" }, { FXP_FREQ, "MOD FREQ" },
      { FXP_WIDTH, "WIDTH" }, { FXP_RSEND, "REVERB SND" } },
    { { FXP_TIME_L, "TIME L" }, { FXP_TIME_R, "TIME R" }, { FXP_FB, "FEEDBACK" },
      { FXP_WIDTH, "WIDTH" }, { FXP_RSEND, "REVERB SND" } },
    { { FXP_SIZE, "SIZE" }, { FXP_DECAY, "DECAY" }, { FXP_DEPTH, "MOD DEPTH" }, { FXP_FREQ, "MOD FREQ" },
      { FXP_WIDTH, "WIDTH" }, { FXP_SHIM, "SHIMMER" } },
};
static const int FX_NROW[FXE_COUNT] = { 5, 5, 6 };

int f8_fx_nparam(int e) { return e >= 0 && e < FXE_COUNT ? FX_NROW[e] : 0; }
int f8_fx_param(int e, int i)
{
    if (e < 0 || e >= FXE_COUNT || i < 0 || i >= FX_NROW[e]) return -1;
    return FX_ROWS[e][i].p;
}
const char *f8_fx_param_name(int e, int i)
{
    if (e < 0 || e >= FXE_COUNT || i < 0 || i >= FX_NROW[e]) return "?";
    return FX_ROWS[e][i].name;
}
const char *f8_midi_chan_name(int c)
{
    static char b[2][3];
    static int n;
    if (c <= 0) return "OFF";
    if (c > 16) return "?";
    char *p = b[n++ & 1];
    if (c >= 10) { p[0] = (char)('0' + c / 10); p[1] = (char)('0' + c % 10); p[2] = 0; }
    else { p[0] = (char)('0' + c); p[1] = 0; }
    return p;
}

/* the commands an instrument type offers, in the help's order, and the help's sections are these arrays:
 * the sequencer's and the mixer's are every track's (an instrument does not change them), then the
 * instrument's own. */
static const uint8_t SEQ_CMDS[] = {
    FX_ARP, FX_CHA, FX_DEL, FX_GRV, FX_HOP, FX_KIL, FX_RND, FX_RNL, FX_RET, FX_REP, FX_NTH, FX_PSL, FX_PBN,
    FX_PVB, FX_PVX, FX_SNG, FX_SED, FX_TBL, FX_THO, FX_TIC, FX_TBX, FX_TPO, FX_TSP, FX_OFF,
    FX_GGR, FX_RTO, FX_RMX, FX_ARC, FX_SCA, FX_SCG, FX_CHD, FX_ADD, FX_CRD, FX_ROT,
    FX_RTG, FX_RVR, FX_GTG, FX_BND, FX_OCT, FX_SCU, FX_FLS, FX_SMX,
};
static const uint8_t MIX_CMDS[] = {
    FX_VMV, FX_VT1, FX_VT2, FX_VT3, FX_VT4, FX_VT5, FX_VT6, FX_VT7, FX_VT8, FX_VMX, FX_VDE, FX_VRE,
    FX_XMT, FX_XMM, FX_XMF, FX_XMW, FX_XMR, FX_XDT, FX_XDF, FX_XDW, FX_XDR,
    FX_XRS, FX_XRD, FX_XRM, FX_XRF, FX_XRW, FX_XRZ, FX_DJC, FX_DJR, FX_DJT,
};
static const uint8_t INST_CMDS[] = {
    FX_VOL, FX_PIT, FX_FIN, FX_CUT, FX_RES, FX_AMP, FX_LIM, FX_PAN, FX_DRY, FX_CHO, FX_DEL_SEND, FX_REV, FX_FLT,
};
static const uint8_t WAV_CMDS[] = { FX_SHP, FX_SIZ, FX_MUL, FX_WRP, FX_MIR };
static const uint8_t FM_CMDS[] = { FX_ALG, FX_FM1, FX_FM2, FX_FM3, FX_FM4, FX_FMA, FX_FMB, FX_FMC, FX_FMD };
static const uint8_t SMP_CMDS[] = { FX_PLY, FX_STA, FX_LOP, FX_LEN, FX_SLI, FX_DEG };
static const uint8_t MAC_CMDS[] = { FX_MSH, FX_TIM, FX_COL, FX_RDX, FX_DEG };
static const uint8_t MIDI_CMDS[] = { FX_CCA, FX_CCB, FX_CCC, FX_CCD, FX_CCE, FX_CCF, FX_CCG, FX_CCH, FX_CCI, FX_CCJ,
                                     FX_PGM };
/* DRUMSYN's: its MODEL DECAY TONE EXTRA LEVEL (p[0..4]), under its own names */
static const uint8_t DRUM_CMDS[] = { FX_DMD, FX_DDC, FX_DTN, FX_DEX, FX_DLV };
/* HYPERSYN's: its SHIFT SWARM WIDTH SUBOSC (p[1..4]); its chord is CRD's (the sequencer's) */
static const uint8_t HYP_CMDS[] = { FX_HSF, FX_HSW, FX_HWD, FX_HSB };

int f8_cmd_for(int inst_type, int i)
{
    int n = (int)sizeof SEQ_CMDS;
    if (i < n) return SEQ_CMDS[i];
    i -= n;
    n = (int)sizeof MIX_CMDS;
    if (i < n) return MIX_CMDS[i];
    i -= n;
    if (inst_type == IT_NONE) return -1;
    if (inst_type == IT_MIDIOUT) return i < (int)sizeof MIDI_CMDS ? MIDI_CMDS[i] : -1;   /* (no sound: no VOL, CUT ...) */
    n = (int)sizeof INST_CMDS;
    if (i < n) return INST_CMDS[i];
    i -= n;
    if (i < 32) return FX_MOD0 + (i & 3) * 8 + (i >> 2);   /* EA1 AT1 .. grouped by slot: EA1, EA2, EA3, EA4, AT1 ... */
    i -= 32;
    if (inst_type == IT_WAVSYNTH) return i < (int)sizeof WAV_CMDS ? WAV_CMDS[i] : -1;
    if (inst_type == IT_FMSYNTH) return i < (int)sizeof FM_CMDS ? FM_CMDS[i] : -1;
    if (inst_type == IT_SAMPLER) return i < (int)sizeof SMP_CMDS ? SMP_CMDS[i] : -1;
    if (inst_type == IT_MACROSYN) return i < (int)sizeof MAC_CMDS ? MAC_CMDS[i] : -1;
    if (inst_type == IT_DRUMSYN) return i < (int)sizeof DRUM_CMDS ? DRUM_CMDS[i] : -1;
    if (inst_type == IT_HYPERSYN) return i < (int)sizeof HYP_CMDS ? HYP_CMDS[i] : -1;
    return -1;
}

/* the heading the i-th offered command sits under (the help's SEQUENCER / MIXER / CURRENT INST). It depends
 * on the index alone, not the instrument: every type is offered the sequencer's then the mixer's, and its own
 * after them. */
int f8_cmd_section(int i)
{
    if (i < (int)sizeof SEQ_CMDS) return FXC_SEQ;
    i -= (int)sizeof SEQ_CMDS;
    return i < (int)sizeof MIX_CMDS ? FXC_MIX : FXC_INST;
}

const char *f8_inst_type_name(int t)
{
    static const char *N[] = { "NONE", "WAVSYNTH", "FMSYNTH", "SAMPLER", "MACROSYN", "DRUMSYN", "MIDI OUT",
                               "HYPERSYN" };
    return t >= 0 && t < IT_COUNT ? N[t] : "?";
}
const char *f8_mod_type_name(int t)
{
    static const char *N[] = { "OFF", "AHD ENV", "ADSR ENV", "DRUM ENV", "LFO", "TRIG ENV", "TRACKING" };
    return t >= 0 && t < MT_COUNT ? N[t] : "?";
}
const char *f8_mod_dest_name(int inst_type, int d)
{
    static const char *N[] = { "OFF", "VOLUME", "PITCH", "FINETUNE", "CUTOFF", "RES", "AMP", "PAN", "MOD AMT", "MOD RATE" };
    static const char *W[] = { "SIZE", "MULT", "WARP", "MIRROR", "-", "-", "-", "-" };
    static const char *F[] = { "MOD1", "MOD2", "MOD3", "MOD4", "-", "-", "-", "-" };
    static const char *S[] = { "START", "LOOP ST", "LENGTH", "DEGRADE", "-", "-", "-", "-" };
    static const char *X[] = { "TIMBRE", "COLOR", "REDUX", "DEGRADE", "-", "-", "-", "-" };
    static const char *D[] = { "DECAY", "TONE", "EXTRA", "LEVEL", "-", "-", "-", "-" };   /* (DP_DECAY..DP_LEVEL) */
    static const char *H[] = { "SHIFT", "SWARM", "WIDTH", "SUBOSC", "-", "-", "-", "-" };   /* (HP_SHIFT..HP_SUBOSC) */
    if (d == MD_MOD_BOTH) return "MOD BOTH";
    if (d == MD_MOD_BINV) return "MOD BINV";
    if (d < MD_ENGINE) return d >= 0 ? N[d] : "?";
    d -= MD_ENGINE;
    if (d >= 8) return "?";
    return inst_type == IT_WAVSYNTH ? W[d] : inst_type == IT_FMSYNTH ? F[d] : inst_type == IT_SAMPLER ? S[d] :
           inst_type == IT_MACROSYN ? X[d] : inst_type == IT_DRUMSYN ? D[d] : inst_type == IT_HYPERSYN ? H[d] : "-";
}
/* the MODS page's list, in the M8's order: OFF VOLUME PITCH FINETUNE, the engine's four, CUTOFF RES AMP PAN,
 * then the four that act on the next slot -- not the numbers' order (MOD BOTH / BINV were added after the
 * engine's block, so a saved song's numbers kept their meaning) */
static const uint8_t DEST_ORDER[MD_OFFERED] = {
    MD_OFF, MD_VOL, MD_PIT, MD_FINE, MD_ENGINE, MD_ENGINE + 1, MD_ENGINE + 2, MD_ENGINE + 3,
    MD_CUTOFF, MD_RES, MD_AMP, MD_PAN, MD_MOD_AMT, MD_MOD_RATE, MD_MOD_BOTH, MD_MOD_BINV };
int f8_mod_dest_at(int i) { return i >= 0 && i < MD_OFFERED ? DEST_ORDER[i] : MD_OFF; }
int f8_mod_dest_index(int d)
{
    for (int i = 0; i < MD_OFFERED; i++) if (DEST_ORDER[i] == d) return i;
    return 0;
}
const char *f8_opmod_name(int v)
{
    static const char *T[FMT_COUNT] = { "LEV", "RAT", "PIT", "FBK" };
    static char b[8];
    if (v <= 0 || v >= FM_OPMOD_COUNT) return "OFF";
    v--;
    b[0] = (char)('1' + v / FMT_COUNT); b[1] = ' ';
    memcpy(b + 2, T[v % FMT_COUNT], 4);
    return b;
}
const char *f8_shape_name(int s)
{
    static const char *N[] = { "PULSE 12%", "PULSE 25%", "PULSE 50%", "PULSE 75%", "SAW", "TRIANGLE", "SINE",
                               "NOISE PITCHED", "NOISE", "OVERFLOW" };
    return s >= 0 && s < WS_SHAPES ? N[s] : "?";
}
const char *f8_play_name(int m)
{
    static const char *N[] = { "FWD", "REV", "FWDLOOP", "REVLOOP", "FWD PP", "REV PP", "OSC", "OSC REV", "OSC PP",
                               "REPITCH", "REP REV", "REP PP", "REP BPM", "BPM REV", "BPM PP" };
    return m >= 0 && m < SM_MODES ? N[m] : "?";
}
const char *f8_lim_name(int l)
{
    static const char *N[] = { "CLIP", "SIN", "FOLD", "WRAP", "POST", "POST:AD", "POST:W1", "POST:W2", "POST:W3" };
    return l >= 0 && l < LIM_COUNT ? N[l] : "?";
}
const char *f8_djt_name(int t)
{
    static const char *N[] = { "LP/HP", "LP/BS", "BS/HP" };
    return t >= 0 && t < DJT_COUNT ? N[t] : "?";
}
const char *f8_filter_name(int f)
{
    static const char *N[] = { "OFF", "LOWPASS", "HIGHPASS", "BANDPASS", "BANDSTOP", "LP>HP", "ZDF LP", "ZDF HP" };
    return f >= 0 && f < FLT_COUNT ? N[f] : "?";
}
const char *f8_track_src_name(int s)
{
    static const char *N[] = { "NOTE", "VELOCITY", "VEL TAKEOVER" };
    return s >= 0 && s < TRK_SRCS ? N[s] : "?";
}
const char *f8_lfo_shape_name(int s)
{
    static const char *N[] = { "TRI", "SIN", "RAMP DN", "RAMP UP", "EXP DN", "EXP UP", "SQU DN", "SQU UP", "RANDOM",
                               "DRUNK", "TRI T", "SIN T", "RAMP DN T", "RAMP UP T", "EXP DN T", "EXP UP T", "SQU DN T",
                               "SQU UP T", "RANDOM T", "DRUNK T" };
    return s >= 0 && s < LFO_SHAPES ? N[s] : "?";
}
const char *f8_lfo_trig_name(int t)
{
    static const char *N[] = { "FREE", "RETRIG", "HOLD", "ONCE" };
    return t >= 0 && t < LFO_TRIGS ? N[t] : "?";
}

void model_inst_default(f8_inst_t *in, int type)
{
    memset(in, 0, sizeof *in);
    in->type = (uint8_t)type;
    memset(in->name, '-', F8_NAME - 1);
    in->transp = 1;
    in->tic = 1;
    in->cutoff = 0xFF;
    in->dry = 0xC0;
    in->amp = 0;
    in->lim = LIM_CLIP;
    in->pan = 0x80;
    for (int m = 0; m < 4; m++) {
        in->mod[m].amt = 0xFF;
        in->mod[m].c = 0x80;            /* AHD DEC 80 */
    }
    in->mod[0].type = in->mod[1].type = MT_AHD;
    in->mod[0].dest = MD_VOL;           /* (the M8's default: the first envelope opens the volume) */
    in->mod[2].type = in->mod[3].type = MT_LFO;
    in->mod[2].amt = in->mod[3].amt = 0x7F; /* (an LFO's amount is signed) */
    in->mod[2].a = in->mod[3].a = LFO_TRI;
    in->mod[2].c = in->mod[3].c = 0x10; /* LFO FREQ 10 */
    in->mod[2].b = in->mod[3].b = LFO_FREE;
    if (type == IT_WAVSYNTH) {
        in->p[WP_SHAPE] = WS_PULSE50;
        in->p[WP_SIZE] = 0;
        in->p[WP_MIRROR] = 0;
    } else if (type == IT_FMSYNTH) {
        in->p[FP_ALGO] = 0;
        for (int o = 0; o < 4; o++) {
            in->p[FP_OP + o * FP_OP_SIZE + FP_OP_SHAPE] = 0;
            in->p[FP_OP + o * FP_OP_SIZE + FP_OP_RATIO] = 0x10;   /* 1.00 */
            in->p[FP_OP + o * FP_OP_SIZE + FP_OP_LEVEL] = 0x80;
        }
        in->p[FP_MOD] = 0xFF;
    } else if (type == IT_SAMPLER) {
        in->p[SP_SAMPLE] = 13;          /* KIT, sliced: a hit a key from the start (SLICE OFF: one sample, pitched) */
        in->p[SP_SLICE] = 1;
        in->p[SP_LENGTH] = 0xFF;
        in->p[SP_DETUNE] = 0x80;
        in->p[SP_STEPS] = 0x10;
        in->mod[0].dest = MD_OFF;       /* (a hit plays out whole: no envelope closes it) */
        in->transp = 0;                 /* (a kit's keys are its slices: a scale snapping them picks other drums. A
                                         * bank sample picked takes it on again: ui.c's SAMPLE) */
    } else if (type == IT_MACROSYN) {
        in->p[XP_TIMBRE] = in->p[XP_COLOR] = 0x80;   /* (CSAW, the middle of both) */
    } else if (type == IT_DRUMSYN) {
        in->p[DP_MODEL] = 0;            /* the kick (DR_PUNCH, the first of Felucca's types) */
        in->p[DP_DECAY] = 0x80;         /* 80: Felucca's designed sound (its 64) */
        in->p[DP_TONE] = 0x80;
        in->p[DP_EXTRA] = 0x80;         /* the type's fourth control (the kick's DRIVE here) */
        in->p[DP_LEVEL] = 0x80;
        in->mod[0].dest = MD_OFF;       /* no envelope closes a drum hit */
        in->transp = 0;                 /* (a drum does not follow the scale: MAKE KIT's pieces keep their pitch) */
    } else if (type == IT_HYPERSYN) {
        in->p[HP_CHORD] = 0;
        in->p[HP_SHIFT] = 0;            /* (offsets 1-3: the bank chord's first triad) */
        in->p[HP_SWARM] = 0x40;
        in->p[HP_WIDTH] = 0x80;
        in->p[HP_SUBOSC] = 0;           /* (off) */
        in->p[HP_SHAPE] = 0;            /* (SAW) */
        in->p[HP_SCALE] = HP_SCALE_TRACK;   /* the track's, the M8's 00: a song in a scale plays its chords (a
                                             * CHROMATIC one counts the steps as semitones) */
    } else if (type == IT_MIDIOUT) {
        const uint8_t *CC = MIDI_CC_DEFAULT;
        in->p[MP_CHAN] = 1;
        in->p[MP_BANK] = in->p[MP_PROG] = MIDI_OFF;
        for (int i = 0; i < MIDI_CCS; i++) { in->p[MP_CC + i] = CC[i]; in->p[MP_CCV + i] = MIDI_OFF; }
        in->p[MP_SCALE] = HP_SCALE_TRACK;   /* the track's, as HYPERSYN's: a CRD the same chord on either */
        for (int m = 0; m < 4; m++) in->mod[m].type = MT_OFF;
    }
}

/* mod wheel, breath, volume, pan, expression, sustain, resonance, cutoff, attack, release */
const uint8_t MIDI_CC_DEFAULT[MIDI_CCS] = { 1, 2, 7, 10, 11, 64, 71, 74, 73, 72 };

/* ---- scales (the M8's Scale view, manual p. 28): the project's sixteen, and their quantizer ----
 *
 * The M8 preloads 92 factory scales from /Scales/Factory on its SD card (p. 28). The FM-1 has no card, so a set
 * of sixteen is compiled in: slot 00 is the chromatic, the M8's default scale -- snapping against it moves
 * nothing, so a song with no SCA/SCG and no transpose is untouched by scales. */
static const char SCALE_NAMES[16][F8_NAME] = {
    "CHROMATIC", "MAJOR", "MINOR", "HARM MIN", "MELOD MIN", "MAJ PENT", "MIN PENT", "BLUES",
    "DORIAN", "PHRYGIAN", "LYDIAN", "MIXOLYD", "LOCRIAN", "WHOLE TONE", "HALFWH DIM", "HARM MAJ"
};
/* each scale's enabled intervals (the pitch classes from the root; -1 ends the list) */
static const int SCALE_IV[16][13] = {
    {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, -1},   /* CHROMATIC */
    {0, 2, 4, 5, 7, 9, 11, -1},                   /* MAJOR */
    {0, 2, 3, 5, 7, 8, 10, -1},                   /* MINOR (natural) */
    {0, 2, 3, 5, 7, 8, 11, -1},                   /* HARM MIN */
    {0, 2, 3, 5, 7, 9, 11, -1},                   /* MELOD MIN */
    {0, 2, 4, 7, 9, -1},                          /* MAJ PENT */
    {0, 3, 5, 7, 10, -1},                         /* MIN PENT */
    {0, 3, 5, 6, 7, 10, -1},                      /* BLUES */
    {0, 2, 3, 5, 7, 9, 10, -1},                   /* DORIAN */
    {0, 1, 3, 5, 7, 8, 10, -1},                   /* PHRYGIAN */
    {0, 2, 4, 6, 7, 9, 11, -1},                   /* LYDIAN */
    {0, 2, 4, 5, 7, 9, 10, -1},                   /* MIXOLYD */
    {0, 1, 3, 5, 6, 8, 10, -1},                   /* LOCRIAN */
    {0, 2, 4, 6, 8, 10, -1},                      /* WHOLE TONE */
    {0, 1, 3, 4, 6, 7, 9, 10, -1},                /* HALFWH DIM (minor) */
    {0, 2, 4, 5, 7, 8, 11, -1},                   /* HARM MAJ */
};
static void factory_at(int i, f8_scale_t *out)
{
    memset(out, 0, sizeof *out);
    memcpy(out->name, SCALE_NAMES[i], F8_NAME);
    for (int k = 0; SCALE_IV[i][k] >= 0; k++) out->en[SCALE_IV[i][k]] = 1;
}
void model_scale_at(int i)
{
    if (i >= 0 && i < 16) factory_at(i, &prj.scales[i]);
}
void model_scale_factory(int i, f8_scale_t *out) { if (i >= 0 && i < 16) factory_at(i, out); }
void model_scales(void)
{
    prj.key = 0; prj.scale = 0;                       /* C, the default scale */
    for (int i = 0; i < 16; i++) model_scale_at(i);
}

/* the factory bank chords, in scale steps (so under a seven-note scale they are the key's own chords: a triad on
 * D in C major is D F A; under the chromatic scale they count semitones, and CHD 47 is the major triad there).
 * At most F8_CHORD_N each; 99 ends the list. */
static const int8_t CHORD_FACTORY[F8_CHORDS][F8_CHORD_N + 1] = {
    { 2, 4, 99 },                       /* 00 triad */
    { 2, 4, 6, 99 },                    /* 01 seventh */
    { 1, 4, 99 },                       /* 02 sus2 */
    { 3, 4, 99 },                       /* 03 sus4 */
    { 2, 4, 8, 99 },                    /* 04 add9 */
    { 2, 4, 5, 99 },                    /* 05 sixth */
    { 2, 4, 6, 8, 99 },                 /* 06 ninth */
    { 2, 4, 6, 8, 10, 99 },             /* 07 eleventh */
    { 2, 4, 6, 8, 10, 12 },             /* 08 thirteenth */
    { 4, 7, 99 },                       /* 09 power: the fifth and the octave */
    { 7, 14, 99 },                      /* 0A octaves */
    { 2, 4, 7, 99 },                    /* 0B triad and the octave */
    { 4, 9, 99 },                       /* 0C open: the fifth and the tenth */
    { 3, 6, 99 },                       /* 0D quartal: fourths */
    { -3, -5, 99 },                     /* 0E triad below: the root on top */
    { -7, 2, 4, 99 },                   /* 0F triad over the octave below */
};
void model_chord_factory(int i, int8_t *out)
{
    if (i < 0 || i >= F8_CHORDS) return;
    int k = 0;
    for (; k < F8_CHORD_N && CHORD_FACTORY[i][k] != 99; k++) out[k] = CHORD_FACTORY[i][k];
    for (; k < F8_CHORD_N; k++) out[k] = F8_CHORD_OFF;
}
void model_chord_at(int i) { if (i >= 0 && i < F8_CHORDS) model_chord_factory(i, prj.chords[i]); }
void model_chords(void) { for (int i = 0; i < F8_CHORDS; i++) model_chord_at(i); }

int floormod(int a, int b) { int r = a % b; if (r < 0) r += b; return r; }

int scale_nearest(int r, const f8_scale_t *s)
{
    int best = -1, score = 99;
    r = floormod(r, 12);
    for (int i = 0; i < 12; i++) {
        if (!s->en[i]) continue;
        int up = (i - r + 12) % 12, dn = (r - i + 12) % 12;
        int sc = (up < dn ? up : dn) * 2 + (up > dn ? 1 : 0);   /* a halfway tie goes up */
        if (sc < score) { best = i; score = sc; }
    }
    return best;
}

/* The move from the pitch class r to the interval i (the distances scale_nearest weighed, the up side on a tie):
 * a signed semitone count, so the note keeps its own octave -- rebuilding it as key + 12 * octave + i would send
 * a note that snaps across the root an octave the wrong way (B against C min pent up to C, 11 semitones down). */
static int scale_move(int r, int i)
{
    int up = (i - r + 12) % 12, dn = (r - i + 12) % 12;
    return up <= dn ? up : -dn;
}

void scale_note(int n, int key, const f8_scale_t *s, int *out_note, int *out_det)
{
    int r = floormod(n - key, 12);
    int i = scale_nearest(r, s);
    if (i < 0) { *out_note = n; *out_det = 0; return; }   /* (a scale with no intervals: as written) */
    *out_note = n + scale_move(r, i);
    *out_det = s->det[i];
}

int scale_off(int off, const f8_scale_t *s)
{
    int r = floormod(off, 12);
    int i = scale_nearest(r, s);
    if (i < 0) return off;
    return off + scale_move(r, i);
}

void model_new(void)
{
    memset(&prj, 0, sizeof prj);
    memset(prj.name, '-', F8_NAME - 1);
    prj.tempo = 120;
    prj.clock_out = 1;
    prj.key_base = F8_NONE;             /* (no KEYS block: the keys follow the row's bank) */
    prj.vol_main = 0xFF;
    prj.vol_cho = prj.vol_del = prj.vol_rev = 0xFF;
    prj.lim = 0; prj.djf = 0x80; prj.ott = 0;
    prj.soft_clip = 0; prj.lim_atk = 0; prj.lim_rel = 0; prj.dj_res = 0x40; prj.dj_type = DJT_LPHP;
    prj.ott_time = 0x80; prj.ott_color = 0x80;   /* (the limiter off, the DJ filter off, no OTT: the M8's defaults) */
    /* the main mix's EQ: three bands that leave the sound alone -- a bell or a shelf at 0 dB passes it exactly
     * (and costs nothing: eq.c skips it). Not a LOWCUT: a cut is never flat, whatever its gain, and one at 50 hz,
     * Q 0x50, lifted a kick's peak to twice itself and pushed the mix past the limiter */
    prj.eq_gain[0] = 0; prj.eq_freq[0] = 50;    prj.eq_q[0] = 0x50; prj.eq_type[0] = EQT_BELL;   prj.eq_mode[0] = EQM_STEREO;
    prj.eq_gain[1] = 0; prj.eq_freq[1] = 1547;  prj.eq_q[1] = 0x64; prj.eq_type[1] = EQT_BELL;   prj.eq_mode[1] = EQM_STEREO;
    prj.eq_gain[2] = 0; prj.eq_freq[2] = 5000;  prj.eq_q[2] = 0x50; prj.eq_type[2] = EQT_HISHELF; prj.eq_mode[2] = EQM_STEREO;
    /* MIDI IN, all off: a new song answers nothing until it is set up (see the block in model.h) */
    prj.midi_sync_in = 0; prj.midi_rec_chan = 0; prj.midi_rec_vel = 0; prj.midi_rec_del = 0; prj.midi_cue_chan = 0;
    for (int t = 0; t < F8_TRACKS; t++) {
        prj.midi_ch[t] = 0; prj.midi_tinst[t] = F8_NONE; prj.midi_tpg[t] = 0; prj.midi_tmode[t] = MM_MONO;
    }
    /* The send effects start as a room you can hear: a chorus, a delay a beat long with three or four repeats and a
     * plate. Not zeros -- a page of zeros is an effect you cannot tell is there (DRUMSYN learned that). Their sends
     * are still 0 (the instruments decide), so a new song still sounds dry until something is sent. */
    prj.fx_p[FXE_MOD][FXP_TYPE] = MX_CHORUS;
    prj.fx_p[FXE_MOD][FXP_DEPTH] = 0x80; prj.fx_p[FXE_MOD][FXP_FREQ] = 0x40;   /* (±1.5 ms at 0.45 Hz: some 7
                                                                                 * cents of swing, an ensemble) */
    prj.fx_p[FXE_MOD][FXP_WIDTH] = 0x80; prj.fx_p[FXE_MOD][FXP_RSEND] = 0;
    prj.fx_p[FXE_DEL][FXP_TIME_L] = 0x10; prj.fx_p[FXE_DEL][FXP_TIME_R] = 0x10;   /* a beat each side */
    prj.fx_p[FXE_DEL][FXP_FB] = 0x60; prj.fx_p[FXE_DEL][FXP_WIDTH] = 0xC0;
    prj.fx_p[FXE_REV][FXP_SIZE] = 0x60; prj.fx_p[FXE_REV][FXP_DECAY] = 0x70;
    prj.fx_p[FXE_REV][FXP_DEPTH] = 0x20; prj.fx_p[FXE_REV][FXP_FREQ] = 0x10;
    prj.fx_p[FXE_REV][FXP_WIDTH] = 0x80;
    model_scales();                      /* the sixteen factory scales (slot 00: the chromatic, a no-op) */
    model_chords();                      /* the sixteen factory bank chords */
    for (int t = 0; t < F8_TRACKS; t++) prj.vol_track[t] = 0xFF;
    memset(prj.song, F8_NONE, sizeof prj.song);
    for (int c = 0; c < F8_CHAINS; c++) memset(prj.chains[c].phrase, F8_NONE, F8_STEPS);
    for (int p = 0; p < F8_PHRASES; p++)
        for (int s = 0; s < F8_STEPS; s++)
            prj.phrases[p].s[s].note = prj.phrases[p].s[s].vel = prj.phrases[p].s[s].inst = F8_NONE;
    for (int t = 0; t < F8_TABLES; t++)
        for (int s = 0; s < F8_STEPS; s++)
            prj.tables[t].s[s].vel = F8_NONE;
    for (int g = 0; g < F8_GROOVES; g++) {
        memset(prj.grooves[g].t, F8_NONE, F8_STEPS);
        prj.grooves[g].t[0] = prj.grooves[g].t[1] = 6;
    }
    for (int i = 0; i < F8_INSTS; i++) model_inst_default(&prj.insts[i], IT_NONE);
    model_inst_default(&prj.insts[0], IT_WAVSYNTH);   /* (so the keys sound from the start) */
    memcpy(prj.insts[0].name, "INIT", 4);
}

int model_chain_empty(int c)
{
    for (int i = 0; i < F8_STEPS; i++)
        if (prj.chains[c].phrase[i] != F8_NONE) return 0;
    return 1;
}
/* no note to play (OFFs and commands are not notes): a rest. The M8 greys such chains on its song screen (manual
 * p. 9), so a silent chain kept for a track's place reads as one; model_chain_empty stays "no phrase at all", which
 * is what makes a chain free to reuse. */
int model_phrase_silent(int p)
{
    for (int i = 0; i < F8_STEPS; i++) if (prj.phrases[p].s[i].note < F8_NOTE_OFF) return 0;
    return 1;
}
int model_chain_silent(int c)
{
    for (int i = 0; i < F8_STEPS; i++) {
        int p = prj.chains[c].phrase[i];
        if (p != F8_NONE && !model_phrase_silent(p)) return 0;
    }
    return 1;
}
int model_phrase_empty(int p)
{
    for (int i = 0; i < F8_STEPS; i++) {
        const f8_step_t *s = &prj.phrases[p].s[i];
        if (s->note != F8_NONE || s->inst != F8_NONE || s->vel != F8_NONE || s->fx[0].cmd || s->fx[1].cmd ||
            s->fx[2].cmd)
            return 0;
    }
    return 1;
}
int model_table_empty(int t)
{
    for (int i = 0; i < F8_STEPS; i++) {
        const f8_tstep_t *s = &prj.tables[t].s[i];
        if (s->n || s->vel != F8_NONE || s->fx[0].cmd || s->fx[1].cmd || s->fx[2].cmd) return 0;
    }
    return 1;
}
int model_chain_len(int c)
{
    int n = 0;
    while (n < F8_STEPS && prj.chains[c].phrase[n] != F8_NONE) n++;
    return n;
}
/* a free chain: empty and in no song cell; a free phrase: empty and in no chain (else two tracks given a "new"
 * one in a row would share it) */
static int chain_in_song(int c)
{
    for (int r = 0; r < F8_SONG_ROWS; r++)
        for (int t = 0; t < F8_TRACKS; t++) if (prj.song[r][t] == c) return 1;
    return 0;
}
static int phrase_in_chain(int p)
{
    for (int c = 0; c < F8_CHAINS; c++)
        for (int i = 0; i < F8_STEPS; i++) if (prj.chains[c].phrase[i] == p) return 1;
    return 0;
}
int model_free_chain(void)
{
    for (int c = 0; c < F8_CHAINS; c++) if (model_chain_empty(c) && !chain_in_song(c)) return c;
    return -1;
}
int model_free_phrase(void)
{
    for (int p = 0; p < F8_PHRASES; p++) if (model_phrase_empty(p) && !phrase_in_chain(p)) return p;
    return -1;
}
/* the first instrument the phrases of track t's chains name (-1: none); and whether any other track's do name i */
static int track_names(int t, int i)        /* i < 0: the first one named; else 1 if i is named */
{
    for (int r = 0; r < F8_SONG_ROWS; r++) {
        int c = prj.song[r][t];
        if (c == F8_NONE) continue;
        for (int k = 0; k < F8_STEPS; k++) {
            int p = prj.chains[c].phrase[k];
            if (p == F8_NONE) continue;
            for (int s = 0; s < F8_STEPS; s++) {
                int n = prj.phrases[p].s[s].inst;
                if (n == F8_NONE) continue;
                if (i < 0) return n;
                if (n == i) return 1;
            }
        }
    }
    return i < 0 ? -1 : 0;
}
int model_track_inst(int t) { return track_names(t, -1); }
/* every instrument's tracks at once (bit t: track t's chains' phrases name it), for the pool's page: the song walked
 * once into each phrase's tracks, then each phrase's steps once -- not track_names a row at a time */
void model_inst_tracks(uint8_t out[F8_INSTS])
{
    static uint8_t ph[F8_PHRASES];
    memset(ph, 0, sizeof ph);
    memset(out, 0, F8_INSTS);
    for (int r = 0; r < F8_SONG_ROWS; r++)
        for (int t = 0; t < F8_TRACKS; t++) {
            int c = prj.song[r][t];
            if (c == F8_NONE) continue;
            for (int k = 0; k < F8_STEPS; k++) {
                int p = prj.chains[c].phrase[k];
                if (p != F8_NONE) ph[p] |= (uint8_t)(1u << t);
            }
        }
    for (int p = 0; p < F8_PHRASES; p++) {
        if (!ph[p]) continue;
        for (int s = 0; s < F8_STEPS; s++) {
            int n = prj.phrases[p].s[s].inst;
            if (n != F8_NONE) out[n & 0x7F] |= ph[p];
        }
    }
}
int model_inst_on_other_track(int i, int t)
{
    for (int o = 0; o < F8_TRACKS; o++) if (o != t && track_names(o, i)) return 1;
    return 0;
}
/* whether a song cell of another track than t holds chain c; a chain there holds phrase p */
int model_chain_on_other_track(int c, int t)
{
    for (int r = 0; r < F8_SONG_ROWS; r++)
        for (int o = 0; o < F8_TRACKS; o++) if (o != t && prj.song[r][o] == c) return 1;
    return 0;
}
int model_phrase_on_other_track(int p, int t)
{
    for (int r = 0; r < F8_SONG_ROWS; r++)
        for (int o = 0; o < F8_TRACKS; o++) {
            int c = prj.song[r][o];
            if (o == t || c == F8_NONE) continue;
            for (int k = 0; k < F8_STEPS; k++) if (prj.chains[c].phrase[k] == p) return 1;
        }
    return 0;
}
void model_phrase_clear(int p)
{
    memset(&prj.phrases[p], 0, sizeof prj.phrases[p]);
    for (int s = 0; s < F8_STEPS; s++) prj.phrases[p].s[s].note = prj.phrases[p].s[s].vel = prj.phrases[p].s[s].inst = F8_NONE;
}
void model_chain_clear(int c)
{
    memset(&prj.chains[c], 0, sizeof prj.chains[c]);
    memset(prj.chains[c].phrase, F8_NONE, F8_STEPS);
}
void model_table_clear(int t)
{
    memset(&prj.tables[t], 0, sizeof prj.tables[t]);
    for (int s = 0; s < F8_STEPS; s++) prj.tables[t].s[s].vel = F8_NONE;
}
static int phrase_uses(int p)
{
    int n = 0;
    for (int c = 0; c < F8_CHAINS; c++) for (int k = 0; k < F8_STEPS; k++) n += prj.chains[c].phrase[k] == p;
    return n;
}
static int chain_uses(int c)
{
    int n = 0;
    for (int r = 0; r < F8_SONG_ROWS; r++) for (int t = 0; t < F8_TRACKS; t++) n += prj.song[r][t] == c;
    return n;
}
int model_delete_phrase_at(int c, int row)
{
    int p = prj.chains[c].phrase[row];
    if (p == F8_NONE) return 0;
    int alone = phrase_uses(p) == 1;
    prj.chains[c].phrase[row] = F8_NONE;
    if (alone) model_phrase_clear(p);
    return alone;
}
int model_delete_chain_at(int row, int t)
{
    int c = prj.song[row][t];
    if (c == F8_NONE) return 0;
    int alone = chain_uses(c) == 1;
    prj.song[row][t] = F8_NONE;
    if (!alone) return 0;
    for (int k = 0; k < F8_STEPS; k++) {
        int p = prj.chains[c].phrase[k];
        if (p == F8_NONE) continue;
        int elsewhere = 0;              /* (another chain plays it) */
        for (int o = 0; o < F8_CHAINS && !elsewhere; o++)
            if (o != c) for (int j = 0; j < F8_STEPS; j++) if (prj.chains[o].phrase[j] == p) { elsewhere = 1; break; }
        if (!elsewhere) model_phrase_clear(p);
    }
    model_chain_clear(c);
    return 1;
}
int model_clone_phrase(int p)
{
    int q = model_free_phrase();
    if (q < 0 || p == F8_NONE) return -1;
    prj.phrases[q] = prj.phrases[p];
    return q;
}
int model_clone_chain(int c)
{
    int n = model_free_chain();
    if (n < 0 || c == F8_NONE) return -1;
    prj.chains[n] = prj.chains[c];      /* (the M8's clone: the chain alone, its phrases the same ones) */
    return n;
}
int model_clone_chain_deep(int c)
{
    int n = model_free_chain();
    if (n < 0 || c == F8_NONE) return -1;
    /* enough free phrases for each one the chain plays (counted first: a clone half made is none) */
    int distinct = 0, free_n = 0;
    for (int k = 0; k < F8_STEPS; k++) {
        int p = prj.chains[c].phrase[k], seen = 0;
        for (int j = 0; j < k; j++) if (prj.chains[c].phrase[j] == p) seen = 1;
        if (p != F8_NONE && !seen) distinct++;
    }
    for (int p = 0; p < F8_PHRASES; p++) if (model_phrase_empty(p) && !phrase_in_chain(p)) free_n++;
    if (free_n < distinct) return -1;
    prj.chains[n] = prj.chains[c];      /* (the rows then renumbered: each phrase's copy, made at its first row) */
    for (int k = 0; k < F8_STEPS; k++) {
        int p = prj.chains[c].phrase[k];
        if (p == F8_NONE) continue;
        int done = -1;
        for (int j = 0; j < k; j++) if (prj.chains[c].phrase[j] == p) { done = prj.chains[n].phrase[j]; break; }
        if (done < 0) {
            prj.chains[n].phrase[k] = F8_NONE;   /* (so the phrase it held is not counted as used by n) */
            int q = model_free_phrase();
            prj.phrases[q] = prj.phrases[p];
            done = q;
        }
        prj.chains[n].phrase[k] = (uint8_t)done;
    }
    return n;
}
/* a rest chain of len rows: a chain of one blank phrase len times -- the one already made if there is one (every
 * rest the same chain, as the M8's 00 or FE), else a new chain and phrase. -1: none free */
int model_rest_chain(int len)
{
    if (len < 1) len = 1;
    if (len > F8_STEPS) len = F8_STEPS;
    for (int c = 0; c < F8_CHAINS; c++) {
        if (model_chain_len(c) != len) continue;
        int p = prj.chains[c].phrase[0], same = 1;
        for (int i = 1; i < len; i++) same &= prj.chains[c].phrase[i] == p;
        if (same && model_phrase_empty(p)) return c;
    }
    int c = model_free_chain(), p = model_free_phrase();
    if (c < 0 || p < 0) return -1;
    for (int i = 0; i < len; i++) prj.chains[c].phrase[i] = (uint8_t)p;
    return c;
}
int model_free_inst(void)
{
    for (int i = 0; i < F8_INSTS; i++) if (prj.insts[i].type == IT_NONE) return i;
    return -1;
}
/* the first bank of 16 (00, 10, ... 70) whose instruments are all empty and that no phrase names, or -1: where a
 * kit goes (MAKE KIT), so it never overwrites an instrument or takes a number a phrase already plays */
int model_free_bank(void)
{
    static uint8_t named[F8_INSTS / 16];
    memset(named, 0, sizeof named);
    for (int p = 0; p < F8_PHRASES; p++)
        for (int s = 0; s < F8_STEPS; s++) {
            int n = prj.phrases[p].s[s].inst;
            if (n != F8_NONE) named[(n & 0x7F) / 16] = 1;
        }
    for (int b = 0; b < F8_INSTS / 16; b++) {
        if (named[b]) continue;
        int empty = 1;
        for (int i = 0; i < 16 && empty; i++) empty = prj.insts[b * 16 + i].type == IT_NONE;
        if (empty) return b * 16;
    }
    return -1;
}
int model_free_table(void)
{
    for (int t = 0x80; t < F8_TABLES; t++) if (model_table_empty(t)) return t;
    return -1;
}
int model_phrase_used_elsewhere(int p, int chain)
{
    int n = 0;
    for (int c = 0; c < F8_CHAINS; c++)
        for (int i = 0; i < F8_STEPS; i++)
            if (prj.chains[c].phrase[i] == p) {
                if (c != chain) return 1;
                n++;
            }
    return n > 1;
}

void model_note_name(char *dst, int note)
{
    static const char N[12][3] = { "C-", "C#", "D-", "D#", "E-", "F-", "F#", "G-", "G#", "A-", "A#", "B-" };
    if (note == F8_NONE) { memcpy(dst, "---", 4); return; }
    if (note == F8_NOTE_OFF) { memcpy(dst, "OFF", 4); return; }
    if (note > 127) { memcpy(dst, "???", 4); return; }
    dst[0] = N[note % 12][0];
    dst[1] = N[note % 12][1];
    dst[2] = (char)('0' + note / 12);   /* the M8's octaves: C-0 .. G-A; 10 shows as A */
    if (note / 12 >= 10) dst[2] = 'A';
    dst[3] = 0;
}
