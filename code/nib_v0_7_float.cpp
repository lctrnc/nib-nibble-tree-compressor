// NIB v0.7: v0.5 + "ausencias" y paso por nibble (ideas de Andres S. Pirolo, NIB_Ausencias_20261228) + cartucho. MODE=0..7.
// v0.5: v0.4 + contextos indirectos, doble SSE por coincidencia, contadores mas lentos. v0.4: v0.1 intacto + contextos de columna y de instruccion alineada + filtro E8E9 (x86)
// NIB: compresor sin perdida por mezcla de contextos. Cada contexto = tabla de 16 entradas por nibble
// (entrada 0: verificacion; 1..15: los 15 nodos del arbol binario de un nibble). 64 bytes = 1 linea de cache.
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <vector>
#include <string>
#include <chrono>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/mman.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef float v8 __attribute__((vector_size(32),aligned(32)));
static const int NC=22, NI=56; static int MODE=7; static int BITS=20;
static float ST[4096]; static u16 SQ[8192]; static u32 RT[1024];
static inline float st(int p){return ST[p];}
static inline int sq(float x){ if(x>11.99f)x=11.99f; if(x<-11.99f)x=-11.99f; return SQ[(int)((x+12.f)*(8192/24.f))]; }
struct alignas(64) B{u32 s[16];};
struct APM{ std::vector<u16> t; int n; u32 i=0; APM(int n):t(n*33),n(n){for(int a=0;a<n;a++)for(int j=0;j<33;j++)t[a*33+j]=sq((j-16)*0.5f);}
 int p(float s,u32 c){ if(s>7.99f)s=7.99f;if(s<-7.99f)s=-7.99f; float f=(s+8)*2; int j=(int)f; float w=f-j; i=c*33+j+(w>0.5f); return (int)(t[c*33+j]*(1-w)+t[c*33+j+1]*w);} 
 void up(int y){int g=y?65535:0; t[i]+=(g-t[i])/64;} };
struct M{
 B* T[NC]; B* cur[NC]; u32 h[NC]; std::vector<u32> o0; std::vector<u8> buf; std::vector<u32> mh; u32 mp=0; int ml=0,mb=-1; u32 mix_c[3]; 
 std::vector<float> W[3]; alignas(32) float x[NI]; float dotp[3]; int pp[3]; std::vector<float> W2; float x2[3]; u32 w2c=0; int pf=32768; 
 std::vector<u32> MM; u32 mmi=0; APM a1,a2; u32 S=4; std::vector<u32> I1,I2; int LIM=getenv("LIM")?atoi(getenv("LIM")):127; int c0=1; u32 c4=0,c8=0; u32 word=0,pw=0; int nb=0; u32 *np[NC]; u32 *n0; u64 pos=0; int po=32768;
 M():o0(65536*1,(1u<<31)),mh(1<<22),a1(65536),a2(65536),MM(64*2,(1u<<31)),I1(256),I2(65536){
  for(int i=0;i<NC;i++){T[i]=(B*)mmap(0,sizeof(B)<<BITS,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);}
  int sz[3]={256*3*4,256*256/32*1,1024}; sz[1]=2048; for(int k=0;k<3;k++)W[k].assign(sz[k]*NI+8,0.13f); W2.assign(256*3,0.33f); buf.reserve(1<<26); ctx(); sel(); predict(); }
 static inline u32 H(u32 a,u32 b){u64 z=(a*0x9E3779B97F4A7C15ull)^((u64)b*0xD6E8FEB86659FD93ull); z^=z>>32; z*=0xD6E8FEB86659FD93ull; z^=z>>29; return (u32)(z>>16);} 
 void ctx(){ u32 c1=c4&255; h[0]=H(c1,1);h[1]=H(c4&0xffff,2);h[2]=H(c4&0xffffff,3);h[3]=H(c4,4);h[4]=H(c4,(c8&0xff)*16+5);h[5]=H(c4,(c8&0xffff)*16+6);
  h[6]=H(word,c1*16+7);h[7]=H(word,pw*31+8);h[8]=H(c4&0xffff00,9);h[9]=H(c4&0xff0000ff,10);h[10]=H(c4&0xf0f0f0ff,11);h[11]=H(H(c4,c8),12);
  u32 R=S,N=at(R),N1=at(R-1),W2=at(2),al4=pos&3; int g=(int)at(2)+(int)N-(int)at(R+2); g=g<0?0:g>255?255:g;
  h[12]=H(N|(u32)(pos%R)<<8,13);                 // byte de arriba + columna
  h[13]=H(N|c1<<8|N1<<16,14);                    // arriba, izquierda, arriba a la derecha
  h[14]=H(g|(at(1)>>4)<<8|(N>>5)<<12|((u32)(pos&1))<<16,15); // prediccion plana de 16 bits (imagen)
  h[15]=H((c4>>24)|(c8>>24)<<8|al4<<16,16);      // mismo campo en las 2 instrucciones previas
  h[16]=H(H((c4&(al4?(1u<<(8*al4))-1:0)),al4),H(c4>>24,17)); // lo ya leido de la instruccion + campo previo
  h[17]=H((u32)(pos%R)|at(2*R)<<16|N<<24,18); (void)W2;
  u32 t1=I1[c1],t2=I2[c4&0xffff];               // que siguio las ultimas veces a este byte / par de bytes
  h[18]=H(t1&0xffffff,c1<<8|19); h[19]=H(t2&0xffff,(c4&0xffff)<<8|20); h[20]=H(t2&0xffffff,21); h[21]=H(H(word,pw),H(ppw,22)); }
 u32 ppw=0; std::vector<u8> seen=std::vector<u8>(4<<24); u32 ai[4]={0,0,0,0};
 inline u32 at(u32 k){return pos>=k?buf[pos-k]:0;}
 void sel(){ int nibctx=nb>=4?c0:0; for(int i=0;i<NC;i++){ u32 z=H(h[i],nibctx+(u32)i*977); u32 ix=z>>(32-BITS); u32 ck=(z*0x2545F491u)|1; ck^=h[i]*2; ck|=1; B*b=&T[i][ix]; 
   if(b->s[0]!=ck){ B*d=&T[i][ix^1]; if(d->s[0]==ck)b=d; else { if((d->s[1]&1023)<(b->s[1]&1023))b=d; b->s[0]=ck; for(int k=1;k<16;k++)b->s[k]=1u<<31; } } cur[i]=b; } }
 void predict(){ int k=nb<4?c0:( (c0&((1<<(nb-4))-1)) | (1<<(nb-4)) ); u32 c1=c4&255; int conf=0;
  for(int i=0;i<NC;i++){ u32*p=np[i]=&cur[i]->s[k]; int n=*p&1023; if(!n){x[2*i]=0;x[2*i+1]=0;} else { int q=*p>>20; float s=st(q); if(i>=2&&i<6)conf++; x[2*i]=s; x[2*i+1]=(q-2048)*(n>3?1.f/512:1.f/1400);} }
  n0=&o0[c0]; x[44]=st(*n0>>20); 
  x[45]=x[46]=0; mb=-1; int lb=0; if(ml>0){ int e=buf[mp]|256; if((e>>(8-nb))==c0){ mb=(e>>(7-nb))&1; lb=ml<16?ml:ml<32?16+(ml-16)/4:ml<64?20+(ml-32)/8:ml<512?24+(ml-64)/64:31; mmi=lb*2+0; int q=MM[mmi]>>20; float s=st(q); x[45]=mb?s:-s; x[46]=mb?(q-2048)/512.f:-(q-2048)/512.f; } else ml=0; }
  x[47]=0.3f; for(int j=48;j<56;j++)x[j]=0;
  if(MODE&4)for(int j=0;j<4;j++){ u32 a=j==0?word:j==1?pw:j==2?H(word,pw):H(word,c1); ai[j]=(H(a,c0+j*512)&((1<<24)-1))+((u32)j<<24); int f=seen[ai[j]]; x[48+j]=f==1?-1.f:f==2?1.f:0.f; }
  mix_c[0]=c0+256*(mb<0?0:lb<16?1:2)+768*(pos&3); mix_c[1]=c1*8+nb; mix_c[2]=(conf*32+lb)*1+0; if(mix_c[2]>=1024)mix_c[2]=1023;
  for(int m=0;m<3;m++){ v8 s={0}; v8*w=(v8*)al(m); v8*X=(v8*)x; for(int j=0;j<NI/8;j++)s+=w[j]*X[j]; float d=0; for(int j=0;j<8;j++)d+=s[j]; if(d>11.9f)d=11.9f; if(d<-11.9f)d=-11.9f; dotp[m]=d; pp[m]=sq(d);} 
  w2c=c0*3; float d=0; for(int m=0;m<3;m++)d+=W2[w2c+m]*dotp[m]; if(d>11.9f)d=11.9f; if(d<-11.9f)d=-11.9f; pf=sq(d);
  int q1=a1.p(d,c0|(c1<<8)), q2=a2.p(d,(H(c4&0xffff,77)^(c0*0x9E37u))&0xffff); po=(2*pf+q1+q2)/4; if(po<16)po=16; if(po>65520)po=65520; }
 float* al(int m){ uintptr_t b=((uintptr_t)W[m].data()+31)&~31ull; return (float*)b+mix_c[m]*NI; }
 static inline void upd(u32&p,int y,int lim){ u32 n=p&1023; int64_t t=y?0xFFFFFFFFll:0; int64_t v=p&~1023u; v+=((t-v)>>16)*(int64_t)RT[n]; if(v<0)v=0; if(v>0xFFFFFC00ll)v=0xFFFFFC00ll; if(n<(u32)lim)n++; p=((u32)v&~1023u)|n; }
 void update(int y){ if(MODE&4)for(int j=0;j<4;j++)seen[ai[j]]|=1<<y; 
  for(int m=0;m<3;m++){ float e=((y?65535:0)-pp[m])*(1.f/65536)*lr*(((MODE&3)==3&&nb<4)?0.5f:1.f); v8*w=(v8*)al(m); v8*X=(v8*)x; for(int j=0;j<NI/8;j++)w[j]+=X[j]*e; }
  { float e=((y?65535:0)-pf)*(1.f/65536)*0.002f; for(int m=0;m<3;m++)W2[w2c+m]+=dotp[m]*e; }
  a1.up(y);a2.up(y); for(int i=0;i<NC;i++)upd(*np[i],y,i<2?250:LIM); upd(*n0,y,250); if(mb>=0){upd(MM[mmi],y==mb,250); if(y!=mb)ml=0;}
  if(lr>0.0025f)lr*=0.9999995f;
  c0=c0*2+y; nb++; if(nb==8){ u8 c=c0; buf.push_back(c); pos++; {u32&a=I1[c4&255];a=a<<8|c; u32&b=I2[c4&0xffff]; b=b<<8|c;} c8=(c8<<8)|(c4>>24); c4=(c4<<8)|c; c0=1; nb=0; 
    if((c>='a'&&c<='z')||(c>='A'&&c<='Z')||c>=128){ word=(word+(c>='A'&&c<='Z'?c+32:c)+1)*0x2F0B4C47u; } else if(word){ppw=pw;pw=word;word=0;}
    u32 hh=H(c4,(c8&0xffff)+99)>>10; if(ml>0){mp++; if(ml<65535)ml++;} else { mp=mh[hh]; if(mp){ ml=0; while(ml<400&&ml<(int)mp&&buf[mp-1-ml]==buf[pos-1-ml])ml++; if(ml<5)ml=0; } } mh[hh]=pos; ctx(); sel(); } else if(nb==4) sel(); predict(); }
 float lr=0.015f; };
struct Enc{u32 a=0,b=~0u; std::vector<u8>&o; Enc(std::vector<u8>&o):o(o){} void e(int y,int p){u32 m=a+(u32)(((u64)(b-a)*p)>>16); if(y)b=m;else a=m+1; while(!((a^b)>>24)){o.push_back(b>>24);a<<=8;b=(b<<8)|255;}} void f(){for(int i=0;i<4;i++){o.push_back(a>>24);a<<=8;}}};
struct Dec{u32 a=0,b=~0u,x=0; const std::vector<u8>&d; size_t i; Dec(const std::vector<u8>&d,size_t s):d(d),i(s){for(int k=0;k<4;k++)x=(x<<8)|g();} u8 g(){return i<d.size()?d[i++]:0;} int e(int p){u32 m=a+(u32)(((u64)(b-a)*p)>>16); int y=x<=m; if(y)b=m;else a=m+1; while(!((a^b)>>24)){a<<=8;b=(b<<8)|255;x=(x<<8)|g();} return y;}};
std::vector<u8> rd(const char*f){std::vector<u8> v; FILE*p=fopen(f,"rb"); if(!p){perror(f);exit(1);} fseek(p,0,2); v.resize(ftell(p)); rewind(p); if(fread(v.data(),1,v.size(),p)!=v.size())exit(1); fclose(p); return v;}
void wr(const char*f,std::vector<u8>&v){FILE*p=fopen(f,"wb"); fwrite(v.data(),1,v.size(),p); fclose(p);} 
u32 paso(const u8*d,size_t n){ // largo de registro/fila: minimo costo |dif| en una muestra
 u32 best=4; double bc=1e30; size_t Q=n<400000?n:400000, o=(n-Q)/2; int LG[256]; for(int i=0;i<256;i++){int k=0;while((1<<k)<=i)k++;LG[i]=k*256;}
 for(u32 R=3;R<=8192&&R*4<n;R++){ double c=0; size_t a=o>R?o:R; size_t m=0; size_t st=R<256?1:5; for(size_t i=a;i<o+Q;i+=st,m++){int e=(signed char)(d[i]-d[i-R]); c+=LG[e<0?-e:e];} c/=m; if(c<bc*0.995){bc=c;best=R;} } return best; }
bool esx86(const std::vector<u8>&d){ if(d.size()<1024)return false; if(d[0]=='M'&&d[1]=='Z'){u32 o=d[60]|d[61]<<8|d[62]<<16; if(o+6<d.size()){int k=d[o+4]|d[o+5]<<8; return k==0x14c||k==0x8664;}} if(d[0]==0x7f&&d[1]=='E'){int k=d[18]|d[19]<<8; return k==3||k==62;} return false; }
void e8(std::vector<u8>&b,bool enc){ long n=b.size(); for(long j=0;j<n-4;j++){ long i=enc?n-5-j:j; if((b[i]&254)==0xe8&&((b[i+4]+1)&254)==0){ u32 a=(b[i+1]|b[i+2]<<8|b[i+3]<<16)+(enc?(u32)i:-(u32)i); b[i+1]=a;b[i+2]=a>>8;b[i+3]=a>>16; } } }
std::vector<u8> comp(M&m,const u8*d,size_t n){ std::vector<u8> o; for(int k=0;k<4;k++)o.push_back(n>>(8*k)); Enc e(o); for(size_t i=0;i<n;i++)for(int k=7;k>=0;k--){int y=(d[i]>>k)&1; e.e(y,m.po); m.update(y);} e.f(); return o;}
std::vector<u8> dec(M&m,const std::vector<u8>&d){ size_t n=d[0]|d[1]<<8|d[2]<<16|(u32)d[3]<<24; Dec e(d,4); std::vector<u8> o; o.reserve(n); for(size_t i=0;i<n;i++){int c=0; for(int k=0;k<8;k++){int y=e.e(m.po); m.update(y); c=c*2+y;} o.push_back(c);} return o;}
int main(int c,char**v){ for(int i=0;i<4096;i++){double p=(i+0.5)/4096; ST[i]=log(p/(1-p));} for(int i=0;i<8192;i++){double x=(i+0.5)*24/8192-12; int q=lrint(65536/(1+exp(-x))); SQ[i]=q<1?1:q>65535?65535:q;} for(int i=0;i<1024;i++)RT[i]=65536/(i+1.6);
 std::string o=v[1]; if(getenv("MODE"))MODE=atoi(getenv("MODE")); if(getenv("NB"))BITS=atoi(getenv("NB"));
 if(o=="c"||o=="d"){ M m; auto in=rd(v[2]); std::vector<u8> out;
  if(o=="c"){ bool x=esx86(in); if(x&&!getenv("NOE8"))e8(in,true); else x=false; m.S=paso(in.data(),in.size()); if(!getenv("MODE")){ size_t L=0; for(u8 q:in)L+=(q|32)>=97&&(q|32)<=122||q==32; MODE=L>0.85*in.size()?7:4; } fprintf(stderr,"modo %d ",MODE); fprintf(stderr,"paso %u e8 %d ",m.S,x); out=comp(m,in.data(),in.size()); u8 hd[3]={(u8)m.S,(u8)(m.S>>8),(u8)((x?1:0)|MODE<<1)}; out.insert(out.begin(),hd,hd+3); }
  else { m.S=in[0]|in[1]<<8; bool x=in[2]&1; MODE=in[2]>>1; in.erase(in.begin(),in.begin()+3); out=dec(m,in); if(x)e8(out,false); } wr(v[3],out); fprintf(stderr,"%zu -> %zu\n",in.size(),out.size()); }
 if(o=="t"){ // t cartucho trozo...   ceba una vez, fork por trozo, ida y vuelta
  M m; auto pr=rd(v[2]); for(u8 b:pr)for(int k=7;k>=0;k--)m.update((b>>k)&1); fflush(stdout);
  for(int i=3;i<c;i++){ if(!fork()){ auto in=rd(v[i]); int fd[2]; if(pipe(fd))_exit(1); if(!fork()){ auto z=comp(m,in.data(),in.size()); std::string t=std::string(v[i])+".z"; wr(t.c_str(),z); _exit(0);} wait(0); auto z=rd((std::string(v[i])+".z").c_str()); auto r=dec(m,z); printf("%s %zu %zu %s\n",v[i],in.size(),z.size()-4,r==in?"OK":"MAL"); fflush(stdout); _exit(0);} wait(0);} }
}
