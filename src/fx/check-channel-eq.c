/* HS Channel Strip EQ self-check: every band at its dial gain reaches that gain at its dial frequency
 * (+-0.5 dB; shelves: half at the corner, full on the plateau), sits within 0.5 dB of 0 dB far away,
 * and its impulse response dies out (stable). Runs at 44.1, 48 and 96 kHz.
 *   gcc -O2 -Wall -Wextra -Werror -I. check-channel-eq.c -ldl -lm -o /tmp/check-channel-eq
 *   /tmp/check-channel-eq hs-pro-fx-ladspa.so */
#include <dlfcn.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <ladspa.h>
#include "hs_channel.h"
enum { BLOCK = 256 };
static const LADSPA_Descriptor *d; static LADSPA_Handle h;
static float ctl[CH_COUNT], in[2][BLOCK], out[2][BLOCK]; static float rate;
static void neutral(void){ memset(ctl,0,sizeof ctl); ctl[CH_HP]=20; ctl[CH_LP]=16000; ctl[CH_LF_HZ]=100; ctl[CH_LM_HZ]=700;
 ctl[CH_LM_Q]=1; ctl[CH_HM_HZ]=2500; ctl[CH_HM_Q]=1; ctl[CH_HF_HZ]=8000; ctl[CH_COMP_RATIO]=1; ctl[CH_COMP_RELEASE]=100;
 ctl[CH_GATE_THRESHOLD]=-30; ctl[CH_GATE_RELEASE]=100; ctl[CH_DS_FREQ]=6000; ctl[CH_DS_THRESHOLD]=-25; }
static int bad;
static double resp(double f){ double ei=0,eo=0; d->activate(h); long n=0; int settle=(int)(rate*0.5/BLOCK)+4, meas=(int)(rate*0.3/BLOCK)+2;
 for(int b=0;b<settle+meas;++b){ for(int i=0;i<BLOCK;++i,++n) in[0][i]=in[1][i]=.1*sin(2*M_PI*f*n/rate);
  d->run(h,BLOCK); for(int i=0;i<BLOCK;++i){ if(!isfinite(out[0][i])) bad++; if(b>=settle){ei+=in[0][i]*in[0][i];eo+=out[0][i]*out[0][i];}}}
 return 10*log10(eo/ei); }
static double impulse_tail(void){ d->activate(h); double tail=0; int blocks=(int)(2*rate/BLOCK);
 for(int b=0;b<blocks;++b){ for(int i=0;i<BLOCK;++i) in[0][i]=in[1][i]=(b==0&&i==0); d->run(h,BLOCK);
  for(int i=0;i<BLOCK;++i){ if(!isfinite(out[0][i])) bad++; if(b==blocks-1) tail=fmax(tail,fabs(out[0][i])); }}
 return tail; }
static int fails, checks;
static void expect(const char *what, double got, double want, double tol){ ++checks;
 if(!(fabs(got-want)<=tol)){ ++fails; printf("FAIL %s: %.3f dB, want %.2f +-%.2f\n",what,got,want,tol);} }
int main(int argc,char**argv){ if(argc!=2) return 2;
 void*m=dlopen(argv[1],RTLD_NOW); LADSPA_Descriptor_Function fn=(LADSPA_Descriptor_Function)dlsym(m,"ladspa_descriptor");
 d=fn(HS_CHANNEL_ID); const float rates[]={44100,48000,96000}; double worst_c=0,worst_f=0,worst_tail=0;
 for(int r=0;r<3;++r){ rate=rates[r]; h=d->instantiate(d,(unsigned long)rate);
  for(int i=0;i<2;++i){d->connect_port(h,i,in[i]);d->connect_port(h,i+2,out[i]);} for(int i=0;i<CH_COUNT;++i)d->connect_port(h,i+4,&ctl[i]);
  const float gains[]={-18,-9,-3,3,9,18}; char w[160];
  struct { const char*n; int hz,db,q; float lo,hi; int bellsw; } bands[]={
   {"LF bell",CH_LF_HZ,CH_LF_DB,-1,30,450,CH_LF_BELL},{"LM",CH_LM_HZ,CH_LM_DB,CH_LM_Q,200,2500,-1},
   {"HM",CH_HM_HZ,CH_HM_DB,CH_HM_Q,600,7000,-1},{"HF bell",CH_HF_HZ,CH_HF_DB,-1,1500,16000,CH_HF_BELL},
   {"LF shelf",CH_LF_HZ,CH_LF_DB,-2,30,450,-1},{"HF shelf",CH_HF_HZ,CH_HF_DB,-3,1500,16000,-1}};
  for(int b=0;b<6;++b) for(int fi=0;fi<3;++fi) for(int g=0;g<6;++g){
   float qs[]={.5f,1,4}; int nq=bands[b].q>=0?3:1;
   for(int qi=0;qi<nq;++qi){ neutral(); double f0=bands[b].lo*pow(bands[b].hi/bands[b].lo,fi/2.0);
    ctl[bands[b].hz]=f0; ctl[bands[b].db]=gains[g]; if(bands[b].q>=0) ctl[bands[b].q]=qs[qi]; if(bands[b].bellsw>=0) ctl[bands[b].bellsw]=1;
    snprintf(w,sizeof w,"%s %.0f Hz %+g dB Q %g @%g",bands[b].n,f0,gains[g],bands[b].q>=0?qs[qi]:1,rate);
    double c,far;
    if(bands[b].q==-2){ c=resp(f0); far=resp(f0*32); if(f0/8>=20){ double plat=resp(f0/8); expect(w,plat,gains[g],.5);} /* shelf: half gain at corner, full on plateau */
      expect(w,c,gains[g]/2,.5); }
    else if(bands[b].q==-3){ c=resp(f0); far=resp(f0/32); expect(w,c,gains[g]/2,.5);
      if(f0*8<rate*.45){ double plat=resp(f0*8); expect(w,plat,gains[g],.5);} }
    else { c=resp(f0); expect(w,c,gains[g],.5);
      double oct=(bands[b].q>=0&&qs[qi]<1)?6:4; /* Q .5 is 2.5 octaves wide, so look further out */
      double up=fmin(f0*pow(2,oct),rate*.42), dn=fmax(f0/pow(2,oct),20);  /* the farther side that exists */
      far=resp(log2(up/f0)>log2(f0/dn)?up:dn); }
    char ww[200]; snprintf(ww,sizeof ww,"%s far",w); expect(ww,far,0,.5);
    worst_c=fmax(worst_c,fabs(c-(bands[b].q<=-2?gains[g]/2:gains[g]))); worst_f=fmax(worst_f,fabs(far));
    worst_tail=fmax(worst_tail,impulse_tail()); }}
  d->cleanup(h); }
 printf("%d checks, %d failures, worst centre error %.3f dB, worst far-away %.3f dB, worst impulse tail after 2 s %.2e, non-finite %d\n",
   checks,fails,worst_c,worst_f,worst_tail,bad);
 return fails||bad||worst_tail>1e-6; }
