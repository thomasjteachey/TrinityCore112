int FloatToInt64(float f){return (int)f;}
#include "WoW/Source/WorldClient/ArenaGround.h"
#include "Engine/Source/BlizzardCore/SFile2-Core.h"
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <chrono>
#include <cmath>
#include <cstring>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
using namespace ArenaGround;
std::set<std::string> miss;
static std::string key(std::string s){for(char&c:s){c=(char)tolower(c);if(c=='\\'||c=='/')c='_';}return s;}
static std::vector<char> slurp(const std::string&p){std::ifstream f(p,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
int SFile::LoadFile(const char*n,void**d,uint32_t*s,uint32_t,void*){auto v=slurp("files/"+key(n));if(v.empty()){miss.insert(n);return 0;}*d=malloc(v.size());memcpy(*d,v.data(),v.size());*s=(uint32_t)v.size();return 1;}
int SFile::Unload(void*p){free(p);return 1;}
struct T{int w=0,h=0;std::vector<uint32_t>p;};
std::map<std::string,T> texs;
static const T& tex(const std::string&n){auto[i,f]=texs.try_emplace(n);if(f){auto v=slurp("files/"+key(n)+".raw");if(v.size()<8){if(n.size())miss.insert(n);i->second={1,1,{0xffffffff}};}else{memcpy(&i->second.w,v.data(),4);memcpy(&i->second.h,v.data()+4,4);i->second.p.resize((v.size()-8)/4);memcpy(i->second.p.data(),v.data()+8,v.size()-8);}}return i->second;}
int main(int c,char**a){ // dir x y z camx camy camz out
  C3Vector m(atof(a[2]),atof(a[3]),atof(a[4])),e(atof(a[5]),atof(a[6]),atof(a[7]));std::atomic<bool> stop{false};Place p;
  Sun s;s.from=C3Vector(.4f,.35f,.85f);float l=sqrtf(s.from.x*s.from.x+s.from.y*s.from.y+s.from.z*s.from.z);s.from=s.from*(1/l);s.color=C3Vector(.75f,.68f,.55f);s.ambient=C3Vector(.38f,.42f,.48f);
  auto t0=std::chrono::steady_clock::now();bool ok=Build(a[1],m,150,s,stop,p);
  size_t v=0,i=0;for(auto&x:p.meshes){v+=x.vertices.size();i+=x.indices.size();}
  printf("%s ok %d %.0f ms, %zu meshes %zu vertices %zu triangles, %zu doodads, atlas %u\n",a[1],ok,std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t0).count(),p.meshes.size(),v,i/3,p.doodads.size(),p.atlasHigh);
  const int W=1024,H=576;std::vector<uint32_t>im(W*H,0xffb8c8d8);std::vector<float>z(W*H,1e9f);
  C3Vector f=m-e;f=f*(1/sqrtf(f.x*f.x+f.y*f.y+f.z*f.z));C3Vector r(f.y,-f.x,0);r=r*(1/hypotf(r.x,r.y));C3Vector u(r.y*f.z-r.z*f.y,r.z*f.x-r.x*f.z,r.x*f.y-r.y*f.x);const float F=900;
  struct P{float x,y,w,u,v,s,t;float c[4];};
  for(auto&M:p.meshes){const T&t=tex(M.texture);
   for(size_t k=0;k+2<M.indices.size();k+=3){P q[5];int n=0;P in[3];for(int j=0;j<3;j++){auto&V=M.vertices[M.indices[k+j]];C3Vector d=V.p+m-e;in[j]={d.x*r.x+d.y*r.y+d.z*r.z,d.x*u.x+d.y*u.y+d.z*u.z,d.x*f.x+d.y*f.y+d.z*f.z,V.t0.x,V.t0.y,V.t1.x,V.t1.y,{}};for(int b=0;b<4;b++)in[j].c[b]=(V.color>>b*8&255)/255.f;}
    for(int j=0;j<3;j++){P&A=in[j],&B=in[(j+1)%3];if(A.w>.3f)q[n++]=A;if((A.w>.3f)!=(B.w>.3f)){float g=(.3f-A.w)/(B.w-A.w);P C;float*ca=(float*)&A,*cb=(float*)&B,*cc=(float*)&C;for(int b=0;b<11;b++)cc[b]=ca[b]+(cb[b]-ca[b])*g;q[n++]=C;}}
    for(int g=1;g+1<n;g++){P tr[3]={q[0],q[g],q[g+1]};float X[3],Y[3];for(int j=0;j<3;j++){X[j]=W/2+tr[j].x/tr[j].w*F;Y[j]=H/2-tr[j].y/tr[j].w*F;}
     float ar=(X[1]-X[0])*(Y[2]-Y[0])-(X[2]-X[0])*(Y[1]-Y[0]);if(fabsf(ar)<1e-6f)continue;
     if(!M.bothSides&&getenv("CULL")&&(ar>0)==(atoi(getenv("CULL"))>0))continue;
     int x0=std::max(0,(int)std::min({X[0],X[1],X[2]})),x1=std::min(W-1,(int)std::max({X[0],X[1],X[2]})+1),y0=std::max(0,(int)std::min({Y[0],Y[1],Y[2]})),y1=std::min(H-1,(int)std::max({Y[0],Y[1],Y[2]})+1);
     for(int y=y0;y<=y1;y++)for(int x=x0;x<=x1;x++){float px=x+.5f,py=y+.5f;float b1=((px-X[0])*(Y[2]-Y[0])-(X[2]-X[0])*(py-Y[0]))/ar,b2=((X[1]-X[0])*(py-Y[0])-(px-X[0])*(Y[1]-Y[0]))/ar,b0=1-b1-b2;if(b0<0||b1<0||b2<0)continue;
      float iw=b0/tr[0].w+b1/tr[1].w+b2/tr[2].w,w=1/iw;float&Z=z[y*W+x];if(w>Z*1.00001f+1e-4f)continue;
      auto at=[&](int o){return(((float*)&tr[0])[o]*b0/tr[0].w+((float*)&tr[1])[o]*b1/tr[1].w+((float*)&tr[2])[o]*b2/tr[2].w)*w;};
      float U=at(3),V=at(4);U-=floorf(U);V-=floorf(V);uint32_t T_=t.p[std::min(t.h-1,(int)(V*t.h))*t.w+std::min(t.w-1,(int)(U*t.w))];
      float al=M.blend?(T_>>24)/255.f*at(10):1;if(M.atlas){al=at(10)*(p.atlas[std::min((int)p.atlasHigh-1,(int)(at(6)*p.atlasHigh))*1024+std::min(1023,(int)(at(5)*1024))]>>24)/255.f;}
      if(M.blend==KEY){if(al<.5f)continue;al=1;}uint32_t D=im[y*W+x],R=0xff000000;float fog=M.foggy?std::clamp((w-50)/110,0.f,1.f):0;for(int b=0;b<3;b++){float cc=(T_>>b*8&255)*at(7+b);cc+=( (0xb8c8d8>>b*8&255)-cc)*fog;float o=(D>>b*8&255);o=M.blend==ADD?std::min(255.f,o+cc*al):cc*al+o*(1-al);R|=(uint32_t)o<<b*8;}
      im[y*W+x]=R;if(M.blend<=KEY)Z=w;}}}}
  std::ofstream(a[8],std::ios::binary).write((char*)im.data(),im.size()*4);std::ofstream o("missing.txt");for(auto&x:miss)o<<x<<"\n";std::ofstream dd(std::string(a[8])+".txt");for(auto&x:p.doodads)dd<<x.away<<" "<<x.file<<"\n";}
