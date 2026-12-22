/* what would picture window frames cost? memory and time */
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/gfxbase.h>
#include <devices/timer.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/timer.h>
#include <stdio.h>
#include <string.h>
struct Device *TimerBase;
static ULONG chip0, any0;
static void mem(const char *w){ ULONG c=AvailMem(MEMF_CHIP),a=AvailMem(MEMF_ANY); printf("%-34s chip %+7ld  fast %+8ld\n",w,(long)(c-chip0),(long)((a-c)-(any0-chip0))); chip0=c; any0=a; }
static ULONG us(struct EClockVal *a){ struct EClockVal b; ULONG f=ReadEClock(&b); return (ULONG)((double)(b.ev_lo-a->ev_lo)*1000000.0/f); }
#define N 200
#define TH 22
int main(void){
  struct timerequest tr; struct Screen *s; struct Window *w,*w2; struct BitMap *bm; struct RastPort rp; struct EClockVal t; int i,k; ULONG d; WORD W;
  memset(&tr,0,sizeof tr);
  if(OpenDevice("timer.device",UNIT_ECLOCK,(struct IORequest*)&tr,0)) return 20; TimerBase=tr.tr_node.io_Device;
  s=LockPubScreen(NULL); d=GetBitMapAttr(s->RastPort.BitMap,BMA_DEPTH); W=s->Width>=800?800:600;
  printf("screen %dx%dx%ld %s\n",s->Width,s->Height,(long)d,(GetBitMapAttr(s->RastPort.BitMap,BMA_FLAGS)&BMF_STANDARD)?"native (chip)":"RTG");
  chip0=AvailMem(MEMF_CHIP); any0=AvailMem(MEMF_ANY);
  bm=AllocBitMap(512,TH*4,d,BMF_CLEAR|BMF_MINPLANES,s->RastPort.BitMap);   /* a whole theme: title parts and 5 buttons, active+inactive+pressed */
  if(!bm) return 20; mem("theme pictures 512x88");
  InitRastPort(&rp); rp.BitMap=bm; for(i=0;i<512;i+=4){SetAPen(&rp,1+(i/4)%7);RectFill(&rp,i,0,i+3,TH*4-1);} WaitBlit();
  w=OpenWindowTags(NULL,WA_PubScreen,(ULONG)s,WA_Left,10,WA_Top,30,WA_Width,W,WA_Height,150,WA_Borderless,TRUE,WA_SmartRefresh,TRUE,WA_Activate,FALSE,TAG_DONE); if(!w) return 20;
  mem("a test window");
#define T0 ReadEClock(&t)
#define END(n) WaitBlit(); { ULONG u=us(&t)/N; printf("%-34s %6lu us\n",n,(unsigned long)u);} 
  T0; for(k=0;k<N;k++){SetAPen(w->RPort,3);RectFill(w->RPort,0,0,W-1,10);SetAPen(w->RPort,2);Move(w->RPort,0,10);Draw(w->RPort,0,0);Draw(w->RPort,W-1,0);SetAPen(w->RPort,1);Draw(w->RPort,W-1,149);Draw(w->RPort,0,149);SetABPenDrMd(w->RPort,1,3,JAM1);Move(w->RPort,30,8);Text(w->RPort,"Work:Pictures",13);} END("plain Amiga frame");
  T0; for(k=0;k<N;k++){int x; BltBitMapRastPort(bm,0,0,w->RPort,0,0,32,TH,0xC0); for(x=32;x<W-32;x+=128){int n=W-32-x<128?W-32-x:128;BltBitMapRastPort(bm,32,0,w->RPort,x,0,n,TH,0xC0);} BltBitMapRastPort(bm,160,0,w->RPort,W-32,0,32,TH,0xC0); for(i=0;i<4;i++)BltBitMapRastPort(bm,200+i*22,0,w->RPort,W-120+i*24,0,22,TH,0xC0); BltBitMapRastPort(bm,300,0,w->RPort,0,TH,4,60,0xC0);BltBitMapRastPort(bm,300,0,w->RPort,W-4,TH,4,60,0xC0); for(x=0;x<W;x+=128)BltBitMapRastPort(bm,320,0,w->RPort,x,146,W-x<128?W-x:128,4,0xC0); SetABPenDrMd(w->RPort,2,3,JAM1);Move(w->RPort,W/2-50,14);Text(w->RPort,"Work:Pictures",13);} END("picture frame (title, 4 buttons)");
  CloseWindow(w);
  w=OpenWindowTags(NULL,WA_PubScreen,(ULONG)s,WA_Left,10,WA_Top,30,WA_Width,W-20,WA_Height,100,WA_Title,(ULONG)"One",WA_DragBar,TRUE,WA_CloseGadget,TRUE,WA_DepthGadget,TRUE,WA_SizeGadget,TRUE,WA_Activate,TRUE,TAG_DONE);
  w2=OpenWindowTags(NULL,WA_PubScreen,(ULONG)s,WA_Left,10,WA_Top,140,WA_Width,W-20,WA_Height,100,WA_Title,(ULONG)"Two",WA_DragBar,TRUE,WA_CloseGadget,TRUE,WA_DepthGadget,TRUE,WA_SizeGadget,TRUE,TAG_DONE);
  if(w&&w2){ Delay(25); T0; for(k=0;k<N/2;k++){ struct Window *q=(k&1)?w:w2; ActivateWindow(q); for(i=0;i<20000&&!(q->Flags&WFLG_WINDOWACTIVE);i++) WaitTOF(); } WaitBlit(); printf("%-34s %6lu us (waits for the frame)\n","switching between two windows",(unsigned long)(us(&t)/(N/2))); }
  if(w2)CloseWindow(w2); if(w)CloseWindow(w); FreeBitMap(bm); mem("all freed"); UnlockPubScreen(NULL,s); CloseDevice((struct IORequest*)&tr); return 0; }
