// Compares Trazo's shaping with HarfBuzz, glyph by glyph: ids, advances and offsets.
// usage: shape_test SCRIPT RTL FONT.ttf N SEED [text file]   -> random strings from the font's own letters, or the file's words
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/engine.c"
#include "hb.h"
#include "hb-ot.h"
#include <time.h>
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
int main(int c,char**v){
  int sc=!strcmp(v[1],"arab")?SC_ARAB:!strcmp(v[1],"hebr")?SC_HEBR:!strcmp(v[1],"thai")?SC_THAI:!strcmp(v[1],"cyrl")?SC_CYRL:!strcmp(v[1],"grek")?SC_GREK:SC_LATN,rtl=atoi(v[2]),N=atoi(v[4]);srand(atoi(v[5]));
  FILE*f=fopen(v[3],"rb");static u8 fb[1<<22];u32 fl=fread(fb,1,sizeof fb,f);fclose(f);if(tz_font("t",1,fb,fl)){puts("fuente no valida");return 1;}
  hb_blob_t*bl=hb_blob_create((char*)fb,fl,HB_MEMORY_MODE_READONLY,0,0);hb_face_t*fc=hb_face_create(bl,0);hb_font_t*hf=hb_font_create(fc);hb_font_set_scale(hf,hb_face_get_upem(fc),hb_face_get_upem(fc));
  static u32 pool[70000];int np=0;use(fonts+5);for(u32 u=0x21;u<0xff00;u++)if(gid(u)&&!(u>=0xfb50&&u<0xff00)&&(script(u)==sc||umark(u)||(sc==SC_LATN&&u<0x7f)))pool[np++]=u;
  if(sc==SC_ARAB){pool[np++]=0x200c;pool[np++]=0x200d;pool[np++]=0x640;}
  static u32 txt[1<<20];int tn=0;if(c>6){FILE*q=fopen(v[6],"rb");int ch;while((ch=fgetc(q))!=EOF){u32 u=ch;int x=u<0x80?0:u<0xe0?1:u<0xf0?2:3;if(x){u&=0x3f>>x;while(x--)u=u<<6|(fgetc(q)&63);}txt[tn++]=u;}fclose(q);}
  int bad=0,tot=0,gl=0,shown=0,at=0;double a=0,b=0;hb_buffer_t*h=hb_buffer_create();
  for(int k=0;k<N;k++){u32 s[256];int n=0;if(tn){while(at<tn&&txt[at]=='\n')at++;if(at>=tn)break;while(at<tn&&txt[at]!='\n'&&n<256)s[n++]=txt[at++];}
    else{n=1+rand()%12;for(int i=0;i<n;i++)s[i]=rand()%9==0?' ':pool[rand()%np];}
    double t0=now();sn=n;for(int i=0;i<n;i++){sb[i].cp=s[i];sb[i].cl=i;}shape_run(5,sc,rtl);double t1=now();
    hb_buffer_clear_contents(h);hb_buffer_set_flags(h,HB_BUFFER_FLAG_DO_NOT_INSERT_DOTTED_CIRCLE);hb_buffer_add_utf32(h,s,n,0,n);hb_buffer_set_direction(h,rtl?HB_DIRECTION_RTL:HB_DIRECTION_LTR);hb_buffer_set_script(h,hb_script_from_string(v[1],4));hb_buffer_set_language(h,hb_language_from_string("und",3));hb_shape(hf,h,0,0);double t2=now();a+=t1-t0;b+=t2-t1;
    unsigned m,m2;hb_glyph_info_t*gi=hb_buffer_get_glyph_infos(h,&m);hb_glyph_position_t*gp=hb_buffer_get_glyph_positions(h,&m2);
    use(fonts+5);u32 sp=gid(' ');unsigned z=0;for(unsigned i=0;i<m;i++)if(!(sp&&gi[i].codepoint==sp&&!gp[i].x_advance)){gi[z]=gi[i];gp[z++]=gp[i];}m=z; // HarfBuzz leaves joiners as empty spaces
    int w=0;for(int i=0;i<sn;i++)if(!(sb[i].fl&F_IGN))sb[w++]=sb[i];int ok=w==(int)m;for(int i=0;i<w&&ok;i++){SG*x=sb+(rtl?w-1-i:i);ok=x->g==gi[i].codepoint&&x->adv==gp[i].x_advance&&x->dx==gp[i].x_offset&&x->dy==gp[i].y_offset;}
    tot++;gl+=m;if(!ok){bad++;if(shown++<(getenv("V")?atoi(getenv("V")):0)){for(int i=0;i<n;i++)printf("%04X ",s[i]);printf("\n  hb   ");for(unsigned i=0;i<m;i++)printf("%u:%d,%d,%d ",gi[i].codepoint,gp[i].x_advance,gp[i].x_offset,gp[i].y_offset);printf("\n  tz   ");for(int i=0;i<w;i++){SG*x=sb+(rtl?w-1-i:i);printf("%u:%d,%d,%d ",x->g,x->adv,x->dx,x->dy);}puts("");}}}
  const char*nm=strrchr(v[3],'/');printf("%-24s %s %6d textos %7d glifos  distintos %5d (%.2f %%)  us/texto trazo %.2f harfbuzz %.2f\n",nm?nm+1:v[3],v[1],tot,gl,bad,100.*bad/tot,a/tot*1e6,b/tot*1e6);return 0;}
