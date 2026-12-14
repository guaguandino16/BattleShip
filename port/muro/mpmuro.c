/* MURO Projection para BattleShip (Smash 64).
   El mismo archivo sirve de dos formas:
   - Mac (y Linux): mod nativo cargado por BattleShip (muro.dylib, exporta ModInit/ModExit).
   - Windows: integrado en el juego como port/muro/mpmuro.c (con MURO_BUILTIN), compilado con
     la libreria del juego. port/muro/muro_glue.cpp da la direccion de cada funcion y la
     engancha con funchook, sin depender de nombres exportados; port.cpp llama a
     muroBuiltinInit() al arrancar. */
#ifndef PORT
#define PORT 1
#endif
#include <mp/map.h>
#include <gm/gmcamera.h>
#include <gr/grcommonsetup.h>
#include <sc/scene.h>
#include <sys/rdp.h>
#include <ft/fighter.h>
#include <ft/ftmain.h>
#include <gr/grtypes.h>
#include <gr/grdef.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#ifdef errno
#undef errno /* MSVC define errno como macro; OSContPad tiene un campo con ese nombre */
#endif
extern void port_log(const char*,...);
extern int mod_install_hook(const char*,void*,void**);
extern unsigned int portRelocRegisterPointer(void*);
extern void CVarSetInteger(const char*,int);
static int ready,count;
static float h[8]={1,0,0,0,1,0,0,0};
#define MAXS 80
#define MAXL (MAXS*4)
/* tipo 0 = plataforma atravesable, 1 = bloque solido, 2 = peligro */
typedef struct{float x,y,w,h;int type;}Surface;
static Surface surf[MAXS];
static MPGeometryData geo;
static MPLineInfo lines;
static MPVertexData vertices[MAXL];
static u16 ids[MAXL*2],lineIds[4][MAXL];
static MPVertexLinks links[MAXL];
static MPVertexInfo info[MAXL];
static MPMapObjData spawns[12];
static DObj anchor;
static DObj *anchors[1];
static Vec3f speeds[1];
static void (*origGround)(void),(*origWallpaper)(void);
static void (*origCamera)(GObj*);
static sb32 (*origMatrix)(Mtx*,CObj*,Gfx**);
/* Escenario que se convierte en MURO (gkind). -1 = todos. Se lee de muro-config.txt
   ("MUROCFG 1" + "stage N") cada vez que empieza un combate VS o un entrenamiento. */
#define MURO_STAGE_ALL -1
static int muroStage=nGRKindHyrule,lastScene=-1;
static void loadConfig(void);
static int battleScene(int sc){return sc==nSCKindVSBattle||sc==nSCKind1PTrainingMode;}
static int active(void){
 if(!ready)return 0;
 int sc=gSCManagerSceneData.scene_curr;
 if(sc!=lastScene){lastScene=sc;if(battleScene(sc))loadConfig();}
 return battleScene(sc)&&(muroStage==MURO_STAGE_ALL||gSCManagerSceneData.gkind==muroStage);
}
static s16 wx(float x){return (s16)((x/1280.0f-.5f)*4800);}
static s16 wy(float y){return (s16)((.5f-y/720.0f)*3600);}
extern char *getenv(const char *name);
/* Carpeta donde el editor escribe muro-map.txt y muro-config.txt:
   Mac   ~/Library/Application Support/BattleShip
   Win   %APPDATA%\BattleShip
   Linux ~/.local/share/BattleShip */
static int muroPath(char*out,size_t cap,const char*file){
#if defined(_WIN32)
 const char*base=getenv("APPDATA");
 if(!base)return 0;
 snprintf(out,cap,"%s\\BattleShip\\%s",base,file);
#elif defined(__APPLE__)
 const char*base=getenv("HOME");
 if(!base)return 0;
 snprintf(out,cap,"%s/Library/Application Support/BattleShip/%s",base,file);
#else
 const char*base=getenv("HOME");
 if(!base)return 0;
 snprintf(out,cap,"%s/.local/share/BattleShip/%s",base,file);
#endif
 return 1;
}
static void loadConfig(void){
 char path[1024];int v=0,stage=nGRKindHyrule;
 if(muroPath(path,sizeof path,"muro-config.txt")){
  FILE*f=fopen(path,"r");
  if(f){if(fscanf(f,"MUROCFG %d stage %d",&v,&stage)!=2||v!=1||stage<MURO_STAGE_ALL||stage>nGRKindBattleEnd)stage=nGRKindHyrule;fclose(f);}}
 muroStage=stage;
 port_log("[MURO] escenario MURO: %d, elegido: %d -> %s\n",muroStage,gSCManagerSceneData.gkind,(muroStage==MURO_STAGE_ALL||gSCManagerSceneData.gkind==muroStage)?"MURO":"normal");
}
/* MURO1: "MURO1 n", h[8], n x (x y w)
   MURO2: "MURO2 n", h[8], n x (x y w tipo)        tipo 0|1, el bloque es solo su borde superior
   MURO3: "MURO3 n", h[8], n x (x y w alto tipo)   tipo 0|1|2, bloque y peligro son rectangulos */
static int parse(const char*path,Surface*out,float hh[8]){
 FILE *f=fopen(path,"r");int n=0,v=0,ok=0,solid=0;if(!f)return 0;
 ok=fscanf(f,"MURO%d %d",&v,&n)==2&&v>=1&&v<=3&&n>0&&n<=MAXS;
 for(int i=0;ok&&i<8;i++)ok=fscanf(f,"%f",&hh[i])==1&&isfinite(hh[i]);
 for(int i=0;ok&&i<n;i++){Surface*s=&out[i];s->h=0;s->type=0;
  ok=fscanf(f,"%f %f %f",&s->x,&s->y,&s->w)==3;
  if(ok&&v==3)ok=fscanf(f,"%f %d",&s->h,&s->type)==2&&s->type>=0&&s->type<=2;
  else if(ok&&v==2)ok=fscanf(f,"%d",&s->type)==1&&(s->type==0||s->type==1);
  if(ok)ok=isfinite(s->x)&&isfinite(s->y)&&isfinite(s->w)&&isfinite(s->h)&&s->x>=0&&s->y>=0&&s->y<=720&&s->w>=20&&s->x+s->w<=1280;
  if(ok&&v==3&&s->type)ok=s->h>=20&&s->y+s->h<=720;
  if(ok&&s->type!=2)solid++;}
 fclose(f);return ok&&solid?n:0;
}
static void load(void){
 Surface p[MAXS];float hh[8];int n=0;char path[1024];
 if(muroPath(path,sizeof path,"muro-map.txt"))n=parse(path,p,hh);
 if(n){count=n;memcpy(surf,p,n*sizeof(Surface));memcpy(h,hh,sizeof(h));}
 else{const Surface d[4]={{180,580,920,60,1},{240,410,250,0,0},{790,410,250,0,0},{520,270,240,0,0}};count=4;memcpy(surf,d,sizeof(d));
  const float h0[8]={1,0,0,0,1,0,0,0};memcpy(h,h0,sizeof(h));port_log("[MURO] sin mapa valido, usando mapa por defecto\n");}
}
/* Peligros: mismo mecanismo que el acido de Planet Zebes (ftMainCheckAddGroundHazard).
   El juego ya respeta la invulnerabilidad al reaparecer y acid_wait da 30 frames entre golpes. */
static float hazards[MAXS][4];static int hazardsNum;
static GRAttackColl hazardHit={nGMHitEnvironmentAcid,12,90,100,150,0,nGMHitElementFire};
static sb32 hazardCheck(GObj*ground_gobj,GObj*fighter_gobj,GRAttackColl**attack,s32*kind){
 FTStruct*fp=ftGetStruct(fighter_gobj);if(!active()||fp->acid_wait!=0)return FALSE;
 Vec3f*t=&DObjGetStruct(fighter_gobj)->translate.vec.f;MPObjectColl*m=&fp->coll_data.map_coll;
 float l=t->x-m->width,r=t->x+m->width,b=t->y+m->bottom,top=t->y+m->top;
 for(int i=0;i<hazardsNum;i++)if(r>hazards[i][0]&&l<hazards[i][1]&&top>hazards[i][3]&&b<hazards[i][2]){
  *attack=&hazardHit;*kind=nGMHitEnvironmentAcid;port_log("[MURO] peligro %d golpea fk=%d\n",i,fp->fkind);return TRUE;}
 return FALSE;
}
typedef struct{float key;u16 a,b;}Line;
static Line pending[4][MAXL];static int pendingNum[4];
static int nv;
static u16 vertex(float x,float y,u16 flags){vertices[nv]=(MPVertexData){{wx(x),wy(y)},flags};return nv++;}
static void line(int kind,float key,u16 a,u16 b){pending[kind][pendingNum[kind]++]=(Line){key,a,b};}
/* Cada busqueda de colisiones corta al primer grupo fuera de rango, asi que cada tipo va ordenado:
   suelos de arriba abajo, techos de abajo arriba, paredes R (cara derecha) de derecha a izquierda,
   paredes L (cara izquierda) de izquierda a derecha. */
static int descending(int kind){return kind==nMPLineKindFloor||kind==nMPLineKindRWall;}
static void ground(void){
 if(!active()){origGround();return;}load();
 nv=0;hazardsNum=0;memset(pendingNum,0,sizeof pendingNum);
 int widest=-1;
 for(int i=0;i<count;i++){Surface*s=&surf[i];
  if(s->type==2){hazards[hazardsNum][0]=wx(s->x);hazards[hazardsNum][1]=wx(s->x+s->w);hazards[hazardsNum][2]=wy(s->y);hazards[hazardsNum][3]=wy(s->y+s->h);hazardsNum++;continue;}
  if(widest<0||s->w>surf[widest].w)widest=i;
  if(s->type==0||s->h<=0){u16 f=s->type==0?MAP_VERTEX_COLL_PASS:0;line(nMPLineKindFloor,wy(s->y),vertex(s->x,s->y,f),vertex(s->x+s->w,s->y,f));continue;}
  /* Bloque: 4 esquinas compartidas para que el juego enlace bordes (borde agarrable arriba). */
  u16 tl=vertex(s->x,s->y,MAP_VERTEX_COLL_CLIFF),tr=vertex(s->x+s->w,s->y,MAP_VERTEX_COLL_CLIFF),br=vertex(s->x+s->w,s->y+s->h,0),bl=vertex(s->x,s->y+s->h,0);
  line(nMPLineKindFloor,wy(s->y),tl,tr);line(nMPLineKindCeil,wy(s->y+s->h),bl,br);
  line(nMPLineKindLWall,wx(s->x),tl,bl);line(nMPLineKindRWall,wx(s->x+s->w),tr,br);}
 int total=0;
 memset(&geo,0,sizeof geo);memset(&lines,0,sizeof lines);memset(&anchor,0,sizeof anchor);memset(info,0,sizeof info);
 for(int k=0;k<4;k++){Line*L=pending[k];int n=pendingNum[k];
  for(int i=1;i<n;i++)for(int j=i;j>0&&(descending(k)?L[j].key>L[j-1].key:L[j].key<L[j-1].key);j--){Line t=L[j];L[j]=L[j-1];L[j-1]=t;}
  lines.line_data[k]=(MPLineData){total,n};
  for(int i=0;i<n;i++,total++){ids[2*total]=L[i].a;ids[2*total+1]=L[i].b;links[total]=(MPVertexLinks){2*total,2};lineIds[k][i]=total;}
  gMPCollisionLineGroups[k].line_count=n;gMPCollisionLineGroups[k].line_id=lineIds[k];}
 anchor.scale.vec.f.x=anchor.scale.vec.f.y=anchor.scale.vec.f.z=1;anchor.user_data.s=nMPYakumonoStatusNone;anchors[0]=&anchor;
 geo.yakumono_count=1;geo.vertex_data=portRelocRegisterPointer(vertices);geo.vertex_id=portRelocRegisterPointer(ids);geo.vertex_links=portRelocRegisterPointer(links);geo.line_info=portRelocRegisterPointer(&lines);
 Surface*w=&surf[widest];
 for(int i=0;i<12;i++){spawns[i].mapobj_kind=i<4?i:i<8?nMPMapObjKindRebirth:nMPMapObjKindItem;
  spawns[i].pos.x=wx(w->x+w->w*(i%4+1)/5.0f);spawns[i].pos.y=wy(w->y)+(i>=4&&i<8?800:200);}
 geo.mapobj_count=12;geo.mapobjs=portRelocRegisterPointer(spawns);
 gMPCollisionGeometry=&geo;gMPCollisionGroundData->map_geometry=portRelocRegisterPointer(&geo);
 gMPCollisionVertexData=(MPVertexPosContainer*)vertices;gMPCollisionVertexIDs=(MPVertexArray*)ids;gMPCollisionVertexLinks=links;gMPCollisionVertexInfo=(MPVertexInfoContainer*)info;
 gMPCollisionMapObjs=(MPMapObjContainer*)spawns;gMPCollisionLinesNum=total;gMPCollisionYakumonoDObjs=(MPYakumonoDObj*)anchors;gMPCollisionSpeeds=speeds;gMPCollisionYakumonosNum=1;
 func_ovl2_800FB554();
 gMPCollisionGroundData->camera_bound_left=-2400;gMPCollisionGroundData->camera_bound_right=2400;gMPCollisionGroundData->camera_bound_top=1800;gMPCollisionGroundData->camera_bound_bottom=-1800;
 gMPCollisionGroundData->map_bound_left=-4600;gMPCollisionGroundData->map_bound_right=4600;gMPCollisionGroundData->map_bound_top=4000;gMPCollisionGroundData->map_bound_bottom=-3300;
 memset(gGRCommonLayerGObjs,0,4*sizeof(GObj*));gmCameraSetViewportDimensions(0,0,320,240);
 if(hazardsNum){GObj*g=gcMakeGObjSPAfter(nGCCommonKindGround,NULL,nGCCommonLinkIDGround,GOBJ_PRIORITY_DEFAULT);if(g==NULL||!ftMainCheckAddGroundHazard(g,hazardCheck))port_log("[MURO] no se pudo registrar los peligros\n");}
 port_log("[MURO] %d superficies: %d suelos, %d techos, %d paredes, %d peligros\n",count,pendingNum[0],pendingNum[1],pendingNum[2]+pendingNum[3],hazardsNum);
}
static int noWallpaper;
static void (*origRunWallpaper)(void);
static void wallpaper(void){noWallpaper=active();if(!noWallpaper)origWallpaper();}
/* Pausa/ifCommon llama a grWallpaperRunProcessAll, que lee sGRWallpaperGObj sin comprobarlo. Sin fondo, no hacer nada. */
static void runWallpaper(void){if(noWallpaper)return;origRunWallpaper();}
static void camera(GObj *obj){if(!active()){origCamera(obj);return;}CObj*c=CObjGetStruct(obj);
 c->vec.eye=(Vec3f){0,0,4345.5844f};c->vec.at=(Vec3f){0,0,0};c->vec.up=(Vec3f){0,1,0};
 c->projection.persp.fovy=45;c->projection.persp.aspect=4.0f/3;c->projection.persp.near=100;c->projection.persp.far=20000;c->projection.persp.scale=1;
 gGMCameraStruct.fovy=45;gGMCameraStruct.target_dist=4345.5844f;syRdpSetViewport(&c->viewport,0,0,320,240);
}
static sb32 matrix(Mtx*out,CObj*c,Gfx**dl){sb32 result=origMatrix(out,c,dl);if(!active())return result;
 float a=h[0]/2,b=-h[1]/2,d=h[0]/2+h[1]/2+h[2],e=h[3]/2,f=-h[4]/2,g=h[3]/2+h[4]/2+h[5],p=h[6]/2,q=-h[7]/2,r=h[6]/2+h[7]/2+1;
 for(int i=0;i<4;i++){float x=gGMCameraMatrix[i][0],y=gGMCameraMatrix[i][1],w=gGMCameraMatrix[i][3];gGMCameraMatrix[i][0]=(2*a-p)*x+(2*b-q)*y+(2*d-r)*w;gGMCameraMatrix[i][1]=(p-2*e)*x+(q-2*f)*y+(r-2*g)*w;gGMCameraMatrix[i][2]*=.001f;gGMCameraMatrix[i][3]=p*x+q*y+r*w;}syMatrixF2L(&gGMCameraMatrix,out);return result;
}

/* Clear the full projector viewport when the original wallpaper is absent. */
static GObj* (*origDefaultCamera)(s32,u32,u32,u32,u32);
static GObj* defaultCamera(s32 link,u32 priority,u32 dlPriority,u32 flags,u32 color){
 if(active()){flags|=COBJ_FLAG_FILLCOLOR;color=0x000000ff;}
 return origDefaultCamera(link,priority,dlPriority,flags,color);
}

/* Mando del celular: el servidor del editor manda paquetes UDP a 127.0.0.1:47872
   ('M' 'U' jugador 0 botones_le x y). Se suman al mando de ese puerto; si dejan de llegar
   durante 600 ms (el celular manda un latido cada 200 ms) se sueltan sus botones.
   Se mide en tiempo real: el juego lee los mandos varias veces por fotograma. */
#define MURO_PAD_PORT 47872
#define MURO_PAD_TIMEOUT_MS 600ULL
#if defined(_WIN32)
/* Sin <windows.h>: define near/far como macros y rompe las estructuras del juego. */
typedef unsigned long long muroSocket;
#define MURO_NO_SOCKET (~0ULL)
__declspec(dllimport) int __stdcall WSAStartup(unsigned short version,void*data);
__declspec(dllimport) muroSocket __stdcall socket(int af,int type,int protocol);
__declspec(dllimport) int __stdcall bind(muroSocket s,const void*addr,int len);
__declspec(dllimport) int __stdcall recv(muroSocket s,char*buf,int len,int flags);
__declspec(dllimport) int __stdcall ioctlsocket(muroSocket s,long cmd,unsigned long*arg);
__declspec(dllimport) int __stdcall closesocket(muroSocket s);
__declspec(dllimport) unsigned long long __stdcall GetTickCount64(void);
#pragma comment(lib,"ws2_32.lib")
struct muroSockaddrIn{unsigned short family,port;unsigned int addr;char zero[8];};
static unsigned long long muroNowMs(void){return GetTickCount64();}
static int muroRecv(muroSocket s,unsigned char*buf,int len){return recv(s,(char*)buf,len,0);}
static void muroClose(muroSocket s){closesocket(s);}
#else
typedef int muroSocket;
#define MURO_NO_SOCKET (-1)
extern int socket(int,int,int);
extern int bind(int,const void*,unsigned int);
extern long recv(int,void*,unsigned long,int);
extern int close(int);
#if defined(__APPLE__)
struct muroSockaddrIn{unsigned char len,family;unsigned short port;unsigned int addr;char zero[8];};
extern unsigned long long clock_gettime_nsec_np(int);
static unsigned long long muroNowMs(void){return clock_gettime_nsec_np(4)/1000000ULL;}
#define MURO_DONTWAIT 0x80
#else
struct muroSockaddrIn{unsigned short family,port;unsigned int addr;char zero[8];};
struct muroTimespec{long tv_sec,tv_nsec;};
extern int clock_gettime(int,struct muroTimespec*);
static unsigned long long muroNowMs(void){struct muroTimespec t;clock_gettime(1,&t);return (unsigned long long)t.tv_sec*1000ULL+(unsigned long long)t.tv_nsec/1000000ULL;}
#define MURO_DONTWAIT 0x40
#endif
static int muroRecv(muroSocket s,unsigned char*buf,int len){return (int)recv(s,buf,(unsigned long)len,MURO_DONTWAIT);}
static void muroClose(muroSocket s){close(s);}
#endif
/* Mando externo (celular, Lumen o Kinect): paquetes UDP a 127.0.0.1:47872
   ('M' 'U' jugador 0 botones_le x y). Se suman al mando de ese puerto; si dejan de llegar
   durante 600 ms se sueltan sus botones. Se mide en tiempo real: el juego lee los mandos
   varias veces por fotograma. */
static muroSocket padSock=MURO_NO_SOCKET;
static struct{u16 buttons;s8 x,y;int on;unsigned long long seen;}phone[MAXCONTROLLERS];
static void openPadSocket(void){
 struct muroSockaddrIn a;memset(&a,0,sizeof a);
#if defined(__APPLE__)
 a.len=sizeof a;
#endif
#if defined(_WIN32)
 {static unsigned char wsa[512];WSAStartup(0x0202,wsa);}
#endif
 a.family=2;a.port=(unsigned short)((MURO_PAD_PORT>>8)|((MURO_PAD_PORT&0xff)<<8));a.addr=0x0100007f;
 padSock=socket(2,2,17);
 if(padSock!=MURO_NO_SOCKET&&bind(padSock,&a,sizeof a)!=0){muroClose(padSock);padSock=MURO_NO_SOCKET;}
#if defined(_WIN32)
 if(padSock!=MURO_NO_SOCKET){unsigned long nonBlocking=1;ioctlsocket(padSock,(long)0x8004667EL,&nonBlocking);}
#endif
 port_log(padSock!=MURO_NO_SOCKET?"[MURO] mando externo escuchando en 127.0.0.1:%d\n":"[MURO] no se pudo abrir el puerto %d para el mando externo\n",MURO_PAD_PORT);
}
static void injectPads(OSContPad*pad){
 if(padSock!=MURO_NO_SOCKET){unsigned char m[8];
  while(muroRecv(padSock,m,sizeof m)==8)if(m[0]=='M'&&m[1]=='U'&&m[2]>=1&&m[2]<=MAXCONTROLLERS){int i=m[2]-1;
   if(!phone[i].on&&!(m[4]|m[5]|m[6]|m[7]))continue; /* soltar todo sin estar conectado: nada que hacer */
   if(!phone[i].on)port_log("[MURO] mando externo conectado como jugador %d\n",i+1);
   phone[i].buttons=(u16)(m[4]|(m[5]<<8));phone[i].x=(s8)m[6];phone[i].y=(s8)m[7];phone[i].on=1;phone[i].seen=muroNowMs();}}
 unsigned long long now=muroNowMs();
 for(int i=0;i<MAXCONTROLLERS;i++){if(!phone[i].on)continue;
  if(now-phone[i].seen>MURO_PAD_TIMEOUT_MS){phone[i].on=0;port_log("[MURO] mando externo del jugador %d sin señal\n",i+1);continue;}
  if(pad[i].errno){pad[i].errno=0;pad[i].button=0;pad[i].stick_x=pad[i].stick_y=0;}
  pad[i].button|=phone[i].buttons;
  if(phone[i].x||phone[i].y){pad[i].stick_x=phone[i].x;pad[i].stick_y=phone[i].y;}}
}
static void (*origReadPads)(OSContPad*);
static void readPads(OSContPad*pad){origReadPads(pad);injectPads(pad);}
#ifdef MURO_BUILTIN
/* port/muro/muro_glue.cpp */
enum{MURO_T_GROUND,MURO_T_WALLPAPER,MURO_T_DEFAULT_CAMERA,MURO_T_RUN_WALLPAPER,MURO_T_CAMERA,MURO_T_MATRIX,MURO_T_READ_PADS};
extern void*muroTarget(int which);
extern int muroHookAddress(void*target,void*replacement,void**original);
#define MURO_HOOK(t,name,repl,orig) muroHookAddress(muroTarget(t),(void*)(repl),(void**)&(orig))
#else
#define MURO_HOOK(t,name,repl,orig) mod_install_hook(name,(void*)(repl),(void**)&(orig))
#endif
static int installHooks(void){int status=0;
 status|=MURO_HOOK(0,"grCommonSetupInitAll",ground,origGround);
 status|=MURO_HOOK(1,"grWallpaperMakeDecideKind",wallpaper,origWallpaper);
 status|=MURO_HOOK(2,"gcMakeDefaultCameraGObj",defaultCamera,origDefaultCamera);
 status|=MURO_HOOK(3,"grWallpaperRunProcessAll",runWallpaper,origRunWallpaper);
 status|=MURO_HOOK(4,"gmCameraRunFuncCamera",camera,origCamera);
 status|=MURO_HOOK(5,"gmCameraLookAtFuncMatrix",matrix,origMatrix);
 status|=MURO_HOOK(6,"osContGetReadData",readPads,origReadPads);
 return status;
}
static void muroInit(void){ready=0;int status=installHooks();if(padSock==MURO_NO_SOCKET)openPadSocket();
 ready=status==0;CVarSetInteger("gEnhancements.Widescreen",0);port_log("[MURO] hooks %d, ready %d\n",status,ready);}
static void muroExit(void){ready=0;noWallpaper=0;if(padSock!=MURO_NO_SOCKET){muroClose(padSock);padSock=MURO_NO_SOCKET;}}
#ifdef MURO_BUILTIN
/* Windows: integrado en el juego; port.cpp lo llama al arrancar. */
void muroBuiltinInit(void){muroInit();}
#else
__attribute__((visibility("default"))) void ModInit(void){muroInit();}
__attribute__((visibility("default"))) void ModExit(void){muroExit();}
#endif
