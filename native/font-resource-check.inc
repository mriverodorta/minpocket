/* SPDX-License-Identifier: GPL-2.0-only */
/* Validate the restricted, host-compiled TrueType subset before stb reads it.
 * Custom fonts have simple outlines only, no CFF, composites or layout tables. */
struct font_slice { const unsigned char *p; size_t n; };
static int font_cmap_safe(struct font_slice map,unsigned glyphs){
 if(map.n<4||be16(map.p)!=0)return 0;
 unsigned count=be16(map.p+2);if(!count||count>16||4u+8u*count>map.n)return 0;
 int unicode=0;
 for(unsigned r=0;r<count;r++){
  const unsigned char *record=map.p+4+r*8;unsigned off=be32(record+4);
  if(off>map.n||map.n-off<4)return 0;
  const unsigned char *p=map.p+off;unsigned format=be16(p),length;
  if(format==4){
   length=be16(p+2);if(length<24||length>map.n-off)return 0;
   unsigned twice=be16(p+6),segments=twice/2;
   if(!segments||segments>4096||(twice&1)||16u+8u*segments>length)return 0;
   unsigned power=1,selector=0;while(power*2<=segments){power*=2;selector++;}
   if(be16(p+8)!=power*2||be16(p+10)!=selector||be16(p+12)!=twice-power*2||be16(p+14+segments*2))return 0;
   unsigned previous=0;
   for(unsigned i=0;i<segments;i++){
    unsigned end=be16(p+14+2*i),start=be16(p+16+segments*2+2*i),delta=be16(p+16+segments*4+2*i),pos=16+segments*6+2*i,range=be16(p+pos);
    if(start>end||(i&&start<=previous)||(range&1))return 0;
    if(range&&(range>length-pos||2u*(end-start)+2u>length-pos-range))return 0;
    for(unsigned cp=start;cp<=end;cp++){
     unsigned value=range?be16(p+pos+range+2*(cp-start)):cp;
     if(!range||value)value=(value+delta)&65535;
     if(value>=glyphs)return 0;
    }
    previous=end;
   }
   if(previous!=65535)return 0;
  }else if(format==12){
   if(map.n-off<16)return 0;
   length=be32(p+4);unsigned groups=be32(p+12);
   if(length<16||length>map.n-off||groups>(length-16)/12)return 0;
   unsigned previous=0;
   for(unsigned i=0;i<groups;i++){
    const unsigned char *g=p+16+i*12;unsigned first=be32(g),last=be32(g+4),base=be32(g+8);
    if(first>last||last>0x10ffff||(i&&first<=previous)||base>=glyphs||last-first>=glyphs-base)return 0;
    previous=last;
   }
  }else return 0;
  unsigned platform=be16(record),encoding=be16(record+2);
  unicode|=platform==0||(platform==3&&(encoding==1||encoding==10));
 }
 return unicode;
}
static int font_simple_safe(const unsigned char *p,size_t n,unsigned units){
 if(!n)return 1;
 if(n<10)return 0;
 int contours=(int16_t)be16(p);
 if(contours<0||contours>512)return 0;
 int x0=(int16_t)be16(p+2),y0=(int16_t)be16(p+4),x1=(int16_t)be16(p+6),y1=(int16_t)be16(p+8);
 if(x1<x0||y1<y0||x1-x0>(int)units*4||y1-y0>(int)units*4)return 0;
 if(!contours)return n>=10;
 size_t at=10+2u*(unsigned)contours;
 if(at+2>n)return 0;
 unsigned points=be16(p+at-2)+1;
 if(points>4096)return 0;
 for(int i=1;i<contours;i++)if(be16(p+10+2*i)<=be16(p+8+2*i))return 0;
 unsigned instructions=be16(p+at);at+=2;if(instructions>n-at)return 0;at+=instructions;
 unsigned loaded=0,xbytes=0,ybytes=0;
 while(loaded<points){
  if(at>=n)return 0;
  unsigned flag=p[at++],repeat=1;
  if(flag&8){if(at>=n)return 0;repeat+=p[at++];}
  if(repeat>points-loaded)return 0;
  xbytes+=repeat*((flag&2)?1:(flag&16)?0:2);
  ybytes+=repeat*((flag&4)?1:(flag&32)?0:2);
  loaded+=repeat;
 }
 return xbytes<=n-at&&ybytes<=n-at-xbytes;
}
static int font_resource_safe(const unsigned char *p,size_t n,unsigned *units_out){
 enum { HEAD,HHEA,HMTX,MAXP,CMAP,LOCA,GLYF,SLICE_COUNT };
 static const char tags[SLICE_COUNT][5]={"head","hhea","hmtx","maxp","cmap","loca","glyf"};
 struct font_slice slices[SLICE_COUNT]={0};
 if(n<12||be32(p)!=0x10000)return 0;
 unsigned count=be16(p+4);if(count<7||count>12||12+16u*count>n)return 0;
 for(unsigned i=0;i<count;i++){
  const unsigned char *t=p+12+16*i;unsigned off=be32(t+8),len=be32(t+12);
  if(off<12+16u*count||off>n||len>n-off)return 0;
  int found=0;
  for(unsigned k=0;k<SLICE_COUNT;k++)if(!memcmp(t,tags[k],4)){
   if(slices[k].p)return 0;
   slices[k]=(struct font_slice){p+off,len};found=1;
  }
  if(!found&&memcmp(t,"name",4)&&memcmp(t,"post",4)&&memcmp(t,"OS/2",4))return 0;
 }
 for(unsigned k=0;k<SLICE_COUNT;k++)if(!slices[k].p)return 0;
 if(slices[HEAD].n<54||slices[HHEA].n<36||slices[MAXP].n<6)return 0;
 unsigned units=be16(slices[HEAD].p+18),format=be16(slices[HEAD].p+50),glyphs=be16(slices[MAXP].p+4),metrics=be16(slices[HHEA].p+34);
 if(units<16||units>16384||format>1||!glyphs||glyphs>16384||!metrics||metrics>glyphs)return 0;
 if(slices[HMTX].n<4u*metrics+2u*(glyphs-metrics)||slices[LOCA].n<(glyphs+1u)*(format?4u:2u)||!font_cmap_safe(slices[CMAP],glyphs))return 0;
 unsigned previous=0;
 for(unsigned i=0;i<=glyphs;i++){
  unsigned at=format?be32(slices[LOCA].p+i*4):2u*be16(slices[LOCA].p+i*2);
  if(at<previous||at>slices[GLYF].n)return 0;
  if(i&&!font_simple_safe(slices[GLYF].p+previous,at-previous,units))return 0;
  previous=at;
 }
 *units_out=units;return 1;
}
