// Draws what the arena screen shows of live fights, without the game: test_arena_live.py builds it with the client's
// WorldClient/ArenaLive.cpp and a handful of stand-ins for the engine, feeds it the realm's lines and writes four pictures.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include "Engine/Source/BlizzardCore/SFile2-Core.h"
#include "Engine/Source/Services/Texture.h"
#include "WoW/Source/DB/DBClient/DBClient.h"
#include "WoW/Source/Ui/MinimapFrame.h"
#include "WoW/Source/WorldClient/ArenaLive.h"
#include "WoW/Source/WorldClient/FrameTime.h"
uint32_t FrameTime::s_curTimeMs = 100000; WMADB g_worldMapAreaDB; std::map<std::string,std::string> md5;
static std::string low(std::string s){for(char&c:s){c=(char)tolower(c);}return s;}
static std::string raw(const char*n){std::string s=low(n);std::replace(s.begin(),s.end(),'\\','_');return "tex/"+s+".raw";}
static std::vector<char> slurp(const std::string&p){std::ifstream f(p,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
int SFile::FileExists(const char*n){bool b=std::ifstream(raw(n)).good(); if(!b)printf("missing %s\n",n); return b;}
static std::vector<char> font; int SFile::LoadFile(const char*,void**d,uint32_t*s,uint32_t,void*){font=slurp("font.ttf");*d=font.data();*s=(uint32_t)font.size();return !font.empty();} int SFile::Unload(void*){return 1;}
static std::vector<std::unique_ptr<std::vector<char>>> keep;
CTexture* TextureCreate(const char*n,CGxTexFlags,CStatus*,uint32_t){keep.push_back(std::make_unique<std::vector<char>>(slurp(raw(n))));auto&v=*keep.back();auto*t=new CTexture;memcpy(&t->gx.w,v.data(),8);t->gx.px=(uint32_t*)(v.data()+8);return t;}
CTexture* TextureCreate(uint32_t w,uint32_t h,EGxTexFormat,EGxTexFormat,CGxTexFlags,void*u,GxTexUserFunc f,const char*,int){auto*t=new CTexture;uint32_t st;const void*p;f(GxTex_Latch,0,0,0,0,u,st,p);t->gx={w,h,(const uint32_t*)p};return t;}
int32_t MinimapTilePath(int32_t map,int32_t c,int32_t r,char*p,uint32_t n){char k[200];snprintf(k,200,"%s\\map%d_%02d.blp",map==0?"azeroth":map==562?"bladesedgearena":"none",c,r);auto i=md5.find(k);if(i==md5.end())return 0;snprintf(p,n,"textures\\Minimap\\%s",i->second.c_str());return 1;}
const int W=1280,H=720;
static uint32_t Tex(const CGxTex*t,float u,float v){ // bilinear
  float x=u*t->w-.5f,y=v*t->h-.5f;int x0=(int)floorf(x),y0=(int)floorf(y);float fx=x-x0,fy=y-y0;float c[4]={};
  for(int j=0;j<2;j++)for(int i=0;i<2;i++){uint32_t p=t->px[std::clamp(y0+j,0,(int)t->h-1)*t->w+std::clamp(x0+i,0,(int)t->w-1)];float w=(i?fx:1-fx)*(j?fy:1-fy);for(int k=0;k<4;k++)c[k]+=w*(p>>k*8&255);}
  return (uint32_t)c[0]|(uint32_t)c[1]<<8|(uint32_t)c[2]<<16|(uint32_t)c[3]<<24;}
static void render(const char*out){
  std::vector<uint32_t> im(W*H);size_t q=0;auto&L=ArenaLive::Picture(FrameTime::s_curTimeMs);
  for(auto&l:L)for(auto&z:l.quads){q++;const float s=W/ArenaLive::WIDE;
    float ax=z.at[0].x*s,ay=z.at[0].y*s,ux=z.at[1].x*s-ax,uy=z.at[1].y*s-ay,vx=z.at[2].x*s-ax,vy=z.at[2].y*s-ay,det=ux*vy-uy*vx;if(fabsf(det)<1e-6)continue;
    float mx=1e9,Mx=-1e9,my=1e9,My=-1e9;for(auto&p:z.at){mx=std::min(mx,p.x*s);Mx=std::max(Mx,p.x*s);my=std::min(my,p.y*s);My=std::max(My,p.y*s);}
    for(int y=std::max(0,(int)my);y<std::min(H,(int)My+1);y++)for(int x=std::max(0,(int)mx);x<std::min(W,(int)Mx+1);x++){
      float px=x+.5f-ax,py=y+.5f-ay,a=(px*vy-py*vx)/det,b=(ux*py-uy*px)/det;if(a<0||b<0||a>=1||b>=1)continue;
      uint32_t t=Tex(l.texture,z.uv[0].x+a*(z.uv[1].x-z.uv[0].x)+b*(z.uv[2].x-z.uv[0].x),z.uv[0].y+a*(z.uv[1].y-z.uv[0].y)+b*(z.uv[2].y-z.uv[0].y));
      uint32_t al=(t>>24)*(z.color>>24)/255,&d=im[y*W+x],r=0;for(int k=0;k<3;k++){uint32_t c=(t>>k*8&255)*(z.color>>k*8&255)/255;r|=(c*al+(d>>k*8&255)*(255-al))/255<<k*8;}d=r;}}
  std::ofstream(out,std::ios::binary).write((char*)im.data(),im.size()*4);printf("%s: %zu layers, %zu quads\n",out,L.size(),q);}
static char D(int v){return char('#'+std::clamp(v,0,84));}
struct A{float x,y,f;int how;};
static std::string mv(int sc,float ox,float oy,float st,std::vector<A>&a){std::string s="MOVE:"+std::to_string(sc)+":";float lo=-float(85*85/2)*st;for(size_t i=0;i<a.size();i++){if(a[i].how<0)continue;int x=(int)lroundf((a[i].x-ox-lo)/st),y=(int)lroundf((a[i].y-oy-lo)/st);s+=D((int)i);s+=D(x/85);s+=D(x%85);s+=D(y/85);s+=D(y%85);s+=D((int)(a[i].f/6.2832f*85));s+=D(a[i].how);}return s;}
static void run(std::vector<A>&a,int sc,float ox,float oy,float st,int secs){for(int i=0;i<secs*2;i++){ArenaLive::OnMessage(mv(sc,ox,oy,st,a).c_str());for(int k=0;k<30;k++){FrameTime::s_curTimeMs+=17;ArenaLive::Picture(FrameTime::s_curTimeMs);}}}
static double T(){static auto z=std::chrono::steady_clock::now();auto n=std::chrono::steady_clock::now();double d=std::chrono::duration<double,std::milli>(n-z).count();z=n;return d;}
int main(){
  {std::ifstream f("md5.txt");std::string l;while(std::getline(f,l)){auto t=l.find('\t');while(!l.empty()&&l.back()=='\r')l.pop_back();md5[l.substr(0,t)]=l.substr(t+1);}}
  {std::ifstream f("wma.txt");WorldMapAreaRec r;std::string n;while(f>>r.m_id>>r.m_mapID>>r.m_areaID>>n>>r.m_locLeft>>r.m_locRight>>r.m_locTop>>r.m_locBottom){r.m_areaName=_strdup(n=="-"?"":n.c_str());g_worldMapAreaDB.r.push_back(r);}g_worldMapAreaDB.m_numRecords=(int)g_worldMapAreaDB.r.size();}
  srand(5);auto R=[]{return rand()/(float)RAND_MAX;};
  const char*names[]={"Kaladrin","Morwenna","Thokk","Zul\xC3\xA1rah","Bram","Eilonwy","Grimjaw","Lysandre","Oakfist","Nyx"};int cls[]={1,2,3,4,5,7,8,9,11,1};
  auto t0=std::chrono::steady_clock::now();
  T();ArenaLive::OnMessage("SHOW:1:0:489:3277:1230:1480:0.5:Alliance:Horde:Warsong Gulch");printf("first SHOW %.2f ms\n",T());std::string c="CAST:1:";std::vector<A>a;
  for(int i=0;i<20;i++){c+=std::to_string(i)+","+std::to_string(i/10)+","+std::to_string(cls[i%10])+","+names[i%10]+(i/10?"o":"")+";";
    a.push_back(i<8||(i>9&&i<17)?A{1240+40*R(),1480+50*R(),6.28f*R(),42+5+(int)(15*R())}:A{940+580*R(),1430+60*R(),6.28f*R(),20});}
  a[3].how=0;a[12].how=42+21+12;T();ArenaLive::OnMessage(c.c_str());printf("20 names %.2f ms\n",T());ArenaLive::OnMessage("SCORE:1:1:2");ArenaLive::Picture(FrameTime::s_curTimeMs);printf("first picture %.2f\n",T());ArenaLive::Picture(FrameTime::s_curTimeMs);printf("second %.2f\n",T());run(a,1,1230,1480,.5f,1);
  printf("start of a scene and a second of it: %.1f ms\n",std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t0).count());
  run(a,1,1230,1480,.5f,5);ArenaLive::OnMessage("KILL:1:12:3");ArenaLive::OnMessage("SAY:1:Horde captures the flag!");run(a,1,1230,1480,.5f,1);render("o1.raw");run(a,1,1230,1480,.5f,6);ArenaLive::OnMessage("KILL:1:2:15");run(a,1,1230,1480,.5f,1);render("o2.raw");
  T();ArenaLive::OnMessage("SHOW:2:2:0:12:-9460:60:0.05:Kaladrin:Morwenna:Duel in Elwynn Forest");ArenaLive::OnMessage("CAST:2:0,0,1,Kaladrin;1,1,8,Morwenna;");
  printf("later SHOW and CAST %.2f ms\n",T());ArenaLive::Picture(FrameTime::s_curTimeMs);printf("its first picture %.2f\n",T());std::vector<A>d{{-9462,55,1.2f,42+17},{-9452,68,4.0f,42+7}};run(d,2,-9460,60,.05f,2);render("o3.raw");ArenaLive::OnMessage("SAY:2:Kaladrin wins!");
  ArenaLive::OnMessage("SHOW:3:1:562:3702:6240:262:0.5:Gold:Green:Blade's Edge Arena");ArenaLive::OnMessage("CAST:3:0,0,1,Thokk;1,0,5,Bram;2,1,4,Nyx;3,1,11,Oakfist;");ArenaLive::OnMessage("SCORE:3:2:2");
  std::vector<A>e{{6230,250,1,42+17},{6225,246,1,20},{6236,258,4,42+4},{6262,280,4,42+18}};run(e,3,6240,262,.5f,2);render("o4.raw");
  t0=std::chrono::steady_clock::now();for(int i=0;i<2000;i++)ArenaLive::Picture(FrameTime::s_curTimeMs+=5);printf("a frame: %.4f ms\n",std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t0).count()/2000);
}
