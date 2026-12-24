/* SPDX-License-Identifier: GPL-3.0-only */
/* DRUMSYN's twelve voices (sh fw/tests/run_drum_models.sh). Each one, played as a song (a two-note pattern on
 * track 1), must sound; and each one's own output -- the engine's, before the mix's limiter and soft ceiling,
 * which would hide it -- must never reach full scale, with every knob at its designed 80 and at both ends, the
 * note low and high. (The old engine hard-clipped a quarter of every tonal hit, and this test only asked
 * whether there was sound -- for eight of the twelve voices.) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plat.h"
#include "app.h"
#include "seq/model.h"
#include "seq/player.h"
#include "snd/voice.h"
#include "snd/drum.h"
#include "boot_blank.h"
static uint32_t now_ms;
uint32_t plat_ms(void){return now_ms;}
uint32_t plat_us(void){return now_ms*1000u;}
void plat_input(plat_input_t*in){memset(in,0,sizeof*in);}
uint32_t plat_notes(void){return 0;}
void plat_led(int id,uint8_t l){(void)id;(void)l;}
void plat_lcd_rows(int y,int h,const uint16_t*px){(void)y;(void)h;(void)px;}
int plat_screen_lost(void){return 0;}
void plat_cpu(plat_cpu_t*c,int r){memset(c,0,sizeof*c);(void)r;}
void plat_output(int m,int d){(void)m;(void)d;}
void plat_usb_gain(int d){(void)d;}
const uint8_t*plat_flash_ptr(uint32_t a){(void)a;return 0;}
int plat_flash_read(uint32_t a,void*d,uint32_t n){(void)a;(void)d;(void)n;return -1;}
int plat_flash_erase(uint32_t a){(void)a;return -1;}
int plat_flash_prog(uint32_t a,const void*s,uint32_t n){(void)a;(void)s;(void)n;return -1;}
uint32_t plat_fw_end(void){return 0x50000;}
int plat_sysex_send(const uint8_t*m,uint32_t n){(void)m;(void)n;return 0;}
int plat_battery(void){return -1;}
void plat_fault(const char*w){fprintf(stderr,"FAULT: %s\n",w);exit(2);}
int main(void){
  int fails=0;
  boot_blank();
  for(int m=0;m<DRUM_MODES;m++){
    model_inst_default(&prj.insts[0],IT_DRUMSYN);
    prj.insts[0].p[0]=(uint8_t)m;
    prj.insts[0].p[1]=0x80;prj.insts[0].p[2]=0x80;prj.insts[0].p[3]=0x80;prj.insts[0].p[4]=0x80;
    f8_phrase_t*p=&prj.phrases[0];
    for(int s=0;s<16;s++){p->s[s].note=(uint8_t)(33+(s%2?3:0));p->s[s].vel=0x7F;if(s==0)p->s[s].inst=0;}
    prj.chains[0].phrase[0]=0;
    for(int t=1;t<F8_TRACKS;t++){prj.chains[t].phrase[0]=0xFF;prj.song[0][t]=0xFF;}
    prj.song[0][0]=0;prj.tempo=240;
    player_play_song(0);
    int halves=1*PLAT_RATE/PLAT_HALF;
    int16_t*buf=malloc((size_t)halves*PLAT_HALF*4);
    int32_t peak=0;long nz=0;
    for(int h=0;h<halves;h++){app_audio(buf+h*PLAT_HALF*2,PLAT_HALF);now_ms+=6;if(h%4==0)app_poll();for(int i=0;i<PLAT_HALF*2;i++){int v=buf[h*PLAT_HALF*2+i];if(v<0)v=-v;if(v>peak)peak=v;if(v)nz++;}}
    free(buf);
    player_stop();
    for(int h=0;h<20;h++){int16_t b2[PLAT_HALF*2];app_audio(b2,PLAT_HALF);now_ms+=6;}
    /* the engine alone, on a voice the player does not use: a sample at +-full scale is a clip */
    int32_t epk=0;long full=0;
    static const int KN[3]={0x80,0x00,0xFF};
    const int ev=SND_VOICES-2;
    for(int k=0;k<3;k++)for(int n=0;n<2;n++){
      drum_strike(ev,m,n?72:33,127,KN[k],KN[k],KN[k],KN[k]);
      for(int b=0;b<PLAT_RATE/64&&!drum_done(ev);b++){
        int16_t o[64];memset(o,0,sizeof o);drum_render(ev,o,64);
        for(int i=0;i<64;i++){int v=o[i];if(v<0)v=-v;if(v>epk)epk=v;if(v>=32767)full++;}
      }
    }
    int ok=peak>1000&&nz>1000&&full==0;
    printf("model %2d %-10s: mix peak %5d nz %6ld | engine peak %5d, at full scale %ld%s\n",m,drum_model_name(m),(int)peak,nz,(int)epk,full,ok?"":"  FAIL");
    if(!ok)fails++;
  }
  printf("drum models: %d of %d %s\n",DRUM_MODES-fails,DRUM_MODES,fails?"FAILED":"all sound, none clips");
  return fails?1:0;
}
