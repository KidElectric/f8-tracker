#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plat.h"
#include "app.h"
#include "seq/model.h"
#include "seq/player.h"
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
  app_init();
  for(int m=0;m<8;m++){
    model_inst_default(&prj.insts[0],IT_DRUMSYN);
    prj.insts[0].p[0]=m;
    prj.insts[0].p[1]=0x80;prj.insts[0].p[2]=0x80;prj.insts[0].p[3]=0x80;prj.insts[0].p[4]=0x80;
    fm8_phrase_t*p=&prj.phrases[0];
    for(int s=0;s<16;s++){p->s[s].note=33+(s%2?3:0);p->s[s].vel=0x7F;if(s==0)p->s[s].inst=0;}
    prj.chains[0].phrase[0]=0;
    for(int t=1;t<FM8_TRACKS;t++){prj.chains[t].phrase[0]=0xFF;prj.song[0][t]=0xFF;}
    prj.song[0][0]=0;prj.tempo=240;
    player_play_song(0);
    int halves=1*PLAT_RATE/PLAT_HALF;
    int16_t*buf=malloc((size_t)halves*PLAT_HALF*4);
    int32_t peak=0;long nz=0;
    for(int h=0;h<halves;h++){app_audio(buf+h*PLAT_HALF*2,PLAT_HALF);now_ms+=6;if(h%4==0)app_poll();for(int i=0;i<PLAT_HALF*2;i++){int v=buf[h*PLAT_HALF*2+i];if(v<0)v=-v;if(v>peak)peak=v;if(v)nz++;}}
    printf("model %d: peak %d nz %ld\n",m,peak,nz);
    free(buf);
  }
  return 0;
}
