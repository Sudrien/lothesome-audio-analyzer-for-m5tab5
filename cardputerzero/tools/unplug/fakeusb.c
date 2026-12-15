/* fakeusb.c -- an ALSA capture plugin for tools/unplug-test.sh: a 1 kHz
 * tone until /tmp/fakeusb.gone exists, then what an unplugged USB card
 * gives -- poll at once with POLLERR|POLLNVAL, reads -ENODEV.
 *
 * SPDX-License-Identifier: MIT
 */
#include <alsa/asoundlib.h>
#include <alsa/pcm_external.h>
#include <sys/timerfd.h>
#include <unistd.h>
#include <math.h>
typedef struct { snd_pcm_ioplug_t io; int tfd; snd_pcm_uframes_t hw; } fk;
static int gone(void){ return access("/tmp/fakeusb.gone",F_OK)==0; }
static int f_start(snd_pcm_ioplug_t*io){ fk*f=io->private_data; struct itimerspec t={{0,(long)(1e9*io->period_size/io->rate)},{0,(long)(1e9*io->period_size/io->rate)}}; timerfd_settime(f->tfd,0,&t,0); return gone()?-ENODEV:0; }
static int f_stop(snd_pcm_ioplug_t*io){ fk*f=io->private_data; struct itimerspec t={0}; timerfd_settime(f->tfd,0,&t,0); return gone()?-ENODEV:0; }
static snd_pcm_sframes_t f_pointer(snd_pcm_ioplug_t*io){ fk*f=io->private_data; if(gone()) return -ENODEV; uint64_t n; if(read(f->tfd,&n,8)==8) f->hw+=n*io->period_size; return f->hw%io->buffer_size; }
static snd_pcm_sframes_t f_transfer(snd_pcm_ioplug_t*io,const snd_pcm_channel_area_t*a,snd_pcm_uframes_t off,snd_pcm_uframes_t size){
  if(gone()) return -ENODEV; float*p=(float*)((char*)a[0].addr+a[0].first/8)+off*io->channels; static double ph;
  for(snd_pcm_uframes_t i=0;i<size;i++){ float v=0.3f*sinf(ph); ph+=2*M_PI*1000/io->rate; for(unsigned c=0;c<io->channels;c++) p[i*io->channels+c]=v; } return size; }
static int f_revents(snd_pcm_ioplug_t*io,struct pollfd*pf,unsigned n,unsigned short*rev){ (void)n; if(gone()){*rev=POLLERR|POLLNVAL;return 0;} *rev=(pf[0].revents&POLLIN)?POLLIN:0; return 0; }
static int f_close(snd_pcm_ioplug_t*io){ fk*f=io->private_data; close(f->tfd); free(f); return 0; }
static const snd_pcm_ioplug_callback_t cb={.start=f_start,.stop=f_stop,.pointer=f_pointer,.transfer=f_transfer,.poll_revents=f_revents,.close=f_close};
SND_PCM_PLUGIN_DEFINE_FUNC(fakeusb){ (void)root;(void)conf;
  if(stream!=SND_PCM_STREAM_CAPTURE||gone()) return -ENODEV;
  fk*f=calloc(1,sizeof*f); f->tfd=timerfd_create(CLOCK_MONOTONIC,TFD_NONBLOCK);
  f->io.version=SND_PCM_IOPLUG_VERSION; f->io.name="fakeusb"; f->io.callback=&cb; f->io.private_data=f; f->io.poll_fd=f->tfd; f->io.poll_events=POLLIN; f->io.mmap_rw=0;
  int e=snd_pcm_ioplug_create(&f->io,name,stream,mode); if(e<0) return e;
  unsigned acc[]={SND_PCM_ACCESS_RW_INTERLEAVED}, fmt[]={SND_PCM_FORMAT_FLOAT_LE};
  snd_pcm_ioplug_set_param_list(&f->io,SND_PCM_IOPLUG_HW_ACCESS,1,acc);
  snd_pcm_ioplug_set_param_list(&f->io,SND_PCM_IOPLUG_HW_FORMAT,1,fmt);
  snd_pcm_ioplug_set_param_minmax(&f->io,SND_PCM_IOPLUG_HW_CHANNELS,1,2);
  snd_pcm_ioplug_set_param_minmax(&f->io,SND_PCM_IOPLUG_HW_RATE,48000,48000);
  snd_pcm_ioplug_set_param_minmax(&f->io,SND_PCM_IOPLUG_HW_PERIOD_BYTES,960,96000);
  snd_pcm_ioplug_set_param_minmax(&f->io,SND_PCM_IOPLUG_HW_PERIODS,2,16);
  *pcmp=f->io.pcm; return 0; }
SND_PCM_PLUGIN_SYMBOL(fakeusb);
