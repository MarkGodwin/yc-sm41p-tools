// SM41-only initialization adapter. Preserve the stock wrapper's buffers,
// process ABI and allocations; change only the validated AES/AGC fields.
#include <android/log.h>
#include <dlfcn.h>
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/system_properties.h>

#include "paths.h"
typedef struct {int model;void *aec,*bf,*rx;int read_size;} Params;
typedef struct {float up,down,up_low,down_low;int16_t low,high,thd,hard;float ratio[2][3];unsigned char tail[212];} Aes;
typedef struct {float attack,release,max_gain,max_peak;unsigned char tail[52];} Agc;
_Static_assert(sizeof(void*)==4 && sizeof(Params)==20 && sizeof(Aes)==260 && sizeof(Agc)==68,"Verified ARM32 ABI only");
typedef uintptr_t (*Forward)(uintptr_t,uintptr_t,uintptr_t,uintptr_t,uintptr_t,uintptr_t);
static void *stock,*engine;
static Params *params;
static void **state;
static int (*original_init)(void),(*original_destroy)(void);
static void (*destroy_engine)(void*);
static void *(*init_engine)(int,int,int,int,Params*);
static Forward forward_process,forward_aec,forward_beam,forward_rx;
static pthread_once_t once=PTHREAD_ONCE_INIT;
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static void load(void){
 stock=dlopen(STOCK_PATH,RTLD_NOW|RTLD_LOCAL);
 engine=dlopen("/vendor/lib/libRK_audio_micarray.so",RTLD_NOW|RTLD_LOCAL);
 if(!stock||!engine){__android_log_print(ANDROID_LOG_ERROR,"WallPanelSm41Aec","Stock load failed: %s",dlerror());return;}
 original_init=dlsym(stock,"rk_audio_micarray_init");original_destroy=dlsym(stock,"rk_audio_micarray_destroy");
 params=dlsym(stock,"param");state=dlsym(stock,"st_ptr");
 init_engine=dlsym(engine,"rkaudio_preprocess_init");destroy_engine=dlsym(engine,"rkaudio_preprocess_destory");
 forward_process=dlsym(stock,"rk_audio_micarray_process");forward_aec=dlsym(stock,"rk_audio_micarray_get_aecout_2ch");
 forward_beam=dlsym(stock,"rk_audio_micarray_get_beamformout_2ch");forward_rx=dlsym(stock,"rk_audio_rx_process");
}
int wallpanel_sm41_aec_version(void){return 1;}
int rk_audio_micarray_init(void){
 pthread_once(&once,load);pthread_mutex_lock(&lock);
 int result=-ENODEV;
 if(!original_init||!original_destroy||!params||!state||!init_engine||!destroy_engine||!forward_process||!forward_aec||!forward_beam||!forward_rx)goto done;
 result=original_init();if(result||!*state)goto done;
 char build[PROP_VALUE_MAX];__system_property_get("ro.build.display.id",build);
 if(strcmp(build,"Portworld-P6601_ZZW395WHS-1254B.480x480-20240717-Z-V0.02"))goto done;
 char profile[24]="stock";FILE *f=fopen(PROFILE_PATH,"r");
 if(f){if(!fgets(profile,sizeof(profile),f))strcpy(profile,"stock");fclose(f);profile[strcspn(profile,"\r\n")]=0;}
 if(strcmp(profile,"stock")&&strcmp(profile,"agc18")&&strcmp(profile,"strong"))strcpy(profile,"stock");
 if(!strcmp(profile,"stock")){__android_log_print(ANDROID_LOG_INFO,"WallPanelSm41Aec","APPLIED profile=stock agc=35");goto done;}
 Aes *aes=NULL;Agc *agc=NULL;
 if(params->model!=7||!params->bf)goto done;
 memcpy(&aes,(char*)params->bf+24,4);memcpy(&agc,(char*)params->bf+36,4);
 if(!aes||!agc||fabsf(aes->up-.001f)>.000001f||fabsf(aes->ratio[0][1]-4)>.000001f||fabsf(agc->max_gain-35)>.000001f){
  __android_log_print(ANDROID_LOG_ERROR,"WallPanelSm41Aec","Rejected unknown stock parameters; retaining original");goto done;
 }
 Aes saved_aes=*aes;Agc saved_agc=*agc;
 destroy_engine(*state);*state=NULL;
 agc->max_gain=18;
 if(!strcmp(profile,"strong"))for(int band=0;band<3;band++){aes->ratio[0][band]=5;aes->ratio[1][band]=3;}
 *state=init_engine(16000,16,2,2,params);
 if(!*state){*aes=saved_aes;*agc=saved_agc;*state=init_engine(16000,16,2,2,params);result=*state?0:-ENOMEM;
  __android_log_print(ANDROID_LOG_ERROR,"WallPanelSm41Aec","Profile initialization failed; stock restored=%d",*state!=NULL);goto done;}
 __android_log_print(ANDROID_LOG_INFO,"WallPanelSm41Aec","APPLIED profile=%s agc=%.0f ratios=%.1f,%.1f,%.1f/%.1f,%.1f,%.1f",profile,agc->max_gain,aes->ratio[0][0],aes->ratio[0][1],aes->ratio[0][2],aes->ratio[1][0],aes->ratio[1][1],aes->ratio[1][2]);
done:
 pthread_mutex_unlock(&lock);return result;
}
int rk_audio_micarray_destroy(void){pthread_once(&once,load);pthread_mutex_lock(&lock);int r=original_destroy?original_destroy():-ENODEV;pthread_mutex_unlock(&lock);return r;}
// These stock entry points use only ARM32 integer/pointer arguments, at most six
// words, as verified against this firmware's disassembly. Forward all registers
// and stack arguments; no sample conversion or channel remapping is introduced.
#define FORWARD(name,fn) uintptr_t name(uintptr_t a,uintptr_t b,uintptr_t c,uintptr_t d,uintptr_t e,uintptr_t f){pthread_once(&once,load);pthread_mutex_lock(&lock);uintptr_t r=fn?fn(a,b,c,d,e,f):(uintptr_t)-ENODEV;pthread_mutex_unlock(&lock);return r;}
FORWARD(rk_audio_micarray_process,forward_process)
FORWARD(rk_audio_micarray_get_aecout_2ch,forward_aec)
FORWARD(rk_audio_micarray_get_beamformout_2ch,forward_beam)
FORWARD(rk_audio_rx_process,forward_rx)
