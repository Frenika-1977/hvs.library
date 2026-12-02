/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy was not distributed with this file, see LICENSE. */
#ifndef HVS_CLOCK_RENDER_H
#define HVS_CLOCK_RENDER_H
/* Straight ARGB over, preserving the legacy clock asset convention. */
static void clock_over(unsigned char *d,const unsigned char *s,unsigned a)
{unsigned b=(d[0]*(255-a)+127)/255,out=a+b,c;
 for(c=1;c<4;c++)d[c]=(unsigned char)(out?(s[c]*a+d[c]*b+out/2)/out:0);
 d[0]=(unsigned char)out;
}
/* Two 512x256 views in one immutable atlas: separator on/off.
 * Switching source Y blinks without CPU upload or a second scanout plane. */
static void clock_render(const unsigned char *logo,const unsigned char *shadow,
 const unsigned char *digits,unsigned char *out,unsigned minute)
{unsigned v[5],i,n,x,y,view;minute%=1440;v[0]=minute/60/10;v[1]=minute/60%10;v[2]=10;v[3]=minute%60/10;v[4]=minute%10;
 for(i=0;i<512*256;i++){memcpy(out+i*4,shadow+i*4,4);out[i*4]=(out[i*4]*60u+50)/100;clock_over(out+i*4,logo+i*4,logo[i*4]);}
 memcpy(out+512*256*4,out,512*256*4);
 for(view=0;view<2;view++)for(n=0;n<5;n++){
  if(view&&n==2)continue;
  for(y=0;y<48;y++)for(x=0;x<32;x++){
   const unsigned char *s=digits+(y*352+v[n]*32+x)*4;
   clock_over(out+((view*256+154+y)*512+176+n*32+x)*4,s,s[0]);
  }
 }
}
#endif
