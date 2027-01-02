// Bringing on another creature mid-fight: that the whole squad is offered, and
// that whoever replaces a fainted one is somebody who can still stand.
//
// Both halves assumed a small squad used in order. The list drew and answered
// only its first four, and a faint always brought on "the next index", so after
// switching ahead the healthy ones behind were skipped and the fight was lost.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "party.h"
#include "battle.h"
#include <cstdio>
uint32_t g_seed=5; FakeSerial Serial; FakeESP ESP; FakeWire Wire;
volatile int g_touchX=0,g_touchY=0; volatile bool g_touchDown=false;
void FakeESP::restart(){exit(0);}
int FakeSerial::available(){return 0;}
String FakeSerial::readStringUntil(char){return String("");}

void setup(); void render(); void battleTap(int16_t,int16_t);
void startBattle(int16_t dex, uint8_t lvl);
int btlSwitchAt(int16_t x, int16_t y);
int btlCellIndexAt(int16_t x, int16_t y);
extern Pet pet;
extern bool battleOpen, btlOver, btlWon;
extern Combatant btlYou, btlFoe, btlSquad[];
extern uint8_t btlSquadN, btlSquadAt, btlMenu, btlMsgCount;

static int bad=0;
static void ck(bool ok,const char*w){printf("%s  %s\n",ok?"PASS":"FAIL",w); if(!ok)bad++;}

// The middle of slot i's hit area, MEASURED off the function the taps go through.
static bool centre(int i, int *cx, int *cy){
  int x0=999,x1=-1,y0=999,y1=-1;
  for(int y=0;y<466;y++) for(int x=0;x<466;x++) if(btlSwitchAt(x,y)==i){
    if(x<x0)x0=x; if(x>x1)x1=x; if(y<y0)y0=y; if(y>y1)y1=y; }
  *cx=(x0+x1)/2; *cy=(y0+y1)/2;
  return x1>=0;
}
static void fight(int banked){
  for(int i=0;i<PARTY_SLOTS;i++){ PartyMon m;
    if(i<banked){ m.dex=10+i*10; m.level=40; m.ivAtk=m.ivDef=m.ivSpe=m.ivHp=20;
      for(int k=0;k<MOVE_SLOTS;k++) m.moves[k]=k+1; }
    party.replaceAt(i,m); }
  startBattle(129,5);                       // a foe that will not end it early
  btlFoe.hp=btlFoe.maxHp=30000;
  btlMsgCount=0;
}
// Put `at` out on 1 HP and poisoned, then take a turn: it cannot survive it.
static void faintAt(uint8_t at){
  btlSquadAt=at; btlYou=btlSquad[at];
  btlYou.hp=1; btlYou.ailment=AIL_POISON; btlMenu=1; btlMsgCount=0;
  for(int y=270;y<390 && !btlMsgCount;y+=10) battleTap(140,y);   // any move it has
}
static void dismiss(){ for(int i=0;i<20 && btlMsgCount;i++) battleTap(233,300); }

int main(){
  setup();
  for(int i=0;i<4;i++) render();
  if (pet.awaitingStarter()) pet.chooseStarter(4);
  if (pet.isEgg()) pet.dbgHatchAs(6,false);
  pet.ageMinutes=60UL*40;
  while (pet.hasLearnOffer()) pet.declineLearn();

  // ---- everybody in the squad can be chosen
  fight(6);
  ck(btlSquadN==6, "a full team is six creatures");
  for(int i=1;i<6;i++){
    fight(6); btlMenu=2; render();
    int x,y; bool there=centre(i,&x,&y);
    if(there) battleTap(x,y);
    char w[64]; snprintf(w,sizeof(w),"number %d in the squad can be brought on",i+1);
    ck(there && btlSquadAt==i, w);
  }
  // the six tile: no dead pixel between two of them, and none off the glass
  {
    fight(6);
    int hole=0, off=0;
    int ax,ay,bx,by; centre(0,&ax,&ay); centre(5,&bx,&by);
    for(int y=ay;y<=by;y++) for(int x=ax;x<=bx;x++) if(btlSwitchAt(x,y)<0) hole++;
    for(int i=0;i<6;i++){ int x,y; centre(i,&x,&y); int dx=x-233,dy=y-233;
      if(dx*dx+dy*dy>200*200) off++; }
    ck(!hole, "there is no dead gap between the six");
    ck(!off, "and every one is well inside the round panel");
  }
  // four or fewer keep the big cells, exactly where the move grid has them
  {
    fight(3);
    bool same=btlSquadN==4;
    for(int y=0;y<466;y++) for(int x=0;x<466;x++)
      if(btlSwitchAt(x,y)!=btlCellIndexAt(x,y)) same=false;
    ck(same, "a squad of four still gets the larger two-by-two cells");
  }

  // ---- who comes on after a faint
  fight(6); faintAt(5);
  ck(btlYou.fainted() && !btlOver, "fainting in the LAST slot does not lose with five healthy");
  dismiss();
  ck(!btlOver && btlSquadAt==0 && !btlYou.fainted(), "the first one still standing comes on");

  fight(6); btlSquad[1].hp=0; btlSquad[2].hp=0; faintAt(0); dismiss();
  ck(!btlOver && btlSquadAt==3 && !btlYou.fainted(), "one that already fainted is never sent back in");

  fight(6); for(int i=0;i<5;i++) btlSquad[i].hp=0;
  faintAt(5);
  ck(btlOver && !btlWon, "and with nobody left the fight is lost");

  printf("%s\n", bad?"FAILURES":"all good");
  return bad?1:0;
}
