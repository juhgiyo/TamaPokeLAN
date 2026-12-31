// The touch path from the interrupt to the resolved gesture, driven through the
// REAL loop()/handleTouch(). It covers the parts that were reported as "unstable
// touch": taps lost while the chip dozed, and rim drags stealing other gestures.
//
// What it cannot cover is the timing itself -- there is no I2C bus or QSPI flush
// here. That is what the TOUCH serial command is for, on a board.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "TouchDrvCSTXXX.hpp"
#include "Preferences.h"
#include "pet.h"
#include "party.h"
#include "touchdiag.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <thread>
uint32_t g_seed=11; FakeSerial Serial; FakeESP ESP; FakeWire Wire;
volatile int g_touchX=0,g_touchY=0; volatile bool g_touchDown=false;
void FakeESP::restart(){exit(0);}
int FakeSerial::available(){return 0;}
String FakeSerial::readStringUntil(char){return String("");}

void setup(); void loop();
void uiTileGo(int i); int uiTileIndex(); uint8_t uiRimPages();
void gymRowRect(int i, int *x, int *y, int *w, int *h);
extern Pet pet;
extern TouchDiag touchDiag;
extern Arduino_CO5300 *panel;
extern uint8_t dimStage;
extern bool gymOpen, gymPick, galleryOpen, galleryPick, pickOpen, menuOpen;
extern uint8_t gymPage, galleryPage, galleryRegion;
extern int16_t galleryDetail;

static int bad=0;
static void ck(bool ok,const char*w){printf("%s  %s\n",ok?"PASS":"FAIL",w); if(!ok)bad++;}

static void wait(int ms){ std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
// One poll: past the 50 Hz gate, then one pass of the real loop.
static void step(){ wait(22); loop(); }
static void down(int x,int y){ g_touchX=x; g_touchY=y; g_touchDown=true; emuFireInterrupt(); step(); }
static void move(int x,int y){ g_touchX=x; g_touchY=y; emuFireInterrupt(); step(); }
static void up(){ g_touchDown=false; emuFireInterrupt(); step(); step(); }
static void line(int x0,int y0,int x1,int y1,int n){
  down(x0,y0);
  for(int i=1;i<=n;i++) move(x0+(x1-x0)*i/n, y0+(y1-y0)*i/n);
  up();
}
// Along the rim at radius r, degrees clockwise from 3 o'clock.
static void arc(int r,int a0,int a1,int n){
  for(int i=0;i<=n;i++){
    double a=(a0+(double)(a1-a0)*i/n)*M_PI/180;
    int x=233+(int)lround(cos(a)*r), y=233+(int)lround(sin(a)*r);
    if(!i) down(x,y); else move(x,y);
  }
  up();
}
static void gyms(){ pickOpen=false; uiTileGo(5); gymPick=false; gymPage=0; }

int main(){
  setup();
  ck(Wire.streamTimeout <= 50, "setup() lowers Stream's 1000 ms read timeout");
  step(); step();
  pet.chooseStarter(4);
  if (pet.isEgg()) pet.dbgHatchAs(6,false);
  while (pet.hasLearnOffer()) pet.declineLearn();
  uiTileGo(2);
  step();

  // ---- the wake-up cycle
  Wire.probes=0; Wire.asleep=true; TouchDrvCST92xx::asleepReads=0;
  down(233,60); up();
  ck(Wire.probes>0 && Wire.probeAddr==0x5A, "the chip is addressed before it is read");
  ck(TouchDrvCST92xx::asleepReads==0, "so it is never read while asleep");
  ck(menuOpen, "and the tap that woke it still counts");
  menuOpen=false;

  // ---- touching must not blink the panel. loop() read the clock, the touch was
  // stamped a few ms later, and "idle for" came out negative -- so an unsigned
  // 49 days, and the deepest dim for one frame on every press and release.
  step();
  uint8_t lit=panel->brightness;
  panel->dimmest=255; TouchDrvCST92xx::readMs=4;
  for(int i=0;i<5;i++){ down(233,20); up(); }
  TouchDrvCST92xx::readMs=0;
  printf("      lit at %u, dimmest while tapping %u\n",lit,panel->dimmest);
  ck(lit>=100 && panel->brightness==lit && panel->dimmest>=lit, "a press or release never dims the panel");
  menuOpen=false; step();

  // One edge only, then the bus refuses twice. Nothing else will ever announce
  // this finger, so the interrupt has to survive the refusal.
  Wire.nackNext=2;
  down(233,60); step(); step();
  g_touchDown=false; step(); step();
  ck(Wire.nackNext==0, "the refused probe was retried");
  ck(menuOpen, "a tap whose first two probes were refused is not lost");
  menuOpen=false;

  // ... but not forever, or a dead chip has the bus hammered at 50 Hz.
  touchDiag=TouchDiag();
  Wire.nackNext=1000;
  down(233,60);
  for(int i=0;i<20;i++) step();
  int left=Wire.nackNext;
  step(); step(); step();
  ck(Wire.nackNext==left && touchDiag.dropped==1, "a chip that never answers is given up on");
  Wire.nackNext=0; g_touchDown=false;
  step();

  // ---- the rim
  int pages;
  gyms(); step(); pages=uiRimPages();
  ck(pages>1, "the gym ladder is paged, so the rim is live on it");

  line(452,233,150,233,8);
  ck(gymPage==0, "a swipe in from the right edge does not page");
  ck(uiTileIndex()==6, "it moves along the tile axis");

  gyms(); step();
  line(14,233,320,233,8);
  ck(gymPage==0 && uiTileIndex()==4, "and the same from the left edge");

  // few samples, as when a frame is being drawn: rim, then already past centre
  gyms(); step();
  line(452,233,150,233,2);
  ck(gymPage==0 && uiTileIndex()==6, "even when most of it was not sampled");

  gyms(); step();
  arc(212,-20,25,9);
  ck(gymOpen && gymPage==(pages>2?2:1), "a drag along the rim still pages, 20 degrees a page");

  // A tap in the corner of a row, sliding 25 px along the rim. Everywhere else on
  // the panel that is a tap.
  gyms(); step();
  int rx,ry,rw,rh; gymRowRect(0,&rx,&ry,&rw,&rh);
  int tx=rx+rw-10, ty=ry+12;
  ck((tx-233)*(tx-233)+(ty-233)*(ty-233) >= 186*186, "(the row's corner is on the rim)");
  line(tx,ty,tx+17,ty+19,3);
  ck(pickOpen && gymPage==0, "a wobbly tap on the rim is still a tap");
  pickOpen=false;

  // More than half a turn: measured from the start this wrapped and ran back.
  uiTileGo(6); galleryPick=false; galleryDetail=0;
  int best=0;
  for(int r=0;r<REGION_COUNT-1;r++){ galleryRegion=r; galleryPage=0; if(uiRimPages()>best){best=uiRimPages();} }
  for(int r=0;r<REGION_COUNT-1;r++){ galleryRegion=r; if(uiRimPages()==best) break; }
  galleryPage=0; step();
  arc(212,-60,150,30);
  int want=210/20; if(want>best-1) want=best-1;
  printf("      210 degrees over %d pages -> page %d\n",best,galleryPage+1);
  ck(galleryPage==want && want*20>=180, "a drag past half a turn keeps going forwards");

  // ---- the counters
  uiTileGo(2); step(); step(); step(); step(); step(); step();
  touchDiag=TouchDiag();
  step(); wait(130); loop();
  ck(touchDiag.gapMax>=130 && touchDiag.over100==1 && touchDiag.over250==0,
     "a 130 ms stall shows up as one gap over 100 ms");
  // A tap that begins and ends inside that stall: the chip said so, nobody saw it.
  uint32_t g0=touchDiag.ghosts;
  emuFireInterrupt(); step();
  ck(touchDiag.ghosts==g0+1, "a tap that was over before we looked is counted");
  down(233,200); up();
  ck(touchDiag.presses==1 && touchDiag.ghosts==g0+1, "and an ordinary one is not");

  printf("%s\n", bad?"FAILURES":"all good");
  return bad?1:0;
}
