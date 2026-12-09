/* 3DMicroFlight Android port: NDSP channel 0 on AAudio. flight_audio.c
   queues mono PCM16 wave buffers; the AAudio callback plays them in order
   (as stereo) and marks each one DONE so the worker refills it. */
#include <3ds.h>
#include <aaudio/AAudio.h>
#include "platform.h"

static AAudioStream *stream;static pthread_mutex_t queueLock=PTHREAD_MUTEX_INITIALIZER;
static ndspWaveBuf *queue[8];static int queueHead,queueCount;static u32 playPos;static float rate=22050;

static aaudio_data_callback_result_t callback(AAudioStream *s,void *user,void *audioData,int32_t frames){
 (void)s;(void)user;int16_t *out=audioData;
 pthread_mutex_lock(&queueLock);
 for(int i=0;i<frames;i++){
  int16_t v=0;
  while(queueCount){ndspWaveBuf *b=queue[queueHead];
   if(playPos<b->nsamples){v=b->data_pcm16[playPos++];break;}
   b->status=NDSP_WBUF_DONE;queueHead=(queueHead+1)&7;queueCount--;playPos=0;}
  if(queueCount)queue[queueHead]->status=NDSP_WBUF_PLAYING;
  out[i*2]=out[i*2+1]=v;
 }
 pthread_mutex_unlock(&queueLock);
 return AAUDIO_CALLBACK_RESULT_CONTINUE;
}
Result ndspInit(void){
 AAudioStreamBuilder *b;if(AAudio_createStreamBuilder(&b)!=AAUDIO_OK)return -1;
 AAudioStreamBuilder_setFormat(b,AAUDIO_FORMAT_PCM_I16);AAudioStreamBuilder_setChannelCount(b,2);
 AAudioStreamBuilder_setSampleRate(b,(int32_t)rate);AAudioStreamBuilder_setPerformanceMode(b,AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
 AAudioStreamBuilder_setDataCallback(b,callback,NULL);
 aaudio_result_t r=AAudioStreamBuilder_openStream(b,&stream);AAudioStreamBuilder_delete(b);
 if(r!=AAUDIO_OK){cfLog("AAudio open failed: %d",r);stream=NULL;return -1;}
 AAudioStream_requestStart(stream);return 0;
}
void ndspExit(void){if(stream){AAudioStream_requestStop(stream);AAudioStream_close(stream);stream=NULL;}}
void ndspSetOutputMode(ndspOutputMode mode){(void)mode;}
void ndspChnReset(int id){(void)id;ndspChnWaveBufClear(0);}
void ndspChnSetInterp(int id,ndspInterpType type){(void)id;(void)type;}
void ndspChnSetRate(int id,float r){(void)id;rate=r;}
void ndspChnSetFormat(int id,u16 format){(void)id;(void)format;}
void ndspChnSetMix(int id,float mix[12]){(void)id;(void)mix;}
void ndspChnWaveBufAdd(int id,ndspWaveBuf *buf){
 (void)id;pthread_mutex_lock(&queueLock);
 if(queueCount<8){buf->status=NDSP_WBUF_QUEUED;queue[(queueHead+queueCount)&7]=buf;queueCount++;}
 pthread_mutex_unlock(&queueLock);
}
void ndspChnWaveBufClear(int id){
 (void)id;pthread_mutex_lock(&queueLock);
 for(int i=0;i<queueCount;i++)queue[(queueHead+i)&7]->status=NDSP_WBUF_DONE;
 queueCount=0;playPos=0;pthread_mutex_unlock(&queueLock);
}
