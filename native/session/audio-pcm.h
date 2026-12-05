/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef MP_AUDIO_PCM_H
#define MP_AUDIO_PCM_H
#include <errno.h>
#include <stdint.h>
#include <sound/asound.h>
#include <sys/ioctl.h>
/* TinyALSA 2.0's RW pcm_writei() calls pcm_state(), whose SYNC_PTR fallback
 * writes its stale appl_ptr back to this kernel. Submit interleaved frames
 * directly after PREPARE. Never restart or rewind an active stream silently. */
static inline int mp_audio_pcm_write(int fd,const int16_t *samples,unsigned frames)
{
 unsigned done=0;
 while(done<frames){
  struct snd_xferi transfer={.buf=(void *)(samples+done*2),.frames=frames-done};
  int rc=ioctl(fd,SNDRV_PCM_IOCTL_WRITEI_FRAMES,&transfer);
  if(rc<0){if(errno==EINTR)continue;return -errno;}
  if(transfer.result<0)return (int)transfer.result;
  if(!transfer.result||(unsigned long)transfer.result>frames-done)return -EIO;
  done+=(unsigned)transfer.result;
 }
 return (int)done;
}
#endif
