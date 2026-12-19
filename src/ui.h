// Screen renderer for the 240x135 Cardputer display.
//
// Pure view: everything on screen is derived from a UiModel snapshot, drawn
// into an off-screen sprite, then pushed to the panel in one go (no flicker,
// no partially drawn screens). The same file compiles on the host
// (tools/ui_preview) so every screen can be rendered to PNG and reviewed
// without hardware.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace lgfx { inline namespace v1 { class LovyanGFX; } }

constexpr int UI_W = 240;
constexpr int UI_H = 135;

enum UiScreen : uint8_t {
  UI_MODE,     // boot: choose entropy mode
  UI_ROLLS,    // dice entry
  UI_WORKING,  // key derivation in progress
  UI_RESULT,   // wallet pages
  UI_QUIZ,     // backup check
};

enum UiTone : uint8_t { TONE_INFO, TONE_OK, TONE_WARN, TONE_ERR };

// Result pages, in the order the user should walk through them.
enum UiPage : uint8_t {
  PAGE_WORDS_1 = 0,  // words 1-6
  PAGE_WORDS_2,      // 7-12
  PAGE_WORDS_3,      // 13-18
  PAGE_WORDS_4,      // 19-24
  PAGE_ADDRESS,
  PAGE_FINGERPRINT,
  PAGE_HEALTH,
  PAGE_COUNT
};
constexpr uint8_t WORDS_PER_PAGE = 6;

enum UiMode : uint8_t { MODE_VN = 0, MODE_RAW = 1, MODE_HYBRID = 2 };

struct UiModel {
  UiScreen screen = UI_MODE;

  // status rail
  bool radiosOK = false;
  int battery = -1;  // percent, <0 = unknown

  // build identity
  const char* fwVersion = "";
  const char* fwSha = "";

  // mode select / active mode
  uint8_t modeCursor = 0;
  UiMode mode = MODE_VN;

  // dice entry
  uint16_t rollCount = 0;
  uint16_t progress = 0;  // VN bits (VN) or entries (raw/hybrid)
  uint16_t goal = 256;
  uint16_t faces[6] = {0, 0, 0, 0, 0, 0};
  const char* recent = "";  // last rolls, oldest first
  bool ready = false;
  bool locked = false;      // a wallet exists: rolls/generation locked

  // one-line message; tone picks the color
  const char* status = "";
  UiTone tone = TONE_INFO;

  // result pages
  uint8_t page = PAGE_WORDS_1;
  bool backupVerified = false;
  bool clearArmed = false;
  const char* fingerprintHex = "";  // 64 hex chars
  const char* mnemonic = "";
  const uint16_t* wordOff = nullptr;
  const uint8_t* wordLen = nullptr;
  const char* address = "";

  // health page
  uint32_t warnings = 0;  // WC_WARN_* bits
  uint16_t ties = 0, maxStreak = 0, vnBits = 0;
  bool sdMounted = false, reportWritten = false;
  const char* hwSample = "";  // hybrid only, display-only

  // backup check
  uint8_t quizStep = 0;  // 0..3
  uint8_t quizWord = 0;  // 0-based word index being asked
  const char* quizInput = "";
};

// Layout guard for host checks: true if word fits its recovery-word card.
bool ui_word_fits(lgfx::LovyanGFX& g, const char* word);

// Draws the full screen for m into g (an off-screen UI_W x UI_H sprite, or
// the panel itself if the sprite could not be allocated).
void ui_render(lgfx::LovyanGFX& g, const UiModel& m);
