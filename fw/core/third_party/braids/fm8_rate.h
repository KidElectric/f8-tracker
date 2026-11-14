// SPDX-License-Identifier: MIT
// FM-8: Braids' time constants counted in samples, for 44100 Hz (made by fw/tools/gen_braids.py).
#ifndef BRAIDS_FM8_RATE_H_
#define BRAIDS_FM8_RATE_H_

#define BRAIDS_SAMPLE_RATE 44100
#define BRAIDS_DECAY_3340 2627   // set_decay(3340) at 96 kHz
#define BRAIDS_DECAY_3072 2190   // set_decay(3072) at 96 kHz
#define BRAIDS_DECAY_4093 4089   // set_decay(4093) at 96 kHz
#define BRAIDS_DECAY_1536 484   // set_decay(1536) at 96 kHz
#define BRAIDS_DECAY_1200 283   // set_decay(1200) at 96 kHz
#define BRAIDS_DELAY_48 22   // set_delay(48) at 96 kHz
#define BRAIDS_DELAY_192 88   // set_delay(192) at 96 kHz
#define BRAIDS_RATE_SCALE_Q12 8916   // 96000 / 44100, Q12: a rate counted a sample
// set_decay(4092 + (decay >> 14)): its four values
#define BRAIDS_DECAY_4092_4 { 4087, 4089, 4092, 4094 }

#endif
