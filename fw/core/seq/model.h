/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 F8 Tracker contributors */
/* F8 Tracker's project: the data an M8-style tracker edits and plays, whole in RAM.
 *
 *   song      256 rows x 8 tracks of chain numbers (F8_NONE: empty)
 *   chain     16 rows of phrase number + transpose
 *   phrase    16 steps of note, velocity, instrument and three FX commands
 *   table     16 rows of transpose, velocity and three FX commands; 00-7F each instrument's own, 80-FF free
 *   groove    16 tick counts a step (F8_NONE: end, loops)
 *   inst      128 instruments: a type, its parameters, mixer sends and four modulation slots
 *
 * Numbers are hex on the screens, as on the M8.
 *
 * SAVED BY NUMBER -- APPEND ONLY. A save (store/save.c) keeps these enums' values as bytes, so a value keeps its
 * number for good: a new one goes at the end (before the _COUNT), none is reordered or removed. IT_ MT_ MD_ LFO_
 * (shapes and triggers) LIM_ FLT_ WS_ SM_ FMT_ MX_ DJT_ EQT_ EQM_ MS_ MM_, the per-type layouts over inst.p (WP_
 * FP_ SP_ MP_ XP_ DP_ HP_) and FXE_ / FXP_ (fx_p's rows and columns). The FX commands are the exception: their
 * enum may be reordered, save.c's CMD_OF_ID numbers them (a new one at ITS end). save_test's golden save fails on
 * a renumbering. The structs may grow or shrink: a save is tagged records, not their image. */
#ifndef F8_MODEL_H
#define F8_MODEL_H
#include <stdint.h>

#define F8_TRACKS      8
#define F8_SONG_ROWS   256
#define F8_CHAINS      255     /* 00-FE */
#define F8_PHRASES     255     /* 00-FE */
#define F8_INSTS       128     /* 00-7F */
#define F8_TABLES      256     /* 00-7F the instruments' own, 80-FF free */
#define F8_GROOVES     32
#define F8_STEPS       16
#define F8_NONE        0xFF
#define F8_NOTE_OFF    0xFE    /* in a step's note: OFF */
#define F8_VEL_DEFAULT 0x64
#define F8_NAME        12
#define F8_PPQ         24      /* ticks a quarter note; 6 a step by default */
#define F8_CHORDS      16      /* the song's chord banks (CRD 00-0F) */
#define F8_MAPS        128     /* MIDI mappings a song holds (the M8's) */
#define F8_CHORD_N     6       /* a bank chord's offsets: with the root, CHORD_MAX's seven */
#define F8_CHORD_OFF   (-128)  /* a bank chord's offset unused (not F8_NONE: 0xFF is -1, one step down) */

typedef struct { uint8_t cmd, val; } f8_fx_t;                      /* cmd FX_NONE: empty */
typedef struct { uint8_t note, vel, inst; f8_fx_t fx[3]; } f8_step_t;   /* 9 B */
typedef struct { f8_step_t s[F8_STEPS]; uint8_t rot; } f8_phrase_t;   /* rot: the phrase plays from this row
                                            (the selection's whole-column rotation, recorded -- 0: from row 0) */
typedef struct { uint8_t phrase[F8_STEPS]; int8_t tsp[F8_STEPS]; } f8_chain_t;
typedef struct { uint8_t n, vel; f8_fx_t fx[3]; } f8_tstep_t;     /* n: transpose, signed in a byte; 8 B */
typedef struct { f8_tstep_t s[F8_STEPS]; } f8_table_t;
typedef struct { uint8_t t[F8_STEPS]; } f8_groove_t;

/* a scale (the M8's Scale view, manual p. 28): each of the 12 intervals either on (en) or off, and its detune
 * from the interval, in centi-semitones (-2400..2400). A scale is what note-related events are quantized
 * against (player.c: track_pitch); the sixteen a project has are prj.scales (00 the default: a new song's
 * factory set, which model_scales fills). */
typedef struct { char name[F8_NAME]; uint8_t en[12]; int16_t det[12]; } f8_scale_t;   /* 48 B */

/* instrument types */
enum { IT_NONE, IT_WAVSYNTH, IT_FMSYNTH, IT_SAMPLER, IT_MACROSYN, IT_DRUMSYN, IT_MIDIOUT, IT_HYPERSYN, IT_COUNT };

/* modulation slots */
enum { MT_OFF, MT_AHD, MT_ADSR, MT_DRUM, MT_LFO, MT_TRIG, MT_TRACK, MT_COUNT };
/* their destinations: the common ones, then the engine's own from MD_ENGINE (four used, eight kept), then MOD BOTH
 * and MOD BINV -- after the engine's block, not with MOD AMT / RATE, so that a song saved before them keeps its
 * engine destinations' numbers (the MODS page lists them in the M8's order, f8_mod_dest_at) */
enum { MD_OFF, MD_VOL, MD_PIT, MD_FINE, MD_CUTOFF, MD_RES, MD_AMP, MD_PAN, MD_MOD_AMT, MD_MOD_RATE, MD_ENGINE,
       MD_MOD_BOTH = MD_ENGINE + 8, MD_MOD_BINV, MD_COUNT };
#define MD_OFFERED 16                   /* the MODS page's list: OFF to PAN, the engine's four, the four MOD ones */
/* the LFO's shapes: the ten, FREQ counted in steps, then the same ten with FREQ in ticks (the M8's "T" ones: six
 * times as fast at the default groove). Before save REVISION 2 the ten counted in ticks: a load converts them. */
enum { LFO_TRI, LFO_SIN, LFO_RAMPDN, LFO_RAMPUP, LFO_EXPDN, LFO_EXPUP, LFO_SQUDN, LFO_SQUUP, LFO_RANDOM, LFO_DRUNK,
       LFO_TRI_T, LFO_SIN_T, LFO_RAMPDN_T, LFO_RAMPUP_T, LFO_EXPDN_T, LFO_EXPUP_T, LFO_SQUDN_T, LFO_SQUUP_T,
       LFO_RANDOM_T, LFO_DRUNK_T, LFO_SHAPES };
#define LFO_TICK LFO_TRI_T              /* (a shape from here on: FREQ in ticks; its form is shape - LFO_TICK's) */
/* Tracking's source (mod.src): the note, the velocity, or the velocity taking over -- the M8's VELOCITY TAKEOVER:
 * velocity drives the destination and no longer the volume */
enum { TRK_NOTE, TRK_VEL, TRK_VELTO, TRK_SRCS };
enum { LFO_FREE, LFO_RETRIG, LFO_HOLD, LFO_ONCE, LFO_TRIGS };
typedef struct {
    uint8_t type, dest, amt;
    uint8_t a, b, c, d;                 /* AHD: ATK HOLD DEC; ADSR: ATK DEC SUS REL; DRUM: PEAK BODY DEC;
                                         * LFO: OSC TRIG FREQ; TRIG: ATK HOLD DEC (d = SRC); TRACK: SRC LVAL HVAL */
    uint8_t src;                        /* TRIG: the source instrument (00-7F) or 80 + track; TRACK: 0 note, 1 vel */
} f8_mod_t;

/* an instrument: the common part, then 32 bytes the engine lays out (the WP_, FP_, SP_ and MP_ layouts over p) */
enum { LIM_CLIP, LIM_SIN, LIM_FOLD, LIM_WRAP, LIM_POST, LIM_POSTAD,
       LIM_POSTW1, LIM_POSTW2, LIM_POSTW3,     /* (after the filter: a fold, a sine fold, a double fold -- F8 Tracker's own
                                                * curves for the M8's POST:W1-W3, which its manual does not draw) */
       LIM_COUNT };
enum { FLT_OFF, FLT_LP, FLT_HP, FLT_BP, FLT_BS,
       FLT_LPHP,                        /* LP>HP: a low-pass, RES the cutoff of a one-pole high-pass after it */
       FLT_ZLP, FLT_ZHP,                /* ZDF LP / HP: the trapezoidal SVF (no oversampling, no drift at the top) */
       FLT_COUNT };
typedef struct {
    uint8_t type;
    char name[F8_NAME];
    uint8_t transp;                     /* 1: transposition applies */
    uint8_t tic;                        /* TABLE TIC: ticks a table step (0: a step a trigger) */
    uint8_t p[32];                      /* the engine's parameters */
    uint8_t filter, cutoff, res;
    uint8_t amp, lim, pan, dry, cho, del, rev;
    f8_mod_t mod[4];
} f8_inst_t;

/* WAVSYNTH's parameters, over inst.p */
enum { WS_PULSE12, WS_PULSE25, WS_PULSE50, WS_PULSE75, WS_SAW, WS_TRI, WS_SINE, WS_NOISE_PITCHED, WS_NOISE,
       WS_OVERFLOW, WS_SHAPES };
enum { WP_SHAPE, WP_SIZE, WP_MULT, WP_WARP, WP_MIRROR, WP_COUNT };
/* FMSYNTH's parameters, over inst.p: ALGO, then for each operator A-D: SHAPE, RATIO (semitone offset style, see fm.c),
 * LEVEL, FEEDBACK; then the four MOD macro values */
enum { FP_ALGO, FP_OP = 1, FP_OP_SHAPE = 0, FP_OP_RATIO = 1, FP_OP_LEVEL = 2, FP_OP_FB = 3, FP_OP_SIZE = 4,
       FP_MOD = FP_OP + 4 * FP_OP_SIZE,     /* (an operator 4 bytes: they were 3 apart, so FB was the next one's SHAPE) */
       FP_OPMOD = FP_MOD + 4 };             /* each operator's two MOD slots, A's first (8 bytes, to 28) */
/* an operator's MOD slot (the M8's): which of MOD1-4 drives what on it. 0 off; else 1 + source * 4 + target, the
 * source MOD1..4 (0-3), the target FMT_*: LEV scales the level from 0 to its own, RAT adds 0 to +16.00 to the
 * ratio, PIT adds 0 to +12 semitones, FBK scales the feedback from 0 to its own. (A song from before them reads 0:
 * off, the sound it had.) */
enum { FMT_LEV, FMT_RAT, FMT_PIT, FMT_FBK, FMT_COUNT };
#define FM_OPMOD_COUNT (1 + 4 * FMT_COUNT)
/* SAMPLER's parameters, over inst.p: the four a modulation slot reaches first (p[1..4], as every engine's), then
 * the rest. START, LOOP ST and LENGTH are 00-FF of the sample (or of its slice); LENGTH FF: to its end. */
enum { SP_SAMPLE, SP_START, SP_LOOP, SP_LENGTH, SP_DEGRADE, SP_PLAY, SP_SLICE, SP_DETUNE, SP_STEPS, SP_COUNT };
/* SAMPLE 00-0E the built-in fifteen, 0F-1E the sample bank's sixteen slots (U01-U16). SP_SID, p[9..10] (u16, low
 * byte first): the id of the bank sample SAMPLE was set to (store/bank.h's: its audio's CRC), so a bank rewritten
 * under the song is seen -- another sample in that slot plays nothing and INST. says MISSING; 0 for a built-in,
 * and for a slot that was empty when SAMPLE was set (it plays whatever is uploaded there).
 * (Two spare bytes of p: the instrument's size and its saves do not change.) */
#define SP_SID SP_COUNT
#define SMP_GONE 14                     /* (AMEN's, once: SAMPLE steps over it; a song that still has it is silent there) */
#define SMP_BANK_FIRST 15               /* (14 was a drum loop, BREAK then AMEN, gone 2026-12-28: its number stays
                                         * empty, so the bank's keep theirs in the songs saved with them) */
#define SMP_BANK_SLOTS 16
/* the play modes, the M8's: one-shots, loops (from LOOP ST to the end), ping-pongs, the loop region as an
 * oscillator's cycle (OSC), and the region locked to STEPS steps of the song's tempo (REP: the note still transposes,
 * BPM: it does not) */
enum { SM_FWD, SM_REV, SM_FWDLOOP, SM_REVLOOP, SM_FWDPP, SM_REVPP, SM_OSC, SM_OSCREV, SM_OSCPP, SM_REPITCH, SM_REPREV,
       SM_REPPP, SM_REPBPM, SM_BPMREV, SM_BPMPP, SM_MODES };
/* MIDI OUT's parameters, over inst.p: the channel (1-16), BANK and PROGRAM (MIDI_OFF: not sent), then the ten CC
 * slots A-J: their controller numbers, then their values (MIDI_OFF: not sent with a note). Over USB-MIDI. */
enum { MP_CHAN, MP_BANK, MP_PROG, MP_CC = 3, MP_CCV = 13,
       MP_SCALE = 23,                   /* the scale its chords count in, as HYPERSYN's SCALE (HP_SCALE_TRACK 00:
                                         * the track's; 01-10 the song's scales 00-0F) */
       MP_COUNT = 24 };
#define MIDI_OFF 0x80                   /* (one past 7F: a knob turns from 7F to OFF) */
#define MIDI_CCS 10
/* MACROSYN's parameters, over inst.p (Braids' oscillators, snd/macro.h): the SHAPE, then the four a modulation slot
 * reaches (TIMBRE, COLOR, REDUX, DEGRADE: DEGRADE where SAMPLER's is, so DEG serves both) */
enum { XP_SHAPE, XP_TIMBRE, XP_COLOR, XP_REDUX, XP_DEGRADE, XP_COUNT };
/* DRUMSYN's parameters, over inst.p (Felucca's drum voices, snd/drum.h): the MODEL, then the four the knobs turn
 * -- DECAY, TONE and the type's own fourth control (EXTRA), and LEVEL. The note picks the pitch and the velocity
 * the accent, as a drum machine's does. */
enum { DP_MODEL, DP_DECAY, DP_TONE, DP_EXTRA, DP_LEVEL, DP_COUNT };
/* HYPERSYN's parameters, over inst.p (the M8's Hypersynth, snd/hyper.h): the bank CHORD, then the four a
 * modulation slot reaches (SHIFT SWARM WIDTH SUBOSC), then the SCALE its offsets count in (the M8's: 00 the
 * track's, 01-10 one of the song's sixteen). CHORD is the bank chord a note
 * plays when its row (or the keys) names none. SHAPE: the tones' wave (hyper.h; 0 SAW, what a song from before it
 * reads). */
enum { HP_CHORD, HP_SHIFT, HP_SWARM, HP_WIDTH, HP_SUBOSC, HP_SCALE, HP_SHAPE, HP_COUNT };
#define HP_SCALE_TRACK 0x00             /* SCALE 00: the track's (its SCA, else the song's SCG, else the project's) */
#define HP_SCALE_SLOTS 0x10             /* SCALE 01-10: the song's scales 00-0F (the M8's numbering: save REVISION 4 on;
                                         * before it 00-0F were the slots and 10 the track's) */

/* The DJ filter's types (prj.dj_type): what it is below 80 / above 80 (the M8's three). */
enum { DJT_LPHP, DJT_LPBS, DJT_BSHP, DJT_COUNT };

/* The three send effects, in the order the mixer's returns are (MOD FX, DELAY, REVERB). */
enum { FXE_MOD, FXE_DEL, FXE_REV, FXE_COUNT };
/* An effect setting's row (prj.fx_p[effect][]). A byte no effect of the three uses is drawn nowhere, never shown
 * dead: MOD FX has no time or decay, the delay no size, the reverb no feedback (its DECAY is its feedback). */
enum { FXP_TYPE,       /* MOD FX: the kind (MX_CHORUS / MX_FLANGER / MX_PHASER); unused elsewhere */
       FXP_DEPTH,      /* MOD DEPTH: how far the pitch (MOD FX) or the line lengths (REVERB) swing */
       FXP_FREQ,       /* MOD FREQ: how fast they swing */
       FXP_TIME_L,     /* DELAY: TIME L -- high nibble beats, low nibble sixteenths of a beat */
       FXP_TIME_R,     /* DELAY: TIME R, the same rule (the two different is what makes the ping-pong limp) */
       FXP_FB,         /* DELAY: the repeats' level, FF a long tail, 00 the dry send alone */
       FXP_SIZE,       /* REVERB: the room (its line lengths) */
       FXP_DECAY,      /* REVERB: how long the tail lasts (the network's feedback) */
       FXP_SHIM,       /* REVERB: SHIMMER: the tail fed back an octave up */
       FXP_WIDTH,      /* all three: 00 both channels the same (mono), FF as wide as it gets */
       FXP_RSEND,      /* MOD FX and DELAY: their own wet sent on into the reverb */
       FXP_COUNT };
/* MOD FX's kinds (FXP_TYPE). The M8's three: a chorus (a long swing, no feedback), a flanger (a short swing and
 * feedback, so its sweeps comb), a phaser (no delay line at all: all-pass stages). */
enum { MX_CHORUS, MX_FLANGER, MX_PHASER, MX_COUNT };

/* The main mix's EQ bands (prj.eq_*): the M8's three shapes, plus the manual's other four. */
enum { EQT_LOWCUT, EQT_LOWSHELF, EQT_BELL, EQT_BANDPASS, EQT_HISHELF, EQT_HICUT, EQT_ALLPASS, EQT_COUNT };
/* A band's mode (EQM_*): what of the stereo pair it acts on. */
enum { EQM_STEREO, EQM_MID, EQM_SIDE, EQM_LEFT, EQM_RIGHT, EQM_COUNT };
#define EQ_BANDS 3

/* A MIDI mapping: CC cc (its top bit: the byte is signed) sets the byte at offset off[0] | off[1] << 8 | off[2] << 16
 * in prj to lo + (hi - lo) x value / 127 -- a range that may run backwards -- held inside flo..fhi, the parameter's
 * own range as its page has it (an ENUM's last name, not 255). */
typedef struct { uint8_t cc, lo, hi, flo, fhi, off[3]; } f8_map_t;
#define F8_MAP_SIGNED 0x80

typedef struct {
    char name[F8_NAME];
    uint16_t tempo;                     /* BPM */
    int8_t transpose;
    uint8_t quantize;                   /* LIVE QUANTIZE: where a queued play takes over -- 0 the chain's end, else
                                         * every that many steps (player.c, q_due_at_end) */
    uint8_t clock_out;                  /* 1: MIDI clock, START and STOP out while playing */
    uint8_t vol_main, vol_track[F8_TRACKS], vol_cho, vol_del, vol_rev;
    /* the master's own stage (the M8's mixer: after the tracks, before MIX): LIM's amount (00 off), the DJ
     * filter's cutoff (80 off: below it a low-pass, above a high-pass), OTT's amount (above 80, MIX fades out) */
    uint8_t lim, djf, ott;
    /* ... and the rest of the M8's Limiter & Mix Scope view (F8 Tracker's LIMITER page): SOFT CLIP (1: a gentle
     * saturation after MIX, in place of the plain ceiling), the limiter's ATK (00-FF: 0-100 ms) and REL (00 AUTO,
     * 100-900 ms by how hard it presses; else 4-1000 ms), the DJ filter's RES and TYPE (DJT_*) */
    uint8_t soft_clip, lim_atk, lim_rel, dj_res, dj_type;
    /* OTT's TIME (its envelopes' speed: 00 10 %, 80 100 %, FF about 1000 %) and COLOR (its two bands: below 80 the
     * crossover lower and the low band lifted, above 80 higher and the high band; 80 even) */
    uint8_t ott_time, ott_color;
    /* the KEYS block (the instrument pool's OPTION, MAKE KIT): the I column's keys play the sixteen instruments from
     * this one, x0 on the first key; F8_NONE: they follow the bank of the row's instrument (ui.c's key_slot). (Here:
     * the byte that was the padding before the EQ's int16s) */
    uint8_t key_base;
    /* The main mix's 3-band parametric EQ (the M8's EQ Editor; slice A: the mix only, no banks yet). The
     * bands are the screen's LOW, MID, HIGH. Gain is signed centi-dB (-1200..1200 = -12..+12 dB; a cut's
     * is its passband's makeup), FREQ is hertz, Q is 1..127 (q = value/32), and TYPE / MODE are the EQT_ /
     * EQM_ below (a new song: the M8's house defaults, flat). */
    int16_t eq_gain[EQ_BANDS];
    uint16_t eq_freq[EQ_BANDS];
    uint8_t eq_q[EQ_BANDS], eq_type[EQ_BANDS], eq_mode[EQ_BANDS];
    /* MIDI IN (the M8's MIDI Settings are stored in the song, and so are these). Everything is off in a new
     * song: a song that has never been set up must not answer the first byte to arrive. */
    uint8_t midi_sync_in;               /* 0 off, else bits: 1 clock, 2 transport, 4 song position */
    uint8_t midi_rec_chan;              /* the record-note channel: 0 off, else 1-16 */
    uint8_t midi_rec_vel;               /* 1: a recorded note keeps the velocity it came with */
    uint8_t midi_rec_del;               /* 1: a held note records DEL, a short one KIL */
    uint8_t midi_map_chan;              /* CONTROL MAP CH: 0 off, else 1-16 -- the CCs the mappings (maps) answer */
    uint8_t midi_cue_chan;              /* SONGROW CUE CH: 0 off, else 1-16 -- a note on it cues the song row of
                                         * its number (playing: queued, in time; stopped: at once), and on that
                                         * channel does nothing else (no track, no recording) */
    uint8_t midi_ch[F8_TRACKS];        /* the channel a track answers on: 0 off, else 1-16 */
    uint8_t midi_tinst[F8_TRACKS];     /* INST#: the instrument that track plays (F8_NONE: its own) */
    uint8_t midi_tpg[F8_TRACKS];       /* 1: a program change picks that track's instrument */
    uint8_t midi_tmode[F8_TRACKS];     /* MM_MONO / MM_LEGATO / MM_POLY */
    /* The three send effects (the M8's Effect Settings view, under the mixer). Every effect reads its own row of
     * fx_p, whose meaning is FXP_* below: the same byte means a different thing to each effect, as the M8's
     * screen has it. A send's return volume is the mixer's vol_cho / vol_del / vol_rev. */
    uint8_t fx_p[FXE_COUNT][FXP_COUNT];
    /* the scales (the M8's Scale view): the project's KEY (the root of the default scale, edited on the scale
     * page) and its default SCALE (the PROJECT page's field), then the project's sixteen scales (a new song's:
     * the factory set, model_scales). SCA/SCG override per track and per song at play (player.c). */
    uint8_t key, scale;
    f8_scale_t scales[16];
    /* the chord banks (PLAN's CHORDS, step 4): sixteen chords, the song's -- the M8's Hypersynth keeps its own per
     * instrument, but an F8 Tracker instrument has 32 B of parameters -- each six offsets in the active scale's steps
     * (signed; F8_CHORD_OFF unused), added to a root as CHD's and ADD's are. CRD picks one per track (player.c);
     * the CHORDS page edits them; model_chords fills the factory set. */
    int8_t chords[F8_CHORDS][F8_CHORD_N];
    uint8_t song[F8_SONG_ROWS][F8_TRACKS];
    f8_chain_t chains[F8_CHAINS];
    f8_phrase_t phrases[F8_PHRASES];
    f8_table_t tables[F8_TABLES];
    f8_groove_t grooves[F8_GROOVES];
    f8_inst_t insts[F8_INSTS];
    /* MIDI mappings (the M8's MIDI Mapping view): a CC on CONTROL MAP CH sets a song byte, its 0-127 spread over
     * MIN..MAX. Packed: the first n_maps are used (a delete closes the gap), and only those are saved. */
    f8_map_t maps[F8_MAPS];
    uint8_t n_maps;
} f8_project_t;

extern f8_project_t prj;

/* ---- FX commands ----
 * A command is a byte: 0 none, then the sequencer's, the mixer's, the instruments' common ones, the modulation
 * slots' (8 each) and the engines' own. f8_cmd_name gives its three letters.
 *
 * The blocks below are contiguous and in the order f8_cmd_name's tests walk them (CMD_NAMES up to FX_MOD0,
 * MOD_CMD through FX_MOD_END, ENGINE_NAMES past it), so the tables beside them must stay in this order:
 * a new command goes IN its block, and the f8_cmd_name sweep in flow_test (every id named) catches it if
 * it does not. FX_COUNT is last: it is the number of commands, and the name tables' length. */
enum {
    FX_NONE,
    /* sequencer */
    FX_ARP, FX_CHA, FX_DEL, FX_GRV, FX_HOP, FX_KIL, FX_RND, FX_RNL, FX_RET, FX_REP, FX_NTH, FX_PSL, FX_PBN,
    FX_PVB, FX_PVX, FX_SNG, FX_SED, FX_TBL, FX_THO, FX_TIC, FX_TBX, FX_TPO, FX_TSP, FX_OFF,
    /* the sequencer's, the M8's own set (ours: nothing is claimed that the M8 does not have) */
    FX_GGR, FX_RTO, FX_RMX, FX_ARC,
    /* the scales' and the chords' (offered to every instrument as the M8's are: CHD's two digits and ADD's one
     * signed byte add notes to the step's own -- seq/chord.h counts them) */
    FX_SCA, FX_SCG, FX_CHD, FX_ADD,
    FX_CRD,                             /* a bank chord (prj.chords) on the track's notes, until the next CRD */
    FX_VMV, FX_VT1, FX_VT2, FX_VT3, FX_VT4, FX_VT5, FX_VT6, FX_VT7, FX_VT8, FX_VMX, FX_VDE, FX_VRE,
    /* the send effects' settings (prj.fx_p, the M8's X block: MOD FX, DELAY, REVERB) and the DJ filter's */
    FX_XMT, FX_XMM, FX_XMF, FX_XMW, FX_XMR, FX_XDT, FX_XDF, FX_XDW, FX_XDR,
    FX_XRS, FX_XRD, FX_XRM, FX_XRF, FX_XRW, FX_XRZ, FX_DJC, FX_DJR, FX_DJT,
    /* instrument, common */
    FX_VOL, FX_PIT, FX_FIN, FX_CUT, FX_RES, FX_AMP, FX_LIM, FX_PAN, FX_DRY, FX_CHO, FX_DEL_SEND, FX_REV, FX_FLT,
    /* the modulation slots: for slot n (0-3), FX_MOD0 + 8 n + k */
    FX_MOD0,
    FX_MOD_AMT = 0, FX_MOD_ATK, FX_MOD_HOLD, FX_MOD_DEC, FX_MOD_RETRIG, FX_MOD_LAMT, FX_MOD_LFREQ, FX_MOD_LTRIG,
    FX_MOD_END = FX_MOD0 + 32,
    /* WAVSYNTH */
    FX_SHP = FX_MOD_END, FX_SIZ, FX_MUL, FX_WRP, FX_MIR,
    /* FMSYNTH */
    FX_ALG, FX_FM1, FX_FM2, FX_FM3, FX_FM4, FX_FMA, FX_FMB, FX_FMC, FX_FMD,
    /* SAMPLER */
    FX_PLY, FX_STA, FX_LOP, FX_LEN, FX_SLI, FX_DEG,
    /* MIDI OUT: a CC slot's value now, a program change now */
    FX_CCA, FX_CCB, FX_CCC, FX_CCD, FX_CCE, FX_CCF, FX_CCG, FX_CCH, FX_CCI, FX_CCJ, FX_PGM,
    /* MACROSYN (and DEG, SAMPLER's) */
    FX_MSH, FX_TIM, FX_COL, FX_RDX,
    /* DRUMSYN: its MODEL DECAY TONE EXTRA LEVEL */
    FX_DMD, FX_DDC, FX_DTN, FX_DEX, FX_DLV,
    /* HYPERSYN: its SHIFT SWARM WIDTH SUBOSC (F8 Tracker's own: the M8 documents none) */
    FX_HSF, FX_HSW, FX_HWD, FX_HSB,
    /* F8 Tracker's own: the track's live rotation (the tail: old saves keep their numbers) */
    FX_ROT,
    /* the recorded performance (2026-12-04): what performance mode's keys write into the row while REC is on.
     * The sends have their own (SMX), a hold as the others: FX_REV and its like end at the next note that names its
     * instrument, which the key does not. */
    FX_RTG, FX_RVR, FX_GTG, FX_BND, FX_OCT, FX_SCU, FX_FLS, FX_SMX,
    FX_COUNT,                           /* the number of commands (the name tables' length; keep it last) */
};
/* (A save stores a command by its id in save.c's CMD_OF_ID, not by its place here: this enum's order is the
 * help's and free to change. A NEW COMMAND MUST ALSO BE ADDED TO THE END OF CMD_OF_ID -- save_test fails until it
 * is.) */
const char *f8_cmd_name(int cmd);      /* "ARP"; "---" for none */
/* the help's list one instrument's commands are read into: f8_cmd_for offers each command at most once, so
 * every command is the most it can ever hold. (It was 64, which silently dropped a synth's last 22.) */
#define FX_HELP_MAX FX_COUNT
const char *f8_cmd_name_full(int cmd); /* "ARPEGGIO": the name spelled out, for the help popup's title */
const char *f8_cmd_desc(int cmd);      /* what it does, one line (at most the footer's 40 columns) */
int f8_cmd_for(int inst_type, int i);  /* the i-th command an instrument type offers (the help list); -1 past the end */
/* the help's headings, as the M8 groups them: the sequencer's commands, the mixer's, then the instrument's */
enum { FXC_SEQ, FXC_MIX, FXC_INST, FXC_COUNT };
int f8_cmd_section(int i);             /* which heading the i-th offered command sits under */
const char *f8_inst_type_name(int t);
const char *f8_mod_type_name(int t);
const char *f8_mod_dest_name(int inst_type, int d);
int f8_mod_dest_at(int i);             /* the MODS page's i-th destination (0..MD_OFFERED-1), the M8's order */
int f8_mod_dest_index(int d);          /* and back: a destination's place in that list (0 for one not in it) */
const char *f8_opmod_name(int v);      /* an FM operator's MOD slot: "OFF", "1 LEV" .. "4 FBK" */
const char *f8_shape_name(int s);
const char *f8_lim_name(int l);
const char *f8_djt_name(int t);        /* "LP/HP", "LP/BS", "BS/HP" */
const char *f8_filter_name(int f);
const char *f8_lfo_shape_name(int s);
const char *f8_lfo_trig_name(int t);
const char *f8_track_src_name(int s);  /* "NOTE", "VELOCITY", "VEL TAKEOVER" */
const char *f8_play_name(int m);       /* SAMPLER's PLAY */
const char *drum_model_name(int m);     /* DRUMSYN's MODEL */

/* ---- MIDI IN (the settings the song holds) ---- */
enum { MS_CLOCK = 1, MS_TRANSPORT = 2, MS_SPP = 4 };   /* prj.midi_sync_in's bits */
enum { MM_MONO, MM_LEGATO, MM_POLY };                  /* prj.midi_tmode */
const char *f8_sync_in_name(int v);    /* "OFF", "CLOCK", "TRANSPORT", "TRANS+SPP", "CLK+TR+SPP" */
const char *f8_tmode_name(int m);      /* "MONO", "LEGATO", "POLY" */
const char *f8_fx_name(int e);         /* an effect's own name: "MOD FX", "DELAY", "REVERB" */
const char *f8_mx_name(int t);         /* MOD FX's kind: "CHORUS", "FLANGER", "PHASER" */
int f8_fx_nparam(int e);               /* how many parameters its page has */
int f8_fx_param(int e, int i);         /* the i'th one's FXP_*, or -1 */
const char *f8_fx_param_name(int e, int i);   /* and how the page names it */
const char *f8_midi_chan_name(int c);  /* "OFF", "1" .. "16" */

/* ---- the project ---- */
void model_new(void);                   /* an empty project: the defaults */
void model_inst_default(f8_inst_t *in, int type);   /* an instrument of type as the M8 makes one */
extern const uint8_t MIDI_CC_DEFAULT[];   /* MIDI OUT's ten CC slots' numbers, new */

/* ---- scales (the M8's Scale view) ---- */
void model_scales(void);                   /* the sixteen factory scales + the key/scale defaults (model_new's part) */
void model_scale_at(int i);                /* slot i to its factory scale (the scale page's reset, EDIT+OPTION) */
void model_chords(void);                   /* the sixteen factory bank chords (model_new's part) */
void model_chord_at(int i);
void model_scale_factory(int i, f8_scale_t *out);   /* slot i's factory scale into out (the song's untouched) */
void model_chord_factory(int i, int8_t *out);        /* bank chord i's factory offsets into out (F8_CHORD_N) */                /* bank chord i to its factory one (the CHORDS page's reset, REC held) */
int scale_nearest(int r, const f8_scale_t *s);   /* the enabled interval nearest the pitch class r (0-11), -1 if
                                                 * none are enabled (a scale with no intervals passes its notes
                                                 * through); a halfway tie goes up */
void scale_note(int n, int key, const f8_scale_t *s, int *out_note, int *out_det);   /* n against key, snapped to
                                                 * the scale; out_det the matched interval's detune (0 if none) */
int scale_off(int off, const f8_scale_t *s);   /* a semitone offset snapped to the scale's intervals, its octave kept */
int floormod(int a, int b);                 /* floor-modulo: non-negative result even for negative a */
int model_free_chain(void);             /* the first unused number, or -1 */
int model_free_phrase(void);
int model_free_inst(void);
int model_free_bank(void);              /* the first bank of 16 all empty and named by no phrase (its first), or -1 */
/* clearing and cloning (the UI's REC held and SEL held) */
void model_phrase_clear(int p);         /* its steps empty */
void model_chain_clear(int c);          /* its rows empty (the phrases kept) */
void model_table_clear(int t);
int model_delete_phrase_at(int c, int row);   /* row's phrase out of chain c, and emptied when no other row
                                         * or chain plays it (its number free again): 1 emptied, 0 only taken out */
int model_delete_chain_at(int row, int t);   /* the song cell's chain out, and, when no other cell plays it,
                                         * emptied with its phrases no other chain plays: 1 emptied, 0 only taken out */
int model_rest_chain(int len);          /* a chain of one blank phrase len times (the one made before if any), or -1 */
int model_clone_phrase(int p);          /* a copy in the first free phrase: its number, or -1 (none free) */
int model_clone_chain(int c);           /* a copy in the first free chain, playing the same phrases (the M8's clone):
                                         * its number, or -1 (none free) */
int model_clone_chain_deep(int c);      /* the same, its phrases copied too (the M8's deep clone; one copy each,
                                         * however often the chain plays it): its number, or -1 (not enough free) */
int model_track_inst(int track);        /* the first instrument the track's phrases name, or -1 */
int model_inst_on_other_track(int inst, int track);   /* 1: another track's phrases name it */
void model_inst_tracks(uint8_t out[F8_INSTS]);   /* each instrument's tracks (bit t: track t's phrases name it) */
int model_free_table(void);             /* 80-FF */
int model_chain_empty(int c);           /* no phrase in it */
int model_phrase_empty(int p);          /* no note, instrument or command */
int model_phrase_silent(int p);         /* no note to play (a rest: OFFs and commands are not notes) */
int model_chain_silent(int c);          /* none of its phrases has a note (the song view greys it) */
int model_table_empty(int t);
int model_chain_len(int c);             /* rows up to the first empty phrase */
int model_chain_on_other_track(int c, int t);        /* in a song cell of another track */
int model_phrase_on_other_track(int p, int t);       /* in a chain another track's song cells hold */
int model_phrase_used_elsewhere(int p, int chain);   /* in another chain, or twice in this one */
void model_note_name(char *dst, int note);           /* "C-4", "---", "OFF" (4 B) */

#endif
