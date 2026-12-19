# Solana Dice Wallet

![Cardputer ADV dice wallet](assets/cardputer-adv-dice-wallet-hero.png)

Make a Solana wallet from real dice on an offline **M5Stack Cardputer / Cardputer ADV**.

You roll a physical d6 and type each result. The device turns the rolls into 256 bits of
entropy and shows a 24-word BIP39 recovery phrase. It checks that you wrote the words down,
then shows the Solana address (as text and as a QR code). Wi-Fi and Bluetooth stay off the
whole time, and nothing secret is ever saved.

| | | |
|---|---|---|
| ![mode](assets/screens/01_mode_1.png) | ![rolls](assets/screens/02_rolls_vn.png) | ![words](assets/screens/04_page_1.png) |
| ![quiz](assets/screens/06_quiz.png) | ![address](assets/screens/04_page_5_unlocked.png) | ![check](assets/screens/04_page_7.png) |

<sub>Screens are rendered on a PC from the real firmware drawing code (`tools/ui_preview`).
They show a public test vector. Never send funds to it.</sub>

## How it works

1. **Choose an entropy source** (keys `1`-`3` or `;` `.`, then `ok`):
   - **Von Neumann** (recommended): about 615 rolls. Each pair of rolls gives one bit
     (lower then higher = 0, higher then lower = 1, equal = discarded), which cancels any
     fixed bias of an uneven die. You need 256 bits.
   - **Fair dice**: exactly 100 rolls, converted exactly into 256 uniform bits. This does
     **not** correct bias, so use it only with precision dice. About 11% of batches are
     rejected; the device then discards all 100 rolls and you roll again.
   - **Dice + chip RNG**: 100 rolls, hashed and XOR-combined with 512 bytes from the
     ESP32-S3 hardware RNG. The chip RNG is the main source and the dice are a backup
     against it failing.
2. **Roll.** Press `1`-`6` once per roll (one full press is one roll, and pressing two keys
   together is ignored). `del` undoes the last roll. A face histogram and progress bar show
   where you are.
3. **Create.** Press `ok`. The device checks again that the radios are off, derives the
   wallet, and shows the 24 words on 4 pages of 6.
4. **Check your backup.** Press `ok` on a words page and type the 4 words it asks for. If
   any word is wrong, the check starts over.
5. **Get the address.** The address page unlocks after the check: base58 text plus a QR
   code. Restore the 24 words in a wallet app (Solflare: advanced import, path
   `m/44'/501'/0'/0'`) and confirm that the address matches exactly before you deposit.
6. **Erase.** Press `del`, then `Y`. This wipes every buffer, the screen and the SD report.

Keys: `;` `,` = previous, `.` `/` = next, `` ` `` = esc, `ok` = Enter.

## Crypto contract

```text
physical d6 rolls
→ Von Neumann extraction | exact base-6 rejection (fair dice) | SHA256(dice) XOR SHA256(HWRNG)
→ entropy[32]
→ BIP39: 24 words (256-bit ENT + 8-bit checksum), English wordlist
→ PBKDF2-HMAC-SHA512(words, "mnemonic", 2048) = seed[64]   (empty passphrase, always)
→ SLIP-0010 ed25519, hardened path m/44'/501'/0'/0'
→ ed25519 public key → base58 = Solana address
```

Audit fingerprint shown on the device: `SHA256("DiceWallet audit v1" || entropy)`. It is
public, and it lets you compare runs without revealing the entropy.

Details of each mode, the HWRNG health checks and the threat model are in
[SECURITY.md](SECURITY.md).

## Install

1. Download `DiceWallet-cardputer-adv.bin` and its `.sha256` from the
   [latest release](https://github.com/andrzejsantocki/solana-dice-wallet/releases), and check the hash.
2. Copy the `.bin` to a FAT32 SD card (or upload it through the Launcher Web UI).
3. In M5Launcher: SD → select the binary → install → reboot.

The boot screen shows the version, and the hint bar shows the 12-character source commit
the firmware was built from.

## Build it yourself (and prove the binary matches)

```bash
git clone https://github.com/andrzejsantocki/solana-dice-wallet.git
cd solana-dice-wallet
git checkout v0.6.0                          # or the commit shown on the device

pip install --require-hashes -r requirements-build.txt   # pinned PlatformIO
python -m platformio run
sha256sum .pio/build/cardputer_adv_launcher/firmware.bin
# must equal the .sha256 published with the release
```

Builds are reproducible. The toolchain (`espressif32@6.4.0`) and every library are pinned
to exact git commits in `platformio.ini`. Machine-specific paths are stripped at compile
time, so the same commit gives the same bytes on any machine. CI enforces this by
building twice from different directories and requiring identical hashes. Release assets
are built only by CI from the tag, after every check has passed.

## Tests

```bash
SANFLAGS="-fsanitize=address,undefined" bash tests/build_host_test.sh
./tests/host_test/host_test        # ALL HOST TESTS PASSED
bash tools/ui_preview/build.sh     # renders every screen to .tmp/ui_preview/*.png
```

`lib/wallet_core` is the exact code that runs on the device. The host tests compile it on
a PC and check it against:

- official BIP39 vectors (trezor/python-mnemonic, 256-bit) and SLIP-0010 ed25519 vectors
- Solana `m/44'/501'/0'/0'` addresses cross-checked between PyNaCl and `cryptography`
- end-to-end known-answer tests: a fixed roll transcript → entropy → fingerprint → words → address
  (Von Neumann, fair-dice and hybrid modes)
- HWRNG health checks (stuck output, repeated bytes, short cycles), the hybrid combiner and
  domain separation
- keyboard edge parsing, roll statistics and warnings, the wallet-lock policy, API bounds,
  and constant-time comparison

The UI preview fails if any of the 2048 BIP39 words does not fit its card on screen.

Regenerating vectors (needs `pynacl` and `cryptography`): `python tools/reference.py`, then
`python tools/gen_test_vectors.py`.

Hardware-in-the-loop testing (scripted roll replay on a real device) has not been done.
See the hardware checklist in [SECURITY.md](SECURITY.md) before you trust this with real funds.

## Project layout

| Path | What |
|---|---|
| `lib/wallet_core/` | All crypto and input logic, shared by the firmware and host tests |
| `src/main.cpp` | Firmware state machine (keys, radios, SD, wallet build) |
| `src/ui.cpp` | Every screen, drawn off-screen and pushed in one frame |
| `src/wc_platform_esp.cpp` | mbedtls SHA and ESP32-S3 hardware RNG |
| `tests/` | Host test harness and vectors |
| `tools/` | Vector generators, wordlist tool, build-id injector, UI preview |

## Vendored libraries

- `lib/ed25519`: orlp/ed25519 (public domain / CC0), with UBSan-clean shifts and a wipe of the scalar-mult temporary
- `lib/utf8proc`: JuliaStrings utf8proc v2.10.0 (MIT)
- `lib/bip39`: BIP39 English wordlist (MIT, bitcoin/bips)

History: this project was previously published as
`solana-dice-bip39-wallet-generator-esp32` (v0.1–v0.5).
