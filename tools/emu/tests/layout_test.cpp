// Is every button tappable where it is DRAWN?
//
// Each screen is rendered for real with the canvas recording its outlined shapes,
// and then each shape is tapped through onTap() at its centre and just inside all
// four edges. The five taps have to do the same thing. Nothing here knows where
// any button is: a test with its own copy of the layout drifts from the layout.
//
// The number of LIVE shapes per screen is pinned as well. Without that, a button
// whose hit area moved away completely would do nothing at all five points, which
// is perfectly consistent.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "party.h"
#include "inventory.h"
#include "link.h"
#include "i18n.h"
#include "audio.h"
#include <chrono>
#include <cstdio>
#include <functional>
#include <string>
#include <thread>
#include <vector>
uint32_t g_seed=5; FakeSerial Serial; FakeESP ESP; FakeWire Wire;
volatile int g_touchX=0,g_touchY=0; volatile bool g_touchDown=false;
void FakeESP::restart(){exit(0);}
int FakeSerial::available(){return 0;}
String FakeSerial::readStringUntil(char){return String("");}

void setup(); void render(); void onTap(int16_t,int16_t);
void uiTileGo(int); uint8_t uiCurrentScreen();
void startBattle(int16_t dex, uint8_t lvl);
void openKeyboardFor(uint8_t);
void pickDefault(uint8_t);
extern Arduino_Canvas *gfx;
extern Pet pet;
extern Link lan;
extern bool gameOpen, sackOpen, spdOpen;
extern uint32_t bathUntil;
extern bool galleryPick, gymPick, gymOpen, gymHard, exploreHard, cardOpen, kbOpen, menuOpen;
extern bool clockOpen, trainOpen, movePickOpen, battleOpen, lanOpen, pickOpen, bagOpen, boxOpen;
extern bool releaseConfirm, lanWantHost, pickHard, btlOver, btlWild, galleryOpen, galleryDirty;
extern uint8_t gymPage, gymRegion, galleryRegion, galleryPage, rpickPage, cardPage, movePickSlot;
extern uint8_t movePickParty, movePickPage, partyDetail, boxDetail, boxSwapFrom, boxSel, boxPage;
extern uint8_t bagPage, martPage, pickTrainer, pickPage, exploreRegion, btlMenu, btlMsgCount;
extern uint8_t btlBagPage, choiceKind, nameLen;
extern uint16_t squadMask;
extern int16_t galleryDetail;
extern int clockH, clockM;
extern uint32_t confirmUntil, feedMenuUntil, choiceUntil;
extern ItemKey martConfirmItem;
extern char nameBuf[12];

static int bad=0;
static void ck(bool ok,const std::string&w){printf("%s  %s\n",ok?"PASS":"FAIL",w.c_str()); if(!ok)bad++;}

static PartyMon savedParty[PARTY_SLOTS], savedBox[BOX_SLOTS];
static int16_t savedDex;

static void delay_real(){ std::this_thread::sleep_for(std::chrono::milliseconds(1)); }

// Back to one known state, with nothing open. A tap may have done anything.
static void reset(){
  for(int i=0;i<PARTY_SLOTS;i++) party.slots[i]=savedParty[i];
  for(int i=0;i<BOX_SLOTS;i++) party.box[i]=savedBox[i];
  pet.speciesId=savedDex; pet.sleeping=false; pet.ceremony=CER_NONE; pet.wallet=5000;
  uiTileGo(2);
  battleOpen=lanOpen=pickOpen=bagOpen=clockOpen=kbOpen=menuOpen=trainOpen=cardOpen=false;
  movePickOpen=releaseConfirm=gymHard=exploreHard=gymPick=galleryPick=btlOver=btlWild=false;
  gymPage=gymRegion=galleryRegion=galleryPage=rpickPage=cardPage=movePickSlot=0;
  movePickParty=movePickPage=boxSwapFrom=boxSel=boxPage=bagPage=martPage=pickPage=0;
  gameOpen=sackOpen=spdOpen=false; bathUntil=0;
  btlMenu=btlMsgCount=btlBagPage=choiceKind=0;
  exploreRegion=0; pickTrainer=0; pickHard=false; squadMask=3; lanWantHost=true;
  confirmUntil=feedMenuUntil=choiceUntil=0;
  clockH=12; clockM=30; nameLen=0; nameBuf[0]=0;
  setLang(LANG_EN); audioSetVolume(5);
  lan.state=LINK_OFF;
  while(pet.hasLearnOffer()) pet.declineLearn();
  for(ItemKey k=1;k<ITEM_COUNT;k++) if(!bag.count(k)) bag.add(k,1);
  // A medal banner is a box too. Let any that a tap earned run out.
  emuSetTimeScale(2000);
  while(pet.showMedal()||pet.showMilestone()) delay_real();
  emuSetTimeScale(1);
  g_seed=5;
}

// Everything a tap in this test can change, as one comparable value.
static std::string state(){
  char b[400]; int banked=0;
  for(int i=0;i<PARTY_SLOTS;i++) banked=banked*31+party.slots[i].dex;
  for(int i=0;i<BOX_SLOTS;i++) banked=banked*31+party.box[i].dex;
  uint32_t mv=0; for(int i=0;i<4;i++) mv=mv*131+pet.moves[i];
  snprintf(b,sizeof b,"%d|%d %d %d %d|%d %d %d|%d %d %d|%d %d %d %d|%d %d %d %d|%d %d|%d %d %d %d|%d %d|%u %u %u|%d %d|%s|%d %d|%u|%d %d|%d %d|%d %d %d %d",
    uiCurrentScreen(), gymHard,gymRegion,gymPick,exploreHard, exploreRegion,galleryRegion,galleryDetail,
    cardPage,movePickSlot,movePickParty, partyDetail,boxDetail,boxSwapFrom,boxSel,
    pickTrainer,pickHard,squadMask,lanWantHost, clockH,clockM,
    battleOpen,btlMenu,btlMsgCount,btlOver, choiceKind,releaseConfirm,
    confirmUntil!=0,feedMenuUntil!=0,(unsigned)martConfirmItem, (int)gLang,audioVolume(), nameBuf,
    pet.speciesId,pet.sleeping, mv, banked,(int)pet.ceremony, trainOpen,menuOpen, gameOpen,sackOpen,spdOpen,bathUntil!=0);
  return b;
}

// `live` is how many of the shapes must do something, `dead` how many are drawn
// as a box but are not controls (titles, readouts).
static void screen(const char*name,std::function<void()> open,int live,int dead=0,int steppers=0){
  reset(); open();
  gfx->shapes.clear(); gfx->recording=true; galleryDirty=true; render(); gfx->recording=false;
  // The same rectangle is usually filled and then outlined; and a box that has
  // another box inside it is a panel, not a button.
  std::vector<Arduino_Canvas::Shape> all, leaf;
  for(auto &s:gfx->shapes){
    if(s.w<44||s.h<30||s.w>440) continue;   // the last is the glass itself
    bool dup=false;
    for(auto &o:all) if(abs(o.x-s.x)<3&&abs(o.y-s.y)<3&&abs(o.w-s.w)<5&&abs(o.h-s.h)<5) dup=true;
    if(!dup) all.push_back(s);
  }
  // A modal's panel is drawn last and hides what is under it.
  for(size_t i=0;i<all.size();i++){
    auto &s=all[i]; bool panel=false, covered=false;
    for(size_t j=0;j<all.size();j++) if(i!=j){
      auto &o=all[j];
      if(o.x>=s.x&&o.y>=s.y&&o.x+o.w<=s.x+s.w&&o.y+o.h<=s.y+s.h) panel=true;
      bool hit=o.x<s.x+s.w&&s.x<o.x+o.w&&o.y<s.y+s.h&&s.y<o.y+o.h;
      // circles: their boxes overlap in the corners when they do not
      if(s.round&&o.round){ int dx=(s.x+s.w/2)-(o.x+o.w/2),dy=(s.y+s.h/2)-(o.y+o.h/2),rr=(s.w+o.w)/2-2; hit=dx*dx+dy*dy<rr*rr; }
      if(j>i&&hit) covered=true;
    }
    if(!panel&&!covered) leaf.push_back(s);
  }
  int nLive=0,nDead=0,nStep=0,wrong=0;
  for(auto &s:leaf){
    int cx=s.x+s.w/2, cy=s.y+s.h/2;
    int px[5]={cx,s.x+3,s.x+s.w-4,cx,cx}, py[5]={cy,cy,cy,s.y+3,s.y+s.h-4};
    std::string got[5];
    std::string before;
    for(int k=0;k<5;k++){ reset(); open(); before=state(); onTap(px[k],py[k]); got[k]=state(); }
    // One box, two controls: "< KANTO >" steps back on its left, on on its right.
    if(got[0]==before&&got[1]!=before&&got[2]!=before&&got[1]!=got[2]){ nStep++; continue; }
    if(got[0]==before) nDead++; else nLive++;
    for(int k=1;k<5;k++) if(got[k]!=got[0]){
      wrong++;
      printf("      %s: box %d,%d %dx%d answers differently at %d,%d\n",name,s.x,s.y,s.w,s.h,px[k],py[k]);
    }
  }
  // How tall each control REALLY is, measured off its answers; and whether the gap
  // between two rows of a list belongs to one of them. A question's YES and NO are
  // exempt: between those, nothing is the right answer.
  if(std::string(name).find('?')==std::string::npos){
    auto at=[&](int x,int y){ reset(); open(); onTap(x,y); return state(); };
    reset(); open(); std::string idle=state();
    int least=999, leak=0;
    for(auto&a:leaf){
      int x=a.x+a.w/2; std::string me=at(x,a.y+a.h/2);
      if(me==idle) continue;
      int t=a.y+a.h/2, b=t;
      while(t>0&&at(x,t-1)==me) t--;
      while(b<465&&at(x,b+1)==me) b++;
      if(b-t+1<least) least=b-t+1;
      for(auto&o:leaf) if(abs(o.x+o.w/2-x)<3&&o.y>=a.y+a.h&&o.y-a.y-a.h<=16){
        std::string g=at(x,(a.y+a.h+o.y)/2);
        if(g!=me&&g!=at(x,o.y+o.h/2)){ leak++; printf("      %s: the gap at %d,%d belongs to neither row\n",name,x,(a.y+a.h+o.y)/2); }
      }
    }
    printf("      %-12s smallest control is hit over %d px\n",name,least);
    if(least<48||leak){ wrong++; }
  }
  char m[120];
  snprintf(m,sizeof m,"%-12s %d live, %d inert, %d stepper (want %d, %d, %d)",name,nLive,nDead,nStep,live,dead,steppers);
  ck(wrong==0&&nLive==live&&nDead==dead&&nStep==steppers,m);
}

int main(){
  setup();
  for(int i=0;i<4;i++) render();
  pet.chooseStarter(4);
  if(pet.isEgg()) pet.dbgHatchAs(6,false);
  pet.ageMinutes=60UL*60; pet.relearnFromLevel();
  savedDex=pet.speciesId;
  for(int i=0;i<PARTY_SLOTS;i++){ PartyMon m; m.dex=9+i; m.level=40; m.ivAtk=m.ivDef=m.ivSpe=m.ivHp=20;
    for(int k=0;k<4;k++) m.moves[k]=k+1; savedParty[i]=m; }
  savedParty[5]=PartyMon();                       // one free, so a box sheet can open
  for(int i=0;i<BOX_SLOTS;i++){ PartyMon m; m.dex=20+i; m.level=20; for(int k=0;k<4;k++) m.moves[k]=k+1; savedBox[i]=m; }
  for(ItemKey k=1;k<ITEM_COUNT;k++) bag.add(k,1);

  screen("home",      []{}, 4);
  screen("menu",      []{ menuOpen=true; }, 6);
  screen("train",     []{ trainOpen=true; }, 3);
  screen("evolve?",   []{ choiceKind=1; choiceUntil=millis()+9000; }, 2);
  screen("let go?",   []{ confirmUntil=millis()+9000; }, 4);   // + two home icons: any tap closes it
  screen("explore",   []{ uiTileGo(3); }, 2, 1, 1);
  screen("mart",      []{ uiTileGo(4); }, 4);             // the title backs out, like any miss
  screen("mart buy?", []{ uiTileGo(4); martConfirmItem=1; }, 2, 1);
  screen("gym region",[]{ uiTileGo(5); }, 4);
  screen("gyms",      []{ uiTileGo(5); gymPick=false; }, 3, 4);
  screen("dex region",[]{ uiTileGo(6); }, 3);
  screen("party",     []{ uiTileGo(1); }, 8);
  screen("party mon", []{ uiTileGo(1); partyDetail=1; }, 6);
  screen("release?",  []{ uiTileGo(1); partyDetail=1; releaseConfirm=true; }, 2, 1);
  screen("box",       []{ uiTileGo(1); boxOpen=true; }, 7);
  screen("box mon",   []{ uiTileGo(1); boxOpen=true; boxDetail=1; }, 6);
  screen("card moves",[]{ cardOpen=true; cardPage=2; }, 4);
  screen("move pick", []{ cardOpen=true; cardPage=2; movePickOpen=true; movePickSlot=0; }, 5);
  screen("clock",     []{ clockOpen=true; }, 8, 1);       // the sound switch is stubbed here
  screen("keyboard",  []{ openKeyboardFor(0); nameLen=0; nameBuf[0]=0; }, 29, 2);
  screen("team pick", []{ pickDefault(2); pickOpen=true; }, 8);
  screen("lan",       []{ lanOpen=true; }, 2);
  screen("battle",    []{ startBattle(9,50); btlMsgCount=0; }, 4, 2);        // + the two HP plates
  screen("fight",     []{ startBattle(9,50); btlMsgCount=0; btlMenu=1; }, 7);  // plates back out
  screen("battle bag",[]{ startBattle(9,50); btlMsgCount=0; btlWild=true; btlMenu=3; }, 7);

  // The LAN button, reported from a board as hard to press. What matters is where
  // a finger that MISSES it lands: that used to close the screen underneath.
  {
    int wrong=0;
    for(int pass=0;pass<2;pass++)
      for(int dy=-12;dy<=12;dy+=4) for(int dx=-130;dx<=130;dx+=26){
        reset(); uiTileGo(5); gymPick=(pass==0);
        gfx->shapes.clear(); gfx->recording=true; render(); gfx->recording=false;
        Arduino_Canvas::Shape b=gfx->shapes[0];      // the lowest box drawn
        for(auto&s:gfx->shapes) if(s.w>100&&s.w<440&&s.y>b.y) b=s;
        int x=233+dx, y=(dy<0?b.y+dy:b.y+b.h+dy);
        onTap(x,y);
        if(!lanOpen){ wrong++; printf("      %s: a tap at %d,%d missed\n",pass?"ladder":"chooser",x,y); }
      }
    ck(wrong==0, "a tap 12 px off the LAN button still opens it, on both screens");
    reset(); uiTileGo(5); onTap(233,424);
    ck(!gymOpen&&!lanOpen, "and BACK under it still goes back");
  }

  // The opposite mistake: something answering where nothing is drawn. Integer
  // division truncates towards zero, so one whole cell above and to the left of a
  // grid still came out as row or column 0.
  reset(); openKeyboardFor(0); nameLen=0; nameBuf[0]=0;
  onTap(233,104);
  ck(nameLen==0, "tapping the name box does not type a letter");
  onTap(20,175);
  ck(nameLen==0, "nor does tapping left of the keys");
  onTap(70,175);
  ck(nameLen==1&&nameBuf[0]=='A', "and the A key still types A");
  reset(); uiTileGo(6); galleryPick=false;
  onTap(30,200);
  ck(galleryDetail==0, "left of the Pokedex grid opens nothing");
  onTap(110,120);
  ck(galleryDetail==1, "and its first cell still opens");

  printf("%s\n", bad?"FAILURES":"all good");
  return bad?1:0;
}
