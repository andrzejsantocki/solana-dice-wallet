// Dice Wallet firmware for M5Stack Cardputer / Cardputer ADV.
//
// Physical d6 rolls -> 256-bit entropy -> BIP39 (24 words, empty passphrase)
// -> SLIP-0010 m/44'/501'/0'/0' -> Solana address. All crypto lives in
// lib/wallet_core (host-tested); all drawing lives in src/ui.cpp (host-
// previewable). This file is the state machine between them.
//
// No Arduino String anywhere: secrets and UI text use fixed buffers only.
#include <M5Cardputer.h>
#include <SPI.h>
#include <SD.h>
#include <WiFi.h>
#include <esp_bt.h>
#include <esp_wifi.h>

#include "ui.h"
#include "wallet_core.h"

#define SD_SPI_SCK_PIN 40
#define SD_SPI_MISO_PIN 39
#define SD_SPI_MOSI_PIN 14
#define SD_SPI_CS_PIN 12
#define HID_UP 0x52
#define HID_DOWN 0x51
#define HID_RIGHT 0x4F
#define HID_LEFT 0x50

#ifndef FW_GIT_SHA
#define FW_GIT_SHA "unknown"
#endif

namespace {

constexpr char FW_VERSION[] = "0.6.0";
constexpr size_t MAX_ROLLS = 1024;
constexpr size_t RAW_ROLLS = 100;
constexpr uint32_t BATTERY_REFRESH_MS = 30000;
constexpr char REPORT_DIR[] = "/dice_wallet";
constexpr char REPORT_PATH[] = "/dice_wallet/report.txt";

// ---------------- secret state (fixed buffers, wiped on clear-all) ----------------
char rolls[MAX_ROLLS];
size_t rollCount = 0;
char mnemonic[WC_MNEMONIC_MAX_LEN];
uint16_t wordOff[24];  // word boundaries reveal word lengths: wiped too
uint8_t wordLen[24];
char quizBuf[12];
size_t quizLen = 0;
uint8_t quizPos[4];

// ---------------- public wallet state ----------------
char address[WC_ADDRESS_MAX_LEN];
char fingerprintHex[65];
char hwSample[24];  // hybrid: 10 display-only RNG values, never written to SD
bool walletReady = false;
bool backupVerified = false;

// ---------------- UI state ----------------
M5Canvas canvas(&M5Cardputer.Display);
bool canvasOK = false;
UiModel ui;
UiScreen screen = UI_MODE;
UiMode mode = MODE_VN;
uint8_t modeCursor = 0;
uint8_t page = PAGE_WORDS_1;
uint8_t quizStep = 0;
bool clearArmed = false;
bool radiosOK = false;
bool sdOK = false;
bool reportOK = false;
const char* status = "";
UiTone tone = TONE_INFO;
char statusBuf[48];
char recentBuf[9];
WcRollStats stats;
int batteryPct = -1;
uint32_t batteryMs = 0;

// key handling
bool waitingRelease = false;                       // one action per press
uint32_t typeMask[WC_ASCII_BUCKETS] = {0, 0, 0, 0};  // quiz per-key edges
bool prevEnterK = false, prevDelK = false;
bool quizAwaitRelease = false;

void wipe(volatile void* p, size_t n) {
  volatile uint8_t* v = (volatile uint8_t*)p;
  while (n--) *v++ = 0;
}

void setStatus(const char* s, UiTone t = TONE_INFO) {
  status = s;
  tone = t;
}

void setStatusf(UiTone t, const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(statusBuf, sizeof(statusBuf), fmt, ap);
  va_end(ap);
  status = statusBuf;
  tone = t;
}

uint16_t goal() { return mode == MODE_VN ? 256 : (uint16_t)RAW_ROLLS; }
uint16_t progress() { return mode == MODE_VN ? stats.vnBits : (uint16_t)rollCount; }
bool entropyReady() {
  return mode == MODE_VN ? stats.vnBits >= 256 : rollCount == RAW_ROLLS;
}

void refreshStats() { wc_roll_stats(rolls, rollCount, &stats); }

uint32_t warnings() { return wc_roll_warnings(&stats, rollCount, mode == MODE_VN); }

void refreshBattery(bool force) {
  uint32_t now = millis();
  if (!force && batteryMs && now - batteryMs < BATTERY_REFRESH_MS) return;
  batteryMs = now ? now : 1;
  batteryPct = M5.Power.getBatteryLevel();
}

// ---------------- render ----------------
void render() {
  refreshBattery(false);
  ui.screen = screen;
  ui.radiosOK = radiosOK;
  ui.battery = batteryPct;
  ui.fwVersion = FW_VERSION;
  ui.fwSha = FW_GIT_SHA;
  ui.modeCursor = modeCursor;
  ui.mode = mode;
  ui.rollCount = (uint16_t)rollCount;
  ui.progress = progress();
  ui.goal = goal();
  memcpy(ui.faces, stats.faces, sizeof(ui.faces));
  size_t n = rollCount < 8 ? rollCount : 8;
  memcpy(recentBuf, rolls + rollCount - n, n);
  recentBuf[n] = 0;
  ui.recent = recentBuf;
  ui.ready = entropyReady() && !walletReady;
  ui.locked = walletReady;
  ui.status = status;
  ui.tone = tone;
  ui.page = page;
  ui.backupVerified = backupVerified;
  ui.clearArmed = clearArmed;
  ui.fingerprintHex = fingerprintHex;
  ui.mnemonic = mnemonic;
  ui.wordOff = wordOff;
  ui.wordLen = wordLen;
  ui.address = address;
  ui.warnings = warnings();
  ui.ties = stats.ties;
  ui.maxStreak = stats.maxStreak;
  ui.vnBits = stats.vnBits;
  ui.sdMounted = sdOK;
  ui.reportWritten = reportOK;
  ui.hwSample = hwSample;
  ui.quizStep = quizStep;
  ui.quizWord = quizPos[quizStep < 4 ? quizStep : 0];
  ui.quizInput = quizBuf;
  if (canvasOK) {
    ui_render(canvas, ui);
    canvas.pushSprite(0, 0);
  } else {
    M5Cardputer.Display.startWrite();
    ui_render(M5Cardputer.Display, ui);
    M5Cardputer.Display.endWrite();
  }
}

// ---------------- radios ----------------
bool verifyRadios() {
  bool wifiOff = WiFi.getMode() == WIFI_OFF;
  bool btOff = esp_bt_controller_get_status() != ESP_BT_CONTROLLER_STATUS_ENABLED;
  return wifiOff && btOff;
}

bool disableRadios() {
  // Wrapper false can mean "already off". Accept ESP-IDF's expected
  // stopped/not-initialized states, then verify controller state independently.
  WiFi.disconnect(true, true);
  bool wifiModeOK = WiFi.mode(WIFI_OFF);
  esp_err_t wifiStop = esp_wifi_stop();
  bool wifiStopOK = wifiStop == ESP_OK || wifiStop == ESP_ERR_WIFI_NOT_INIT ||
                    wifiStop == ESP_ERR_WIFI_NOT_STARTED;
  btStop();
  esp_err_t btDisable = esp_bt_controller_disable();
  bool btDisableOK = btDisable == ESP_OK || btDisable == ESP_ERR_INVALID_STATE;
  return wifiModeOK && wifiStopOK && btDisableOK && verifyRadios();
}

// ---------------- SD report (public metadata only) ----------------
void writeReport(const char* event) {
  reportOK = false;
  if (!sdOK) return;
  SD.mkdir(REPORT_DIR);
  File f = SD.open(REPORT_PATH, FILE_APPEND);
  if (!f) return;
  static const char* modeNames[3] = {"von_neumann", "raw_dice", "hybrid"};
  uint32_t w = warnings();
  f.printf("\n--- dice wallet report: %s ---\n", event);
  f.printf("firmware_version=%s\nfirmware_git_sha=%s\n", FW_VERSION, FW_GIT_SHA);
  f.printf("entropy_mode=%s\nrolls=%u\n", modeNames[mode], (unsigned)rollCount);
  if (mode == MODE_VN) {
    f.printf("vn_bits=%u\nties=%u\nused_vn_bits=256\n", stats.vnBits, stats.ties);
  } else if (mode == MODE_RAW) {
    f.printf("raw_dice_conversion=exact_uniform_rejection (X >= 5*2^256 rejected)\n");
    f.printf("raw_dice_contract=FAIR INDEPENDENT D6 ONLY - bias not corrected\n");
  } else {
    f.printf("hybrid_dice_conditioner=sha256\nhybrid_hwrng=esp32s3_sar_rng\n");
    f.printf("hybrid_hwrng_sample_bytes=512\nhybrid_combiner=xor\nhybrid_domain_version=1\n");
  }
  f.printf("max_streak=%u\nfaces=%u,%u,%u,%u,%u,%u\n", stats.maxStreak, stats.faces[0],
           stats.faces[1], stats.faces[2], stats.faces[3], stats.faces[4], stats.faces[5]);
  f.printf("sanity_warnings=0x%04x%s%s%s\n", (unsigned)w,
           (w & WC_WARN_LOW_COUNT) ? " low_count" : "",
           (w & WC_WARN_LONG_STREAK) ? " long_streak" : "",
           (w & WC_WARN_TIE_RATE) ? " tie_rate" : "");
  f.printf("audit_fingerprint_sha256=%s\n", fingerprintHex);
  // the address is shown/written only after the backup check passes
  f.printf("address=%s\n", backupVerified ? address : "n/a (backup not verified)");
  f.printf("backup_verified=%s\n", backupVerified ? "yes" : "no");
  f.printf("bip39_passphrase=empty (not supported by firmware)\n");
  f.printf("saved_secrets=none (no rolls, entropy, mnemonic, seed, key, rng samples)\n");
  f.flush();
  reportOK = !f.getWriteError();
  f.close();
}

// ---------------- wallet build ----------------
void parseMnemonicWords() {
  uint16_t w = 0;
  wordOff[0] = 0;
  for (size_t i = 0; mnemonic[i] && w < 24; ++i) {
    if (mnemonic[i] == ' ') {
      wordLen[w] = (uint8_t)(i - wordOff[w]);
      w++;
      if (w < 24) wordOff[w] = (uint16_t)(i + 1);
    }
  }
  if (w < 24) wordLen[w] = (uint8_t)(strlen(mnemonic) - wordOff[w]);
}

bool radioGate() {
  // Fail closed: the boot-time shutdown must have succeeded AND the live
  // state must still read off. The status rail shows the same verdict.
  if (radiosOK && verifyRadios()) return true;
  radiosOK = false;
  setStatus("Radios not verified off. Blocked.", TONE_ERR);
  return false;
}

void buildWallet() {
  // Never re-generate over an existing wallet: in hybrid mode that would draw
  // fresh HWRNG output and silently replace the words already written down.
  if (!wc_generate_allowed(walletReady)) {
    setStatus("Wallet exists. Erase it first (del).", TONE_WARN);
    return;
  }
  if (!radioGate()) return;
  refreshStats();
  if (!entropyReady()) {
    if (mode == MODE_VN)
      setStatusf(TONE_WARN, "Need %u more bits. Keep rolling.", 256 - stats.vnBits);
    else
      setStatusf(TONE_WARN, "Need %u more rolls.", (unsigned)(RAW_ROLLS - rollCount));
    return;
  }

  uint8_t bytes[32];
  switch (mode) {
    case MODE_VN:
      if (wc_vn_extract(rolls, rollCount, bytes) < 256) {
        wipe(bytes, sizeof(bytes));
        setStatus("Need 256 bits.", TONE_WARN);
        return;
      }
      break;
    case MODE_RAW: {
      size_t r = wc_raw_extract(rolls, rollCount, bytes);
      if (r != 256) {
        wipe(bytes, sizeof(bytes));
        if (r == WC_RAW_REJECTED) {
          // The rejection step is only uniform if all 100 rolls are redone:
          // discard the whole batch rather than letting the user patch it.
          wipe(rolls, sizeof(rolls));
          rollCount = 0;
          refreshStats();
          setStatus("Rejected (11% odds). Roll 100 again.", TONE_ERR);
        } else {
          setStatus("Need exactly 100 rolls.", TONE_WARN);
        }
        return;
      }
      break;
    }
    case MODE_HYBRID: {
      uint8_t diceD[32], hwD[32];
      if (!wc_hybrid_dice_digest(rolls, rollCount, diceD)) {
        wipe(diceD, sizeof(diceD));
        setStatus("Dice transcript invalid.", TONE_ERR);
        return;
      }
      // HWRNG is sampled at the last moment, inside the radio-verified window.
      bool radiosStillOff = radioGate();
      if (!radiosStillOff || !wc_platform_hwrng_digest(hwD, hwSample)) {
        wipe(diceD, sizeof(diceD));
        wipe(hwD, sizeof(hwD));
        wipe(hwSample, sizeof(hwSample));
        if (radiosStillOff) setStatus("Hardware RNG failed check. Blocked.", TONE_ERR);
        return;
      }
      wc_hybrid_combine(hwD, diceD, bytes);
      wipe(hwD, sizeof(hwD));
      wipe(diceD, sizeof(diceD));
      break;
    }
  }

  screen = UI_WORKING;
  render();

  // audit fingerprint = SHA256("DiceWallet audit v1" || entropy)
  uint8_t pre[19 + 32];
  memcpy(pre, "DiceWallet audit v1", 19);
  memcpy(pre + 19, bytes, 32);
  uint8_t hash[32];
  wc_sha256(pre, sizeof(pre), hash);
  wipe(pre, sizeof(pre));
  static const char hx[] = "0123456789abcdef";
  for (int i = 0; i < 32; ++i) {
    fingerprintHex[i * 2] = hx[hash[i] >> 4];
    fingerprintHex[i * 2 + 1] = hx[hash[i] & 15];
  }
  fingerprintHex[64] = 0;
  wc_quiz_positions(hash, quizPos);
  wipe(hash, sizeof(hash));

  wc_mnemonic_from_entropy(bytes, mnemonic);
  wipe(bytes, sizeof(bytes));
  parseMnemonicWords();
  uint8_t seed[64];
  // Fixed empty BIP39 passphrase: the 24 words alone restore the wallet.
  if (!wc_seed_from_mnemonic(mnemonic, "", seed)) {
    wipe(seed, sizeof(seed));
    wipe(mnemonic, sizeof(mnemonic));
    wipe(wordOff, sizeof(wordOff));
    wipe(wordLen, sizeof(wordLen));
    wipe(fingerprintHex, sizeof(fingerprintHex));
    wipe(quizPos, sizeof(quizPos));
    screen = UI_ROLLS;
    setStatus("Seed derivation failed. Blocked.", TONE_ERR);
    return;
  }
  wc_solana_address(seed, address);
  wipe(seed, sizeof(seed));

  walletReady = true;
  backupVerified = false;
  quizStep = 0;
  quizLen = 0;
  wipe(quizBuf, sizeof(quizBuf));
  page = PAGE_WORDS_1;
  screen = UI_RESULT;
  writeReport("wallet created");
  setStatus("");
}

void clearEverything() {
  // The report holds correlatable metadata (fingerprint, address): remove it.
  // SD wear-leveling means this is not forensic erasure.
  bool reportDeleted = true;
  if (sdOK && SD.exists(REPORT_PATH)) {
    reportDeleted = SD.remove(REPORT_PATH) && !SD.exists(REPORT_PATH);
  }
  wipe(rolls, sizeof(rolls));
  rollCount = 0;
  wipe(mnemonic, sizeof(mnemonic));
  wipe(wordOff, sizeof(wordOff));
  wipe(wordLen, sizeof(wordLen));
  wipe(quizBuf, sizeof(quizBuf));
  quizLen = 0;
  wipe(quizPos, sizeof(quizPos));
  wipe(address, sizeof(address));
  wipe(fingerprintHex, sizeof(fingerprintHex));
  wipe(hwSample, sizeof(hwSample));
  wipe(recentBuf, sizeof(recentBuf));
  walletReady = backupVerified = false;
  reportOK = false;
  clearArmed = false;
  quizStep = 0;
  page = PAGE_WORDS_1;
  refreshStats();
  screen = UI_ROLLS;
  if (reportDeleted) setStatus("Wallet erased. Ready for new rolls.", TONE_OK);
  else setStatus("Erased, but SD report delete FAILED.", TONE_ERR);
  // the next render() overwrites every canvas pixel, words included
}

// ---------------- input ----------------
struct Keys {
  bool prev = false, next = false, enter = false, del = false, esc = false;
  bool yes = false, no = false;
  int diceCount = 0;
  char dice = 0;
};

Keys readKeys(const Keyboard_Class::KeysState& ks) {
  Keys k;
  for (auto h : ks.hid_keys) {
    if (h == HID_UP || h == HID_LEFT) k.prev = true;
    if (h == HID_DOWN || h == HID_RIGHT) k.next = true;
  }
  for (auto c : ks.word) {
    // Cardputer has no arrow keys: ; , . / carry the arrow glyphs
    if (c == ';' || c == ',' || c == 'w' || c == 'a' || c == 'W' || c == 'A') k.prev = true;
    if (c == '.' || c == '/' || c == 's' || c == 'd' || c == 'S' || c == 'D') k.next = true;
    if (c == '`') k.esc = true;
    if (c == 'y' || c == 'Y') k.yes = true;
    if (c == 'n' || c == 'N') k.no = true;
    if (c >= '1' && c <= '6') { k.dice = c; k.diceCount++; }
  }
  k.enter = ks.enter;
  k.del = ks.del;
  return k;
}

void startQuiz() {
  screen = UI_QUIZ;
  quizStep = 0;
  quizLen = 0;
  wipe(quizBuf, sizeof(quizBuf));
  memset(typeMask, 0, sizeof(typeMask));
  prevEnterK = prevDelK = false;
  quizAwaitRelease = true;  // the Enter that opened the quiz must be released
  setStatus("Type the word from your paper.");
}

void handleQuiz(const Keyboard_Class::KeysState& ks) {
  WcKeyEdges e;
  wc_key_edges(reinterpret_cast<const uint8_t*>(ks.word.data()), ks.word.size(), ks.enter,
               ks.del, typeMask, &prevEnterK, &prevDelK, &e);
  bool esc = false;
  for (uint8_t i = 0; i < e.addedCount; ++i) if (e.added[i] == '`') esc = true;
  if (esc) {
    screen = UI_RESULT;
    setStatus("");
    waitingRelease = true;  // the esc press must not also act on the result page
    render();
    return;
  }
  if (e.enter) {
    uint8_t pos = quizPos[quizStep];
    bool match = quizLen == wordLen[pos] &&
                 wc_ct_equal(quizBuf, mnemonic + wordOff[pos], wordLen[pos]);
    quizLen = 0;
    wipe(quizBuf, sizeof(quizBuf));
    if (!match) {
      quizStep = 0;
      setStatus("Wrong. Check your paper, retry.", TONE_ERR);
      render();
      return;
    }
    if (++quizStep == 4) {
      quizStep = 0;
      backupVerified = true;
      screen = UI_RESULT;
      page = PAGE_ADDRESS;
      writeReport("backup verified");
      setStatus("");
      render();
      waitingRelease = true;
      return;
    }
    setStatus("Correct. Next word.", TONE_OK);
    render();
    return;
  }
  if (e.del) {
    if (quizLen) {
      quizBuf[--quizLen] = 0;
      setStatus("");
    } else {
      screen = UI_RESULT;
      setStatus("");
      waitingRelease = true;
    }
    render();
    return;
  }
  if (e.chord) {
    setStatus("One key at a time.", TONE_WARN);
    render();
    return;
  }
  if (e.addedCount == 1) {
    char c = e.added[0];
    if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    if (c >= 'a' && c <= 'z' && quizLen < sizeof(quizBuf) - 1) {
      quizBuf[quizLen++] = c;
      setStatus("");
      render();
    }
  }
}

void handleMode(const Keys& k) {
  if (k.prev || k.next) {
    modeCursor = (uint8_t)((modeCursor + (k.next ? 1 : 2)) % 3);
  } else if (k.diceCount == 1 && k.dice <= '3') {
    modeCursor = (uint8_t)(k.dice - '1');
  } else if (k.enter) {
    mode = (UiMode)modeCursor;
    screen = UI_ROLLS;
    refreshStats();
    setStatus(mode == MODE_VN ? "Press 1-6 for each roll." : "Enter exactly 100 rolls.");
  } else {
    return;
  }
  render();
}

void handleRolls(const Keys& k) {
  if (k.esc) {
    if (walletReady) { screen = UI_RESULT; setStatus(""); }
    else if (rollCount == 0) { screen = UI_MODE; }
    else { setStatus("Undo rolls (del) to change mode.", TONE_WARN); }
  } else if (k.del) {
    if (walletReady) clearArmed = true;
    else if (rollCount) {
      rolls[--rollCount] = 0;
      refreshStats();
      setStatus("Last roll removed.");
    }
  } else if (k.enter) {
    buildWallet();
  } else if (k.diceCount > 1) {
    setStatus("Ignored: press one key at a time.", TONE_WARN);
  } else if (k.diceCount == 1) {
    if (!wc_roll_input_allowed(walletReady)) {
      setStatus("Wallet exists. Erase it first (del).", TONE_WARN);
    } else if (mode != MODE_VN && rollCount >= RAW_ROLLS) {
      setStatus("100 rolls done. Press ok.", TONE_OK);
    } else if (rollCount >= MAX_ROLLS) {
      setStatus("Roll buffer full. Undo or erase.", TONE_ERR);
    } else {
      rolls[rollCount++] = k.dice;
      refreshStats();
      if (entropyReady()) setStatus("Enough entropy. Press ok.", TONE_OK);
      else setStatus("");
    }
  } else {
    return;
  }
  render();
}

void handleResult(const Keys& k) {
  if (k.prev || k.next) {
    page = (uint8_t)(k.prev ? (page + PAGE_COUNT - 1) % PAGE_COUNT : (page + 1) % PAGE_COUNT);
  } else if (k.enter) {
    if (!backupVerified && (page <= PAGE_WORDS_4 || page == PAGE_ADDRESS)) startQuiz();
    else return;
  } else if (k.del) {
    clearArmed = true;
  } else if (k.esc) {
    screen = UI_ROLLS;
    setStatus("Wallet kept. esc returns to it.");
  } else {
    return;
  }
  render();
}

}  // namespace

void setup() {
  auto cfg = M5.config();
  M5Cardputer.begin(cfg, true);
  M5Cardputer.Display.setRotation(1);
  radiosOK = disableRadios();
  wipe(rolls, sizeof(rolls));
  canvas.setColorDepth(16);
  canvasOK = canvas.createSprite(UI_W, UI_H) != nullptr;
  SPI.begin(SD_SPI_SCK_PIN, SD_SPI_MISO_PIN, SD_SPI_MOSI_PIN, SD_SPI_CS_PIN);
  sdOK = SD.begin(SD_SPI_CS_PIN, SPI, 25000000) && SD.cardType() != CARD_NONE;
  refreshStats();
  refreshBattery(true);
  render();
}

void loop() {
  M5Cardputer.update();
  // periodic repaint keeps the battery gauge current (no key needed)
  if (millis() - batteryMs >= BATTERY_REFRESH_MS && screen != UI_WORKING) render();

  bool pressed = M5Cardputer.Keyboard.isPressed();
  Keyboard_Class::KeysState ks = M5Cardputer.Keyboard.keysState();
  if (!pressed) {
    waitingRelease = false;
    quizAwaitRelease = false;
    memset(typeMask, 0, sizeof(typeMask));
    prevEnterK = prevDelK = false;
    return;
  }
  if (screen == UI_QUIZ) {
    if (!quizAwaitRelease) handleQuiz(ks);
    return;
  }
  if (waitingRelease) return;
  waitingRelease = true;  // strict press-release: one complete press = one action

  Keys k = readKeys(ks);
  if (clearArmed) {
    if (k.yes && !k.no) clearEverything();
    else if (k.no || k.esc) clearArmed = false;  // Y+N together = keep
    else return;
    render();
    return;
  }
  switch (screen) {
    case UI_MODE: handleMode(k); break;
    case UI_ROLLS: handleRolls(k); break;
    case UI_RESULT: handleResult(k); break;
    default: break;
  }
}
