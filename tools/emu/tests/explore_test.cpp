// Explore chooses its own installed region and routes that choice into the
// real wild encounter builder without changing the egg region.
#include "Arduino.h"
#include "Arduino_GFX_Library.h"
#include "Preferences.h"
#include "pet.h"
#include "species.h"
#include "party.h"
#include "i18n.h"
#include <cstdio>

uint32_t g_seed = 0xE7A0;
FakeSerial Serial;
FakeESP ESP;
FakeWire Wire;
volatile int g_touchX = 0, g_touchY = 0;
volatile bool g_touchDown = false;
void FakeESP::restart() { exit(0); }
int FakeSerial::available() { return 0; }
String FakeSerial::readStringUntil(char) { return String(""); }

void setup();
void onTap(int16_t x, int16_t y);
bool startWildBattle(uint8_t region, bool hard);
int8_t exploreRegionHit(int16_t x, int16_t y);
int uiTapFinger();
extern Pet pet;
extern bool exploreOpen;
extern uint8_t exploreRegion;
extern int16_t wildDex;
extern bool btlWild;
extern Arduino_Canvas *gfx;
const char *btlTierTag();
void renderBattle();
void render();
extern bool battleOpen;
extern Party party;
extern bool partyOpen, boxOpen, cardOpen;
extern uint8_t partyDetail, boxDetail, cardPage;
uint8_t lineRarity(int16_t dex);
void renderPartyDetail();
void renderBoxDetail();
void renderCard();

// Which tag is on the panel's top rows: R_RARO, R_LEGENDARIO, or 0 for none.
// A tag's left padding is a solid run of its fill, which text never makes.
static int tagOnPanel() {
  for (int y = 10; y < 90; y++)
    for (int x = 0, run = 0; x < 466; x++) {
      uint16_t px = gfx->buffer()[y * 466 + x];
      bool same = x && px == gfx->buffer()[y * 466 + x - 1];
      run = (px == UI_BAR_WARN || px == 0x4C98) ? (same ? run + 1 : 1) : 0;
      if (run >= 60) return px == 0x4C98 ? R_RARO : R_LEGENDARIO;
      if (run >= 30 && px == 0x4C98) return R_RARO;
    }
  return 0;
}

// Anything drawn in those rows beyond the glass.
static bool offGlass() {
  for (int y = 10; y < 90; y++)
    for (int x = 0; x < 466; x++) {
      int dx = x - 233, dy = y - 233;
      if (dx * dx + dy * dy > 233 * 233 && gfx->buffer()[y * 466 + x] != RGB565_BLACK)
        return true;
    }
  return false;
}

static int bad = 0;
static void ck(bool ok, const char *what) {
  printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) bad++;
}

static bool measureRegionControl(int8_t direction, int16_t &left, int16_t &top,
                                 int16_t &right, int16_t &bottom) {
  left = top = 466;
  right = bottom = -1;
  for (int16_t py = 0; py < 466; py++)
    for (int16_t px = 0; px < 466; px++)
      if (exploreRegionHit(px, py) == direction) {
        if (px < left) left = px;
        if (px > right) right = px;
        if (py < top) top = py;
        if (py > bottom) bottom = py;
      }
  return right >= left && bottom >= top;
}

int main() {
  setup();
  pet.setRegion(0);
  pet.dbgHatchAs(6, false);
  gRegionArt = 0xFFFF;
  exploreOpen = true;
  exploreRegion = 0;

    int16_t rightL, rightT, rightR, rightB, leftL, leftT, leftR, leftB;
    ck(measureRegionControl(1, rightL, rightT, rightR, rightB),
      "the next-region control has a hit area");
    ck(measureRegionControl(-1, leftL, leftT, leftR, leftB),
      "the previous-region control has a hit area");
    ck(rightR - rightL + 1 >= uiTapFinger() && rightB - rightT + 1 >= uiTapFinger(),
      "the next-region control is finger-sized in both dimensions");
    ck(leftR - leftL + 1 >= uiTapFinger() && leftB - leftT + 1 >= uiTapFinger(),
      "the previous-region control is finger-sized in both dimensions");
    int16_t rightX = (rightL + rightR) / 2, rightY = (rightT + rightB) / 2;
    int16_t leftX = (leftL + leftR) / 2, leftY = (leftT + leftB) / 2;
  onTap(rightX, rightY);
  ck(exploreRegion == 1, "the Explore selector advances to Johto");
  ck(pet.region == 0, "changing Explore does not change the egg region");
  onTap(leftX, leftY);
  ck(exploreRegion == 0, "the Explore selector can move back to Kanto");

  gRegionArt = (uint16_t)((1u << 0) | (1u << 2));
  exploreRegion = 0;
  onTap(rightX, rightY);
  ck(exploreRegion == 2, "the selector skips a region whose pack is missing");

  gRegionArt = 0xFFFF;
  ck(startWildBattle(1, false), "an installed selected region starts an encounter");
  ck(wildDex >= REGIONS[1].lo && wildDex <= REGIONS[1].hi,
     "the encounter comes from the selected region, not the egg region");

  // Every tier, through the real encounter and the real renderer. The pixel is
  // on the tag's left padding, where only its fill colour can be.
  int seen[4] = { 0 }, wrong = 0, evoTagged = 0;
  for (int i = 0; i < 1500; i++) {
    if (!startWildBattle(0, false)) { wrong++; continue; }
    uint8_t tier = lineRarity(wildDex);
    bool evo = DEX_TBL[wildDex].rarity == R_EVO;
    if (seen[evo ? R_EVO : tier]++ >= 3 && !(evo && tier >= R_RARO && evoTagged++ < 5)) continue;
    renderBattle();
    uint16_t px = gfx->buffer()[132 * 466 + 78];
    uint16_t want = tier == R_LEGENDARIO ? UI_BAR_WARN : 0x4C98;
    bool tagged = tier >= R_RARO;
    if ((btlTierTag() != nullptr) != tagged) wrong++;
    if (tagged ? px != want : (px == UI_BAR_WARN || px == 0x4C98)) wrong++;
  }
  ck(seen[R_EVO] && seen[R_COMUN] && seen[R_RARO] && seen[R_LEGENDARIO],
     "the sample met every tier");
  ck(evoTagged > 0, "and evolved creatures from a Rare line, which are tagged too");
  ck(wrong == 0, "only a wild Rare or Legendary line draws its tag, in its own colour");
  while (DEX_TBL[wildDex].rarity != R_LEGENDARIO) startWildBattle(0, false);
  btlWild = false;
  ck(btlTierTag() == nullptr, "a legendary that is not wild has no tag");

  // The egg's own label. It was drawn and then painted over by the panel behind
  // it, so what counts is the pixels left at the END of the render.
  battleOpen = false;
  exploreOpen = false;
  for (int d = 1; d <= 40; d++) pet.dbgHatchAs(d, false);
  int eggs[4] = { 0 }, eggWrong = 0;
  for (int i = 0; i < 3000 && !(eggs[R_COMUN] && eggs[R_RARO] && eggs[R_LEGENDARIO]); i++) {
    pet.newEgg();
    uint8_t tier = pet.eggRarity();
    if (eggs[tier]++) continue;
    render();
    int gold = 0, blue = 0;
    for (int y = 314; y < 336; y++)
      for (int x = 100; x < 366; x++) {
        uint16_t px = gfx->buffer()[y * 466 + x];
        gold += px == UI_BAR_WARN;
        blue += px == 0x4C98;
      }
    if ((gold > 50) != (tier == R_LEGENDARIO) || (blue > 50) != (tier == R_RARO)) eggWrong++;
  }
  ck(eggs[R_COMUN] && eggs[R_RARO] && eggs[R_LEGENDARIO], "the eggs covered every tier");
  ck(eggWrong == 0, "a Rare or Legendary egg's label survives to the panel, a Common has none");

  // An evolved creature takes the tier of what it grew from. Walked FORWARD from
  // each base here, so this is not the firmware's own backward search again.
  int lineWrong = 0;
  for (int b = 1; b <= DEX_COUNT; b++) {
    if (DEX_TBL[b].rarity == R_EVO) { if (lineRarity(b) == R_EVO) lineWrong++; continue; }
    for (int d = b, hop = 0; d && hop < 4; d = DEX_TBL[d].evolvesTo, hop++)
      if (lineRarity(d) != DEX_TBL[b].rarity) {
        printf("      %s: %u, but %s is %u\n", DEX_TBL[d].name, lineRarity(d),
               DEX_TBL[b].name, DEX_TBL[b].rarity);
        lineWrong++;
      }
  }
  ck(lineWrong == 0, "every evolution carries its base form's tier");
  for (int e = 0; e < EEVEE_EVO_COUNT; e++)
    if (lineRarity(EEVEE_EVOS[e]) != DEX_TBL[133].rarity) lineWrong++;
  ck(lineWrong == 0, "and so does every EEVEE branch");
  ck(DEX_TBL[149].rarity == R_EVO && lineRarity(149) == R_RARO, "DRAGONITE is Rare, as DRATINI is");

  // The three screens, in every language: the right tag, and on the glass.
  int shown[4] = { 0 }, sheetBad = 0, boxBad = 0, cardBad = 0, clipped = 0;
  for (int l = 0; l < LANG_COUNT; l++) {
    gLang = (Lang)l;
    for (int d = 1; d <= DEX_COUNT; d++) {
      uint8_t tier = lineRarity(d);
      if (tier < R_RARO && d % 40) continue;      // the plain ones are sampled
      shown[tier]++;
      int want = tier >= R_RARO ? tier : 0;
      PartyMon m; m.dex = d; m.level = 100; m.shiny = 1;
      party.slots[0] = m; party.box[0] = m;
      partyDetail = 1; renderPartyDetail();
      sheetBad += tagOnPanel() != want; clipped += offGlass();
      boxDetail = 1; renderBoxDetail();
      boxBad += tagOnPanel() != want; clipped += offGlass();
      partyDetail = boxDetail = 0;
      pet.speciesId = d; cardPage = 0;
      for (int n = 0; n < 2; n++) {               // with and without a nickname
        snprintf(pet.nick, sizeof(pet.nick), "%s", n ? "NESSIE" : "");
        renderCard();
        cardBad += tagOnPanel() != want; clipped += offGlass();
      }
    }
  }
  printf("      checked %d plain, %d rare, %d legendary\n", shown[R_COMUN], shown[R_RARO], shown[R_LEGENDARIO]);
  ck(shown[R_COMUN] && shown[R_RARO] && shown[R_LEGENDARIO], "the screens met every tier");
  ck(sheetBad == 0, "the party sheet shows the right tag, or none");
  ck(boxBad == 0, "the box sheet shows the right tag, or none");
  ck(cardBad == 0, "the pet's card shows the right tag, or none");
  ck(clipped == 0, "nothing in those rows leaves the round glass");

  printf("%s\n", bad ? "FAILURES" : "all good");
  return bad ? 1 : 0;
}