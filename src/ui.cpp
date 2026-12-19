// Screen renderer: see ui.h. Layout grid for the 240x135 panel:
//   y   0..19   status rail   (title, offline badge, battery)
//   y  20..118  content       (99 px)
//   y 119..134  key hints     (what the keys do on this screen)
// Text never goes below ~12 px: the panel is 1.14", so 8 px text is <1 mm.
#include "ui.h"

#include <stdio.h>
#include <string.h>

#if defined(ARDUINO)
#include <M5GFX.h>
#else
#include <lgfx/v1/platforms/common.hpp>
#include <lgfx/v1/LGFX_Sprite.hpp>
#endif

#include "wallet_core.h"

namespace {

using Gfx = lgfx::LovyanGFX;
using Font = lgfx::IFont;

constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

// Light palette: high contrast ink on near-white, one violet accent.
constexpr uint16_t BG = rgb(0xF3, 0xF4, 0xF9);
constexpr uint16_t CARD = rgb(0xFF, 0xFF, 0xFF);
constexpr uint16_t INK = rgb(0x17, 0x19, 0x26);
constexpr uint16_t MUTED = rgb(0x5E, 0x63, 0x78);
constexpr uint16_t FAINT = rgb(0x9A, 0x9F, 0xB2);
constexpr uint16_t LINE = rgb(0xD9, 0xDC, 0xE8);
constexpr uint16_t ACCENT = rgb(0x67, 0x3A, 0xE6);
constexpr uint16_t ACCENT_SOFT = rgb(0xEB, 0xE4, 0xFE);
constexpr uint16_t OK = rgb(0x0E, 0x8A, 0x55);
constexpr uint16_t OK_SOFT = rgb(0xDF, 0xF5, 0xEA);
constexpr uint16_t WARN = rgb(0xA8, 0x5F, 0x00);
constexpr uint16_t WARN_SOFT = rgb(0xFF, 0xF1, 0xD6);
constexpr uint16_t ERR = rgb(0xCC, 0x24, 0x31);
constexpr uint16_t ERR_SOFT = rgb(0xFD, 0xE4, 0xE6);
constexpr uint16_t RAIL = INK;

constexpr int RAIL_H = 20;
constexpr int FOOT_Y = 119;
constexpr int PAD = 8;

const Font* const F_TITLE = &fonts::FreeSansBold9pt7b;
const Font* const F_BODY = &fonts::FreeSans9pt7b;
const Font* const F_BOLD = &fonts::FreeSansBold9pt7b;
const Font* const F_BIG = &fonts::FreeSansBold12pt7b;
const Font* const F_HUGE = &fonts::FreeSansBold18pt7b;
const Font* const F_MONO = &fonts::FreeMonoBold9pt7b;
const Font* const F_SMALL = &fonts::Font2;  // crisp 16 px bitmap, ~11 px glyphs

uint16_t toneFg(UiTone t) {
  switch (t) {
    case TONE_OK: return OK;
    case TONE_WARN: return WARN;
    case TONE_ERR: return ERR;
    default: return MUTED;
  }
}
uint16_t toneBg(UiTone t) {
  switch (t) {
    case TONE_OK: return OK_SOFT;
    case TONE_WARN: return WARN_SOFT;
    case TONE_ERR: return ERR_SOFT;
    default: return ACCENT_SOFT;
  }
}

// ---- primitives ----
// Local volatile wipe (ui.cpp must not depend on wallet_core's object code so
// the host preview links without the crypto platform layer).
void wipeWord(char* p, size_t n) {
  volatile char* v = p;
  while (n--) *v++ = 0;
}

void text(Gfx& g, int x, int y, const char* s, const Font* f, uint16_t fg,
          lgfx::textdatum_t datum = lgfx::top_left) {
  g.setFont(f);
  g.setTextDatum(datum);
  g.setTextColor(fg);
  g.drawString(s, x, y);
}

int width(Gfx& g, const char* s, const Font* f) {
  g.setFont(f);
  return g.textWidth(s);
}

// Largest font from the list whose rendering of s fits max_w.
const Font* fit(Gfx& g, const char* s, int max_w, const Font* const* fonts, int n) {
  for (int i = 0; i < n; ++i)
    if (width(g, s, fonts[i]) <= max_w) return fonts[i];
  return fonts[n - 1];
}

// Draw s word-wrapped into a box, at most max_lines lines. Returns lines used.
int wrap(Gfx& g, int x, int y, int w, int line_h, int max_lines, const char* s,
         const Font* f, uint16_t fg) {
  g.setFont(f);
  g.setTextDatum(lgfx::top_left);
  g.setTextColor(fg);
  char line[64];
  int lines = 0;
  const char* p = s;
  while (*p && lines < max_lines) {
    while (*p == ' ') ++p;
    if (!*p) break;  // trailing spaces: nothing left to draw
    size_t best = 0;  // longest prefix that fits, ending at a word boundary
    size_t i = 0;
    while (p[i]) {
      size_t j = i;
      while (p[j] && p[j] != ' ') ++j;
      if (j >= sizeof(line)) break;
      memcpy(line, p, j);
      line[j] = 0;
      if (g.textWidth(line) > w) break;
      best = j;
      i = j;
      if (!p[i]) break;
      ++i;
    }
    if (best == 0) {  // single word wider than the box: hard cut
      best = 1;
      while (p[best] && p[best] != ' ' && best < sizeof(line) - 1) {
        memcpy(line, p, best + 1);
        line[best + 1] = 0;
        if (g.textWidth(line) > w) break;
        ++best;
      }
    }
    memcpy(line, p, best);
    line[best] = 0;
    if (lines == max_lines - 1 && p[best]) {  // last line, more text left
      size_t k = best;
      while (k > 0) {
        snprintf(line + k, sizeof(line) - k, "...");
        if (g.textWidth(line) <= w) break;
        --k;
        line[k] = 0;
      }
    }
    g.drawString(line, x, y + lines * line_h);
    ++lines;
    p += best;
  }
  return lines;
}

void pill(Gfx& g, int x, int y, int w, int h, uint16_t bg) {
  g.fillRoundRect(x, y, w, h, h / 2, bg);
}

// Text badge with padding; returns its width.
int badge(Gfx& g, int x, int y, const char* s, uint16_t fg, uint16_t bg,
          const Font* f = F_SMALL, int h = 15) {
  int w = width(g, s, f) + 10;
  pill(g, x, y, w, h, bg);
  text(g, x + w / 2, y + h / 2 + 1, s, f, fg, lgfx::middle_center);
  return w;
}

// ---- frame: status rail + key hints ----
void battery(Gfx& g, int right, int pct) {
  // icon: 20x10 body + 2x4 nub, fill proportional
  int x = right - 22, y = 5;
  uint16_t c = pct < 0 ? FAINT : CARD;
  g.drawRoundRect(x, y, 20, 10, 2, c);
  g.fillRect(x + 20, y + 3, 2, 4, c);
  if (pct >= 0) {
    if (pct > 100) pct = 100;
    int w = (16 * pct + 99) / 100;
    if (w) g.fillRect(x + 2, y + 2, w, 6, pct <= 15 ? ERR : OK);
    char buf[6];
    snprintf(buf, sizeof(buf), "%d%%", pct);
    text(g, x - 4, 10, buf, F_SMALL, CARD, lgfx::middle_right);
  } else {
    text(g, x - 4, 10, "--", F_SMALL, FAINT, lgfx::middle_right);
  }
}

void rail(Gfx& g, const UiModel& m, const char* title, const char* right = nullptr) {
  g.fillRect(0, 0, UI_W, RAIL_H, RAIL);
  // radio state: the one safety fact that is always visible
  if (m.radiosOK) {
    g.fillCircle(9, 10, 4, OK);
  } else {
    g.fillCircle(9, 10, 4, ERR);
  }
  text(g, 18, 10, m.radiosOK ? title : "RADIO ERROR", F_TITLE,
       m.radiosOK ? CARD : rgb(0xFF, 0x9A, 0xA2), lgfx::middle_left);
  battery(g, UI_W - 4, m.battery);
  if (right) text(g, UI_W - 64, 10, right, F_SMALL, FAINT, lgfx::middle_right);
}

struct Hint { const char* key; const char* what; };

void hints(Gfx& g, const Hint* h, int n, const char* right = nullptr) {
  g.fillRect(0, FOOT_Y, UI_W, UI_H - FOOT_Y, CARD);
  g.drawFastHLine(0, FOOT_Y, UI_W, LINE);
  int x = 5;
  const int cy = FOOT_Y + 8;
  for (int i = 0; i < n; ++i) {
    int kw = width(g, h[i].key, F_SMALL) + 8;
    g.fillRoundRect(x, cy - 6, kw, 13, 3, INK);
    text(g, x + kw / 2, cy + 1, h[i].key, F_SMALL, CARD, lgfx::middle_center);
    x += kw + 3;
    text(g, x, cy + 1, h[i].what, F_SMALL, MUTED, lgfx::middle_left);
    x += width(g, h[i].what, F_SMALL) + 8;
  }
  if (right) text(g, UI_W - 5, cy + 1, right, F_SMALL, FAINT, lgfx::middle_right);
}

// Message strip just above the hints.
void statusStrip(Gfx& g, int y, const char* s, UiTone t) {
  if (!s || !*s) return;
  g.fillRoundRect(PAD - 2, y, UI_W - 2 * (PAD - 2), 18, 5, toneBg(t));
  g.setClipRect(PAD + 2, y, UI_W - 2 * (PAD + 2), 18);
  text(g, PAD + 4, y + 10, s, F_SMALL, toneFg(t), lgfx::middle_left);
  g.clearClipRect();
}

// ---- screens ----
void drawMode(Gfx& g, const UiModel& m) {
  char id[24];
  snprintf(id, sizeof(id), "v%s", m.fwVersion);
  rail(g, m, "New wallet", id);
  struct Opt { const char* name; const char* tag; UiTone tone; const char* desc; };
  static const Opt opts[3] = {
      {"Von Neumann", "best", TONE_OK,
       "About 615 rolls. Cancels the bias of an uneven die."},
      {"Fair dice", "bias kept", TONE_WARN,
       "Exactly 100 rolls. Only for precision casino dice."},
      {"Dice + chip RNG", "fast", TONE_INFO,
       "100 rolls mixed with the ESP32-S3 hardware RNG."},
  };
  const int rowH = 20, top = 23;
  for (int i = 0; i < 3; ++i) {
    int y = top + i * (rowH + 2);
    bool sel = i == m.modeCursor;
    g.fillRoundRect(PAD - 2, y, UI_W - 2 * (PAD - 2), rowH, 6, sel ? ACCENT : CARD);
    if (!sel) g.drawRoundRect(PAD - 2, y, UI_W - 2 * (PAD - 2), rowH, 6, LINE);
    char num[2] = {(char)('1' + i), 0};
    text(g, PAD + 5, y + rowH / 2 + 1, num, F_BOLD, sel ? ACCENT_SOFT : FAINT, lgfx::middle_left);
    text(g, PAD + 21, y + rowH / 2 + 1, opts[i].name, F_BOLD, sel ? CARD : INK, lgfx::middle_left);
    if (sel) {
      int bw = width(g, opts[i].tag, F_SMALL) + 10;
      badge(g, UI_W - PAD - 2 - bw, y + 3, opts[i].tag, toneFg(opts[i].tone), toneBg(opts[i].tone), F_SMALL, 14);
    }
  }
  const Opt& o = opts[m.modeCursor < 3 ? m.modeCursor : 0];
  wrap(g, PAD, 89, UI_W - 2 * PAD, 14, 2, o.desc, F_SMALL, INK);
  static const Hint h[] = {{";.", "move"}, {"ok", "select"}};
  hints(g, h, 2, m.fwSha);
}

void drawRolls(Gfx& g, const UiModel& m) {
  static const char* titles[3] = {"Roll the die", "Roll fair dice", "Roll + chip RNG"};
  rail(g, m, titles[m.mode < 3 ? m.mode : 0]);

  // big count, left
  char n[8];
  snprintf(n, sizeof(n), "%u", m.rollCount);
  text(g, PAD, 26, n, F_HUGE, m.ready ? OK : INK);
  int nw = width(g, n, F_HUGE);
  text(g, PAD + nw + 5, 44, m.rollCount == 1 ? "roll" : "rolls", F_BODY, MUTED);

  // face histogram, right: 6 bars, height relative to the busiest face
  const int hx = 148, hy = 26, bh = 24, bw = 11, gap = 4;
  uint16_t mx = 1;
  for (int i = 0; i < 6; ++i) if (m.faces[i] > mx) mx = m.faces[i];
  for (int i = 0; i < 6; ++i) {
    int x = hx + i * (bw + gap);
    g.fillRoundRect(x, hy, bw, bh, 3, ACCENT_SOFT);
    int h = m.faces[i] ? 2 + (int)((bh - 2) * (uint32_t)m.faces[i] / mx) : 0;
    if (h) g.fillRoundRect(x, hy + bh - h, bw, h, 3, m.faces[i] ? ACCENT : LINE);
    char f[2] = {(char)('1' + i), 0};
    text(g, x + bw / 2, hy + bh + 3, f, F_SMALL, m.faces[i] ? MUTED : ERR, lgfx::top_center);
  }

  // progress toward the entropy goal
  const int py = 66;
  int pw = UI_W - 2 * PAD;
  g.fillRoundRect(PAD, py, pw, 6, 3, LINE);
  uint32_t p = m.progress > m.goal ? m.goal : m.progress;
  int fw = m.goal ? (int)((pw * p) / m.goal) : 0;
  if (fw > 0) g.fillRoundRect(PAD, py, fw < 6 ? 6 : fw, 6, 3, m.ready ? OK : ACCENT);
  char prog[40];
  if (m.mode == MODE_VN)
    snprintf(prog, sizeof(prog), "%u / %u bits", m.progress > m.goal ? m.goal : m.progress, m.goal);
  else
    snprintf(prog, sizeof(prog), "%u / %u rolls", m.progress, m.goal);
  text(g, PAD, 75, prog, F_SMALL, MUTED);
  // recent rolls, newest at the right, in the mono font so digits line up
  if (m.recent && *m.recent) {
    text(g, UI_W - PAD, 74, m.recent, F_MONO, INK, lgfx::top_right);
  }

  statusStrip(g, 96, m.status, m.tone);

  if (m.locked) {
    static const Hint h[] = {{"esc", "wallet"}, {"del", "erase all"}};
    hints(g, h, 2);
  } else if (m.ready) {
    static const Hint h[] = {{"ok", "create wallet"}, {"del", "undo"}};
    hints(g, h, 2);
  } else {
    static const Hint h[] = {{"1-6", "roll"}, {"del", "undo"}, {"ok", "create"}};
    hints(g, h, 3);
  }
}

void drawWorking(Gfx& g, const UiModel& m) {
  rail(g, m, "Creating wallet");
  text(g, UI_W / 2, 44, "Deriving keys...", F_BIG, INK, lgfx::middle_center);
  text(g, UI_W / 2, 70, "BIP39 > PBKDF2 > SLIP-0010", F_SMALL, MUTED, lgfx::middle_center);
  text(g, UI_W / 2, 86, "Keep the device offline.", F_SMALL, MUTED, lgfx::middle_center);
  g.fillRect(0, FOOT_Y, UI_W, UI_H - FOOT_Y, CARD);
  g.drawFastHLine(0, FOOT_Y, UI_W, LINE);
}

void pageDots(Gfx& g, uint8_t page) {
  // right-aligned in the hint bar
  const int r = 2, step = 8;
  int x = UI_W - 6 - (PAGE_COUNT - 1) * step;
  for (int i = 0; i < PAGE_COUNT; ++i) {
    if (i == page) g.fillCircle(x + i * step, FOOT_Y + 8, r + 1, ACCENT);
    else g.fillCircle(x + i * step, FOOT_Y + 8, r, LINE);
  }
}

constexpr int WORD_COL_W = 117;
constexpr int WORD_X = 20;  // word starts here inside its card

void drawWords(Gfx& g, const UiModel& m) {
  uint8_t base = (uint8_t)((m.page - PAGE_WORDS_1) * WORDS_PER_PAGE);
  char title[32];
  snprintf(title, sizeof(title), "Words %u-%u of 24", base + 1, base + WORDS_PER_PAGE);
  rail(g, m, title);
  // 2 columns x 3 rows, column-major so reading order is 1,2,3 | 4,5,6.
  // One font for every word: the widest BIP39 word ("mushroom") is 93 px in
  // FreeSansBold9pt; ui_word_fits() checks all 2048 words in CI.
  const int colW = WORD_COL_W, rowH = 32, top = 22, x0 = 3;
  for (int k = 0; k < WORDS_PER_PAGE; ++k) {
    int i = base + k;
    if (i >= 24 || !m.wordOff || !m.wordLen) break;
    int col = k / 3, row = k % 3;
    int x = x0 + col * colW, y = top + row * rowH;
    g.fillRoundRect(x, y + 1, colW - 2, rowH - 3, 6, CARD);
    char num[4];
    snprintf(num, sizeof(num), "%d", i + 1);
    text(g, x + 16, y + rowH / 2, num, F_SMALL, FAINT, lgfx::middle_right);
    char w[12];
    uint8_t len = m.wordLen[i] < sizeof(w) - 1 ? m.wordLen[i] : (uint8_t)(sizeof(w) - 1);
    memcpy(w, m.mnemonic + m.wordOff[i], len);
    w[len] = 0;
    text(g, x + WORD_X, y + rowH / 2 + 1, w, F_BOLD, INK, lgfx::middle_left);
    wipeWord(w, sizeof(w));  // volatile wipe: not optimized away
  }
  if (m.backupVerified) {
    static const Hint h[] = {{";/", "pages"}, {"del", "erase"}};
    hints(g, h, 2);
  } else {
    static const Hint h[] = {{"/", "next"}, {"ok", "check backup"}};
    hints(g, h, 2);
  }
  pageDots(g, m.page);
}

void drawAddress(Gfx& g, const UiModel& m) {
  rail(g, m, "Solana address");
  if (!m.backupVerified) {
    // lock glyph
    const int cx = 38, cy = 64;
    g.drawRoundRect(cx - 10, cy - 22, 20, 24, 9, MUTED);
    g.drawRoundRect(cx - 9, cy - 21, 18, 22, 8, MUTED);
    g.fillRoundRect(cx - 16, cy - 8, 32, 26, 4, MUTED);
    g.fillCircle(cx, cy + 3, 3, BG);
    text(g, 72, 34, "Locked", F_BIG, INK);
    wrap(g, 72, 62, UI_W - 72 - PAD, 15, 3,
         "Check your written words first, then the address unlocks.", F_SMALL, MUTED);
    static const Hint h[] = {{"ok", "check backup"}, {";/", "pages"}};
    hints(g, h, 2);
    pageDots(g, m.page);
    return;
  }
  // QR on the left: version 3 (29 modules) at 3 px per module
  g.fillRect(4, 22, 95, 95, CARD);
  g.qrcode(m.address, 5, 23, 93, 3);
  // address on the right, 4 lines x 11 chars
  const int ax = 106;
  for (int l = 0; l < 4; ++l) {
    char line[12];
    size_t off = (size_t)l * 11;
    size_t alen = strlen(m.address);
    if (off >= alen) break;
    snprintf(line, sizeof(line), "%.11s", m.address + off);
    text(g, ax, 25 + l * 18, line, F_MONO, INK);
  }
  text(g, ax, 100, "m/44'/501'/0'/0'", F_SMALL, MUTED);
  static const Hint h[] = {{";/", "pages"}, {"del", "erase"}};
  hints(g, h, 2);
  pageDots(g, m.page);
}

void drawFingerprint(Gfx& g, const UiModel& m) {
  rail(g, m, "Audit fingerprint");
  // 4 lines of 16 hex digits, grouped by 4
  for (int l = 0; l < 4; ++l) {
    char line[24];
    const char* h = m.fingerprintHex + l * 16;
    if (strlen(m.fingerprintHex) < 64) { line[0] = 0; }
    else snprintf(line, sizeof(line), "%.4s %.4s %.4s %.4s", h, h + 4, h + 8, h + 12);
    char ln[3] = {(char)('1' + l), 0, 0};
    text(g, PAD, 30 + l * 20, ln, F_SMALL, FAINT, lgfx::middle_left);
    text(g, PAD + 14, 30 + l * 20, line, F_MONO, INK, lgfx::middle_left);
  }
  text(g, PAD, 104, "SHA256 of the entropy. Not secret.", F_SMALL, MUTED, lgfx::middle_left);
  static const Hint h[] = {{";/", "pages"}, {"del", "erase"}};
  hints(g, h, 2);
  pageDots(g, m.page);
}

void drawHealth(Gfx& g, const UiModel& m) {
  rail(g, m, "Entropy check");
  bool any = m.warnings != 0;
  int x = PAD;
  x += badge(g, x, 24, any ? "warnings" : "no anomaly", any ? WARN : OK, any ? WARN_SOFT : OK_SOFT) + 4;
  badge(g, x, 24, m.sdMounted ? (m.reportWritten ? "SD saved" : "SD error") : "no SD",
        m.sdMounted && m.reportWritten ? OK : MUTED, m.sdMounted && m.reportWritten ? OK_SOFT : LINE);

  static const char* modes[3] = {"Von Neumann", "Fair dice", "Dice + chip RNG"};
  char buf[96];
  int y = 44;
  snprintf(buf, sizeof(buf), "%s, %u rolls", modes[m.mode < 3 ? m.mode : 0], m.rollCount);
  text(g, PAD, y, buf, F_SMALL, INK); y += 15;
  if (m.mode == MODE_HYBRID)
    snprintf(buf, sizeof(buf), "RNG sample %s", m.hwSample && *m.hwSample ? m.hwSample : "n/a");
  else
    snprintf(buf, sizeof(buf), "%u ties, longest streak %u", m.ties, m.maxStreak);
  text(g, PAD, y, buf, F_SMALL, INK); y += 15;
  // warning list
  char w[96] = "";
  size_t wl = 0;
  auto add = [&](const char* s) {
    int r = snprintf(w + wl, sizeof(w) - wl, "%s%s", wl ? ", " : "", s);
    if (r > 0 && wl + (size_t)r < sizeof(w)) wl += (size_t)r;
  };
  if (m.warnings & WC_WARN_LOW_COUNT) add("few rolls");
  if (m.warnings & WC_WARN_LONG_STREAK) add("long streak");
  if (m.warnings & WC_WARN_TIE_RATE) add("odd tie rate");
  char miss[16] = "";
  size_t ml = 0;
  for (int f = 0; f < 6; ++f)
    if (m.warnings & (WC_WARN_MISSING_FACE0 << f)) miss[ml++] = (char)('1' + f);
  if (ml) { char s[24]; snprintf(s, sizeof(s), "face %s never seen", miss); add(s); }
  if (m.mode == MODE_RAW) add("fair-dice mode keeps bias");
  if (wl) {
    wrap(g, PAD, y, UI_W - 2 * PAD, 14, 2, w, F_SMALL, WARN);
  } else {
    text(g, PAD, y, m.mode == MODE_HYBRID ? "Dice fairness is not required." : "Simple checks passed.", F_SMALL, OK);
    text(g, PAD, y + 14, "They catch mistakes, not bad luck.", F_SMALL, MUTED);
  }
  static const Hint h[] = {{";/", "pages"}, {"del", "erase"}};
  hints(g, h, 2);
  pageDots(g, m.page);
}

void drawQuiz(Gfx& g, const UiModel& m) {
  rail(g, m, "Check backup");
  char ask[24];
  snprintf(ask, sizeof(ask), "Word #%u", m.quizWord + 1);
  text(g, PAD, 26, ask, F_BIG, INK);
  // progress: 4 steps
  for (int i = 0; i < 4; ++i) {
    int x = UI_W - PAD - 4 * 16 + i * 16 + 6;
    if (i < m.quizStep) g.fillCircle(x, 36, 5, OK);
    else if (i == m.quizStep) { g.fillCircle(x, 36, 5, ACCENT); }
    else g.drawCircle(x, 36, 5, FAINT);
  }
  // input field
  const int fy = 54, fh = 34;
  g.fillRoundRect(PAD - 2, fy, UI_W - 2 * (PAD - 2), fh, 7, CARD);
  g.drawRoundRect(PAD - 2, fy, UI_W - 2 * (PAD - 2), fh, 7, ACCENT);
  g.drawRoundRect(PAD - 1, fy + 1, UI_W - 2 * (PAD - 1), fh - 2, 6, ACCENT);
  const char* in = m.quizInput ? m.quizInput : "";
  int tx = PAD + 8;
  if (*in) {
    text(g, tx, fy + fh / 2 + 1, in, F_BIG, INK, lgfx::middle_left);
    tx += width(g, in, F_BIG) + 2;
  } else {
    text(g, tx, fy + fh / 2 + 1, "type the word", F_BODY, FAINT, lgfx::middle_left);
  }
  g.fillRect(*in ? tx : PAD + 5, fy + 8, 2, fh - 16, ACCENT);
  statusStrip(g, 96, m.status, m.tone);
  static const Hint h[] = {{"ok", "check"}, {"del", "erase"}, {"esc", "back"}};
  hints(g, h, 3);
}

void drawClearDialog(Gfx& g) {
  // dim the page behind, then a centered card
  for (int y = RAIL_H; y < UI_H; y += 2) g.drawFastHLine(0, y, UI_W, LINE);
  const int x = 18, y = 30, w = UI_W - 36, h = 82;
  g.fillRoundRect(x + 2, y + 3, w, h, 9, FAINT);
  g.fillRoundRect(x, y, w, h, 9, CARD);
  g.drawRoundRect(x, y, w, h, 9, ERR);
  text(g, x + w / 2, y + 16, "Erase this wallet?", F_BOLD, ERR, lgfx::middle_center);
  text(g, x + w / 2, y + 36, "Words, address and SD report", F_SMALL, INK, lgfx::middle_center);
  text(g, x + w / 2, y + 49, "are wiped from this device.", F_SMALL, INK, lgfx::middle_center);
  int bx = x + 22;
  bx += badge(g, bx, y + 61, "Y  erase", CARD, ERR, F_BOLD, 17) + 14;
  badge(g, bx, y + 61, "N  keep", INK, LINE, F_BOLD, 17);
}

void drawResult(Gfx& g, const UiModel& m) {
  switch (m.page) {
    case PAGE_ADDRESS: drawAddress(g, m); break;
    case PAGE_FINGERPRINT: drawFingerprint(g, m); break;
    case PAGE_HEALTH: drawHealth(g, m); break;
    default: drawWords(g, m); break;
  }
  if (m.clearArmed) drawClearDialog(g);
}

}  // namespace

bool ui_word_fits(lgfx::LovyanGFX& g, const char* word) {
  return WORD_X + width(g, word, F_BOLD) <= WORD_COL_W - 4;
}

void ui_render(lgfx::LovyanGFX& g, const UiModel& m) {
  g.fillScreen(BG);
  g.setTextSize(1);
  g.setTextWrap(false);
  switch (m.screen) {
    case UI_MODE: drawMode(g, m); break;
    case UI_ROLLS:
      drawRolls(g, m);
      if (m.clearArmed) drawClearDialog(g);
      break;
    case UI_WORKING: drawWorking(g, m); break;
    case UI_RESULT: drawResult(g, m); break;
    case UI_QUIZ: drawQuiz(g, m); break;
  }
}
