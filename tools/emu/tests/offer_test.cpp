// "Stay together" and "Keep form": the two offers a player can turn down.
//
// Reported from a board: the farewell message stayed up after STAY TOGETHER.
// Two causes, both pinned here. The menu's RETIRE asks the same question with
// the same button and ignored the answer, and neither answer was ever saved, so
// any restart brought the message back.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "party.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>
uint32_t g_seed = 1234; FakeSerial Serial; FakeESP ESP; FakeWire Wire;
volatile int g_touchX = 0, g_touchY = 0; volatile bool g_touchDown = false;
void FakeESP::restart() { exit(0); }
int FakeSerial::available() { return 0; }
String FakeSerial::readStringUntil(char) { return String(""); }
void setup(); void loop();
void uiConfirmRects(int *b1Top, int *b1Bot, int *b2Top, int *b2Bot);
extern Pet pet;
extern uint8_t choiceKind;
extern uint32_t choiceUntil;

static int bad = 0;
static void ck(bool ok, const char *w) { printf("%s  %s\n", ok ? "PASS" : "FAIL", w); if (!ok) bad++; }

static void pump(int n) {
  for (int i = 0; i < n; i++) { std::this_thread::sleep_for(std::chrono::milliseconds(30)); loop(); }
}
static void tap(int x, int y) {
  g_touchX = x; g_touchY = y; g_touchDown = true; emuFireInterrupt(); pump(4);
  g_touchDown = false; emuFireInterrupt(); pump(3);
}
static void tapStay() {
  int a, b, top, bot;
  uiConfirmRects(&a, &b, &top, &bot);
  tap(233, (top + bot) / 2);
}

static void raise(Pet &p, int16_t dex, uint32_t age) {
  p.dbgHatchAs(dex, false);
  p.ageMinutes = age;
  while (p.hasLearnOffer()) p.declineLearn();
  p.fullness = p.joy = p.energy = p.hygiene = 100;
}

static uint16_t crc(const std::vector<uint8_t> &b, size_t n) {
  uint16_t c = 0xFFFF;
  for (size_t i = 0; i < n; i++) {
    c ^= (uint16_t)b[i] << 8;
    for (int k = 0; k < 8; k++) c = (c & 0x8000) ? (c << 1) ^ 0x1021 : c << 1;
  }
  return c;
}

#define HARIYAMA 297   // a final form
#define CHARMELEON 5   // evolves at 36
#define L80 (79UL * 60 + 10)

int main() {
  setup();
  if (pet.awaitingStarter()) pet.chooseStarter(4);

  // --- both roads to STAY TOGETHER, through the real touch handler
  raise(pet, HARIYAMA, L80);
  pump(3);
  ck(pet.wantFarewellButton(), "a level 80 final form is offered its farewell");
  tap(233, 205);
  ck(choiceKind == 2, "tapping the message opens the question");
  tapStay();
  ck(choiceKind == 0 && !pet.wantFarewellButton(), "STAY TOGETHER there takes the message away");

  raise(pet, HARIYAMA, L80);
  ck(pet.wantFarewellButton(), "a new creature does not inherit the last one's answer");
  choiceKind = 3; choiceUntil = millis() + 12000;       // the menu's RETIRE
  tapStay();
  ck(choiceKind == 0 && !pet.wantFarewellButton(), "and so does STAY TOGETHER from the menu's RETIRE");

  // --- it holds across a restart, and comes back a day later
  {
    Pet p;
    p.begin();
    ck(p.speciesId == HARIYAMA && p.canFarewellNow() && !p.wantFarewellButton(),
       "the answer survives a restart");
    p.ageMinutes += OFFER_HOLD_MIN - 1;
    ck(!p.wantFarewellButton(), "and holds for the whole day");
    p.ageMinutes += 1;
    ck(p.wantFarewellButton(), "then the offer returns");
  }

  // --- a creature too young for a farewell loses nothing by staying
  raise(pet, HARIYAMA, FAREWELL_AGE_MIN - 10);
  pet.declineFarewell();
  pet.ageMinutes = FAREWELL_AGE_MIN;
  ck(pet.wantFarewellButton(), "STAY before the farewell is earned does not postpone it");

  // --- each creature keeps its own answer through a swap
  raise(pet, HARIYAMA, L80);
  pet.declineFarewell();
  PartyMon declined = pet.toPartyMon();
  raise(pet, HARIYAMA, L80 + 2000);
  PartyMon other = pet.toPartyMon();
  pet.switchTo(declined);
  ck(!pet.wantFarewellButton(), "a declined farewell is still declined after a swap");
  pet.ageMinutes += OFFER_HOLD_MIN;
  ck(pet.wantFarewellButton(), "and still comes back a day later");
  pet.switchTo(declined);
  pet.switchTo(other);
  ck(pet.wantFarewellButton(), "one creature's answer does not silence another");

  // --- KEEP FORM: the next level, restarts and swaps included
  raise(pet, CHARMELEON, 49UL * 60 + 30);
  ck(pet.wantEvolveButton(), "a level 50 CHARMELEON is offered its evolution");
  pet.declineEvolve();
  ck(!pet.wantEvolveButton(), "KEEP FORM takes the offer away");
  {
    Pet p;
    p.begin();
    ck(p.speciesId == CHARMELEON && p.canEvolveNow() && !p.wantEvolveButton(),
       "KEEP FORM survives a restart");
  }
  PartyMon kept = pet.toPartyMon();
  pet.switchTo(kept);
  pet.ageMinutes = 50UL * 60 - 1;
  ck(!pet.wantEvolveButton(), "and a swap, to the last minute of the level");
  pet.ageMinutes++;
  ck(pet.wantEvolveButton(), "and is asked again at the next level exactly");

  // --- at 100 there is no next level, and it must not be a dead end
  raise(pet, CHARMELEON, 120UL * 60);
  pet.declineEvolve();
  ck(pet.level() == MAX_LEVEL && !pet.wantEvolveButton(), "KEEP FORM works at level 100");
  kept = pet.toPartyMon();
  pet.switchTo(kept);
  ck(!pet.wantEvolveButton(), "and through a swap");
  pet.ageMinutes += OFFER_HOLD_MIN;
  ck(pet.wantEvolveButton(), "but the offer returns a day later, not never");

  // --- records from before any of this
  kept.stateVersion = 1;
  kept.evoDeclinedLv = MAX_LEVEL;
  kept.farWait10 = kept.evoWait10 = 0xFF;               // padding, as an old build left it
  pet.switchTo(kept);
  ck(pet.wantEvolveButton(), "one that declined at 100 on an older build is offered again");
  declined.stateVersion = 1;
  declined.farWait10 = 0xFF;
  pet.switchTo(declined);
  ck(pet.wantFarewellButton(), "an old record's padding is never read as an answer");

  // --- a v2 checkpoint: the same record without the two ages on its end
  raise(pet, HARIYAMA, L80);
  pet.declineFarewell();
  pet.saveNow();
  for (const char *slot : { "petA", "petB" }) {
    std::vector<uint8_t> b = nvs()[slot];
    b.resize(b.size() - 8);
    b[4] = 2; b[5] = 0;
    b[6] = (uint8_t)b.size(); b[7] = (uint8_t)(b.size() >> 8);
    uint16_t c = crc(b, b.size() - 2);
    b[b.size() - 2] = (uint8_t)c; b[b.size() - 1] = (uint8_t)(c >> 8);
    nvs()[slot] = b;
  }
  nvs()["age"] = std::vector<uint8_t>(4, 0);            // the legacy keys cannot answer
  {
    Pet p;
    p.begin();
    ck(p.speciesId == HARIYAMA && p.ageMinutes == L80, "a v1.04 checkpoint still loads");
    ck(p.wantFarewellButton(), "with nothing declined");
  }

  printf("%s\n", bad ? "FAILURES" : "all good");
  return bad ? 1 : 0;
}
