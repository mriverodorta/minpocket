// SPDX-License-Identifier: GPL-2.0-only
#include "asset-codec.h"
#include <stdlib.h>
#include <string.h>

/* Original adaptive RGB variance partitioner. Full eight-bit histograms avoid
 * merging adjacent source colors merely because they share a coarse RGB bin.
 * Scratch storage is four bytes per pixel plus fixed-size histograms/tree. */
struct moment {uint64_t n,r,g,b,square;};
struct color_box {size_t begin,end;unsigned node;struct moment sum;double variance;};
struct node {unsigned left,right,axis,cut,color;};
static void add(struct moment *a,struct moment b)
{a->n+=b.n;a->r+=b.r;a->g+=b.g;a->b+=b.b;a->square+=b.square;}
static struct moment subtract(struct moment a,struct moment b)
{return (struct moment){a.n-b.n,a.r-b.r,a.g-b.g,a.b-b.b,a.square-b.square};}
static struct moment sample(uint32_t p)
{unsigned r=p>>16,g=(p>>8)&255,b=p&255;return (struct moment){1,r,g,b,r*r+g*g+b*b};}
static double score(struct moment v)
{return v.n?((double)v.r*v.r+(double)v.g*v.g+(double)v.b*v.b)/(double)v.n:0;}
static double variance(struct moment v)
{double value=(double)v.square-score(v);return value>0?value:0;}
static unsigned channel(uint32_t p,unsigned axis){return (p>>(16-axis*8))&255;}
static int split(uint32_t *pixels,struct moment *hist,struct color_box *left,struct color_box *right,struct node *nodes,unsigned colors)
{
 memset(hist,0,3*256*sizeof *hist);
 for(size_t i=left->begin;i<left->end;i++){uint32_t p=pixels[i];struct moment v=sample(p);for(unsigned a=0;a<3;a++)add(&hist[a*256+channel(p,a)],v);}
 double best=-1;unsigned axis=0,cut=0;struct moment chosen={0};
 for(unsigned a=0;a<3;a++){
  struct moment prefix={0};
  for(unsigned k=0;k<255;k++){
   add(&prefix,hist[a*256+k]);struct moment rest=subtract(left->sum,prefix);if(!prefix.n||!rest.n)continue;
   double value=score(prefix)+score(rest);if(value>best){best=value;axis=a;cut=k;chosen=prefix;}
  }
 }
 if(best<0)return 0;
 size_t at=left->begin,end=left->end;
 while(at<end){if(channel(pixels[at],axis)<=cut)at++;else{uint32_t p=pixels[--end];pixels[end]=pixels[at];pixels[at]=p;}}
 if(at==left->begin||at==left->end)return 0;
 unsigned parent=left->node,l=2*colors-1,r=2*colors,color=nodes[parent].color;
 nodes[parent]=(struct node){l,r,axis,cut,0};nodes[l]=(struct node){.color=color};nodes[r]=(struct node){.color=colors};
 *right=(struct color_box){at,left->end,r,subtract(left->sum,chosen),0};
 left->end=at;left->node=l;left->sum=chosen;left->variance=variance(left->sum);right->variance=variance(right->sum);return 1;
}
unsigned mp_asset_palette(const uint32_t *pixels,size_t count,uint32_t palette[256],uint8_t *indices,unsigned max_mse)
{
 if(!pixels||!count||count>16u*1024u*1024u||!palette||!indices)return 0;
 unsigned exact=mp_asset_index(pixels,count,palette,indices);if(exact)return exact;
 uint32_t *ordered=malloc(count*sizeof *ordered);struct moment *hist=calloc(3*256,sizeof *hist);
 if(!ordered||!hist){free(ordered);free(hist);return 0;}
 memcpy(ordered,pixels,count*sizeof *ordered);
 struct color_box boxes[256]={0};struct node nodes[511]={0};unsigned colors=1;boxes[0].end=count;
 for(size_t i=0;i<count;i++){if(pixels[i]&0xff000000u){free(ordered);free(hist);return 0;}add(&boxes[0].sum,sample(pixels[i]));}
 boxes[0].variance=variance(boxes[0].sum);
 while(colors<256){
  unsigned next=0;for(unsigned i=1;i<colors;i++)if(boxes[i].variance>boxes[next].variance)next=i;
  if(boxes[next].variance<=0)break;
  if(split(ordered,hist,&boxes[next],&boxes[colors],nodes,colors))colors++;else boxes[next].variance=0;
 }
 memset(palette,0,256*sizeof *palette);
 for(unsigned i=0;i<colors;i++){
  struct moment v=boxes[i].sum;
  palette[i]=(uint32_t)((v.r+v.n/2)/v.n)<<16|(uint32_t)((v.g+v.n/2)/v.n)<<8|(uint32_t)((v.b+v.n/2)/v.n);
 }
 uint64_t error=0;
 for(size_t i=0;i<count;i++){
  uint32_t p=pixels[i];unsigned node=0;while(nodes[node].left)node=channel(p,nodes[node].axis)<=nodes[node].cut?nodes[node].left:nodes[node].right;
  unsigned index=nodes[node].color;indices[i]=(uint8_t)index;uint32_t q=palette[index];
  for(unsigned shift=0;shift<24;shift+=8){int delta=(int)((p>>shift)&255)-(int)((q>>shift)&255);error+=(unsigned)(delta*delta);}
 }
 free(ordered);free(hist);
 return error/(3.0*(double)count)<=max_mse?colors:0;
}
