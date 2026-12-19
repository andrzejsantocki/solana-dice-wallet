// Host preview: renders every firmware screen with the real LovyanGFX/M5GFX
// sprite code into PNG files, so the 240x135 layout can be reviewed without
// hardware. Built by tools/ui_preview/build.sh. All words/addresses below are
// layout samples (no valid checksum, no funds), never real wallet data.
#include <lgfx/v1/platforms/common.hpp>
#include <lgfx/v1/LGFX_Sprite.hpp>

#include <stdio.h>
#include <string.h>

#include "ui.h"
#include "wallet_core.h"

static void save(lgfx::LGFX_Sprite& s, const char* dir, const char* name) {
  char path[512];
  snprintf(path, sizeof(path), "%s/%s.ppm", dir, name);
  FILE* f = fopen(path, "wb");
  if (!f) { perror(path); return; }
  fprintf(f, "P6\n%d %d\n255\n", UI_W, UI_H);
  for (int y = 0; y < UI_H; ++y)
    for (int x = 0; x < UI_W; ++x) {
      uint16_t c = s.readPixel(x, y);
      uint8_t rgb[3] = {(uint8_t)(((c >> 11) & 31) * 255 / 31),
                        (uint8_t)(((c >> 5) & 63) * 255 / 63),
                        (uint8_t)((c & 31) * 255 / 31)};
      fwrite(rgb, 1, 3, f);
    }
  fclose(f);
  printf("%s\n", path);
}

int main(int argc, char** argv) {
  const char* dir = argc > 1 ? argv[1] : ".";
  lgfx::LGFX_Sprite s;
  s.setColorDepth(16);
  if (!s.createSprite(UI_W, UI_H)) return 1;

  // Public end-to-end test vector from tests/reference_vectors.json ("vn").
  // Known to everyone: never send funds to it.
  static const char mnemonic[] =
      "rude pulse bright ride nature deliver artist woman file heavy hunt heart "
      "peace subject verify flag hamster slot dream avocado jump cabin stand ginger";
  static const char address[] = "7QSCMMh1jNiAW8Cqt81A8Wj5PK283k1iJGPu5SMwKV3a";
  static const char fingerprint[] =
      "45ba6e3ac693a5e7067d45094b1cd46ebe8c97be18584835fb0628dc30f1f8b8";
  uint16_t off[24];
  uint8_t len[24];
  {
    int w = 0;
    off[0] = 0;
    for (size_t i = 0; mnemonic[i]; ++i)
      if (mnemonic[i] == ' ') { len[w] = (uint8_t)(i - off[w]); ++w; off[w] = (uint16_t)(i + 1); }
    len[w] = (uint8_t)(strlen(mnemonic) - off[w]);
  }

  // Layout guard: every BIP39 word must fit its card (fails the build).
  {
    FILE* wl = fopen(argc > 2 ? argv[2] : "lib/bip39/english.txt", "r");
    if (!wl) { perror("wordlist"); return 1; }
    char w[32];
    int n = 0, bad = 0;
    while (fscanf(wl, "%31s", w) == 1) {
      ++n;
      if (!ui_word_fits(s, w)) { printf("WORD DOES NOT FIT: %s\n", w); ++bad; }
    }
    fclose(wl);
    if (n != 2048 || bad) { printf("word layout check failed (%d words, %d bad)\n", n, bad); return 1; }
  }

  UiModel m;
  m.radiosOK = true;
  m.battery = 82;
  m.fwVersion = "0.6.0";
  m.fwSha = "a8f18f6c0ffe";

  m.screen = UI_MODE;
  for (int i = 0; i < 3; ++i) {
    m.modeCursor = (uint8_t)i;
    ui_render(s, m);
    char n[32]; snprintf(n, sizeof(n), "01_mode_%d", i + 1); save(s, dir, n);
  }

  m.screen = UI_ROLLS;
  m.mode = MODE_VN;
  m.rollCount = 312; m.progress = 131; m.goal = 256;
  uint16_t faces[6] = {55, 49, 58, 51, 47, 52};
  memcpy(m.faces, faces, sizeof(faces));
  m.recent = "35162441";
  m.status = "Roll accepted. Release the key.";
  ui_render(s, m); save(s, dir, "02_rolls_vn");

  m.rollCount = 0; m.progress = 0; memset(m.faces, 0, sizeof(m.faces)); m.recent = "";
  m.status = "Press 1-6 for each roll.";
  ui_render(s, m); save(s, dir, "02_rolls_empty");

  m.mode = MODE_HYBRID; m.rollCount = 100; m.progress = 100; m.goal = 100; m.ready = true;
  uint16_t f2[6] = {17, 15, 18, 16, 19, 15};
  memcpy(m.faces, f2, sizeof(f2));
  m.recent = "62413552";
  m.status = "100 rolls done. Press ok.";
  m.tone = TONE_OK;
  ui_render(s, m); save(s, dir, "02_rolls_ready");

  m.mode = MODE_RAW; m.ready = false; m.tone = TONE_ERR; m.rollCount = 0; m.progress = 0;
  m.status = "Rejected (11% odds). Roll 100 again.";
  ui_render(s, m); save(s, dir, "02_rolls_rejected");

  m.radiosOK = false; m.tone = TONE_ERR; m.status = "Radios not verified off. Blocked.";
  ui_render(s, m); save(s, dir, "02_rolls_radio_error");
  m.radiosOK = true;

  m.screen = UI_WORKING;
  ui_render(s, m); save(s, dir, "03_working");

  m.screen = UI_RESULT;
  m.mode = MODE_VN;
  m.mnemonic = mnemonic; m.wordOff = off; m.wordLen = len;
  m.fingerprintHex = fingerprint;
  m.address = address;
  m.rollCount = 618; m.ties = 102; m.maxStreak = 4; m.vnBits = 256;
  m.sdMounted = true; m.reportWritten = true;
  for (int p = 0; p < PAGE_COUNT; ++p) {
    m.page = (uint8_t)p;
    m.backupVerified = false;
    ui_render(s, m);
    char n[32]; snprintf(n, sizeof(n), "04_page_%d", p + 1); save(s, dir, n);
  }
  m.page = PAGE_ADDRESS; m.backupVerified = true;
  ui_render(s, m); save(s, dir, "04_page_5_unlocked");
  m.page = PAGE_HEALTH;
  m.warnings = WC_WARN_LONG_STREAK | (WC_WARN_MISSING_FACE0 << 3) | WC_WARN_TIE_RATE;
  ui_render(s, m); save(s, dir, "04_page_7_warnings");
  m.mode = MODE_HYBRID; m.warnings = 0; m.hwSample = "5,2,6,1,3,3,4,6,2,1";
  ui_render(s, m); save(s, dir, "04_page_7_hybrid");
  m.page = PAGE_WORDS_1; m.clearArmed = true;
  ui_render(s, m); save(s, dir, "05_clear_dialog");
  m.clearArmed = false;

  m.screen = UI_QUIZ;
  m.quizStep = 1; m.quizWord = 16; m.quizInput = "hamst";
  m.status = "Correct. Next word.";
  m.tone = TONE_OK;
  ui_render(s, m); save(s, dir, "06_quiz");
  m.quizInput = ""; m.quizStep = 0; m.status = "Wrong. Check your paper, retry."; m.tone = TONE_ERR;
  ui_render(s, m); save(s, dir, "06_quiz_wrong");

  return 0;
}
