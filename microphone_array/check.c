// Device-only isolated ABI/forwarding check. No microphone or speaker access.
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "paths.h"
typedef struct {int model;void *aec,*bf,*rx;int size;} Params;
typedef uintptr_t (*Forward)(uintptr_t,uintptr_t,uintptr_t,uintptr_t,uintptr_t,uintptr_t);
int main(int argc,char **argv){
 if(argc!=3)return 1;alarm(40);
 if(geteuid()==0)return 2; // Never allow the stock debug writer root access.
 FILE*f=fopen(PROFILE_PATH,"w");if(!f)return 3;fprintf(f,"%s\n",argv[2]);fclose(f);
 void *adapter=dlopen(argv[1],RTLD_NOW|RTLD_LOCAL),*stock=dlopen(STOCK_PATH,RTLD_NOW|RTLD_LOCAL);
 if(!adapter||!stock){fprintf(stderr,"%s\n",dlerror());return 4;}
 int(*init)(void)=dlsym(adapter,"rk_audio_micarray_init"),(*destroy)(void)=dlsym(adapter,"rk_audio_micarray_destroy");
 int(*version)(void)=dlsym(adapter,"wallpanel_sm41_aec_version");
 Forward process=dlsym(adapter,"rk_audio_micarray_process"),beam=dlsym(adapter,"rk_audio_micarray_get_beamformout_2ch"),aec=dlsym(adapter,"rk_audio_micarray_get_aecout_2ch");
 Params *params=dlsym(stock,"param");
 if(!init||!destroy||!version||version()!=1||!process||!beam||!aec||!params||init==dlsym(stock,"rk_audio_micarray_init"))return 5;
 for(int cycle=0;cycle<2;cycle++){
  if(init())return 6;
  float *aes=NULL,*agc=NULL;memcpy(&aes,(char*)params->bf+24,4);memcpy(&agc,(char*)params->bf+36,4);
  int is_stock=!strcmp(argv[2],"stock")||!strcmp(argv[2],"invalid");
  if(agc[2]!=(is_stock?35:18))return 7;
  for(int band=0;band<3;band++)if(aes[6+band]!=(!strcmp(argv[2],"strong")?5:4)||aes[9+band]!=(!strcmp(argv[2],"strong")?3:1.5f))return 8;
  struct{uint32_t before[4];short pcm[256];uint32_t after[4];}out;
  short input[1024]={0},stereo[512],copied[256];int wake=0,status=0;
  for(int frame=0;frame<625;frame++){
   for(int i=0;i<4;i++)out.before[i]=out.after[i]=0x5a19c437;
   for(int i=0;i<256;i++){short ref=(short)(((frame*256+i)*7919)%8000-4000);input[i*4]=ref/3;input[i*4+1]=ref/4;input[i*4+2]=input[i*4+3]=ref;}
   if(process((uintptr_t)input,0,(uintptr_t)out.pcm,sizeof(input),(uintptr_t)&wake,(uintptr_t)&status))return 9;
   for(int i=0;i<4;i++)if(out.before[i]!=0x5a19c437||out.after[i]!=0x5a19c437)return 10;
  }
  for(int i=0;i<256;i++)out.pcm[i]=(short)(i-128);
  beam((uintptr_t)stereo,(uintptr_t)out.pcm,1024,0,0,0);
  aec((uintptr_t)copied,(uintptr_t)out.pcm,512,0,0,0);
  for(int i=0;i<256;i++)if(stereo[i*2]!=out.pcm[i]||stereo[i*2+1]!=out.pcm[i]||copied[i]!=out.pcm[i])return 11;
  if(destroy())return 12;
 }
 printf("ADAPTER_PASS profile=%s cycles=2 frames=1250 guards=pass forwarding=pass uid=%d\n",argv[2],getuid());return 0;
}
