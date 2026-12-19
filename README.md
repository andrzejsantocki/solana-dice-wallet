# Solana Dice Wallet

![Cardputer ADV dice wallet](assets/cardputer-adv-dice-wallet-hero.png)

**Create a Solana wallet with real dice, on a small offline device you control.**

Most wallets get their randomness from a computer or a phone, and you have to trust that
it was really random. This project lets you roll the dice yourself. You type the results
into an [M5Stack Cardputer](https://docs.m5stack.com/en/core/Cardputer) with Wi-Fi and
Bluetooth switched off. It gives you a standard 24-word recovery phrase and a Solana
address you can use in Phantom, Solflare or any other wallet.

| | | |
|---|---|---|
| ![Choose a method](assets/screens/01_mode_1.png) | ![Roll the dice](assets/screens/02_rolls_vn.png) | ![Your words](assets/screens/04_page_1.png) |
| ![Check your backup](assets/screens/06_quiz.png) | ![Your address](assets/screens/04_page_5_unlocked.png) | ![Entropy check](assets/screens/04_page_7.png) |

<sub>The screenshots show a public test wallet. Never send money to it.</sub>

---

## What you need

- An **M5Stack Cardputer** or **Cardputer ADV** with
  [M5Launcher](https://github.com/bmorcelli/Launcher) installed
- A **six-sided die** (any die works with the recommended method)
- **Paper and pen** for writing down your 24 words
- About **20 minutes**
- *(Optional)* A microSD card, if you want a log file without any secrets in it

## Install

1. Go to the [latest release](https://github.com/andrzejsantocki/solana-dice-wallet/releases/latest)
   and download `DiceWallet-cardputer-adv.bin`.
2. Copy it to a FAT32 microSD card, or upload it through the Launcher web page.
3. On the Cardputer, open Launcher, pick the file and install it.

## Make a wallet, step by step

**1. Pick a method.** Use `;` and `.` (or press `1`, `2` or `3`) and confirm with `ok`.

| Method | Rolls | Choose it when… |
|---|---|---|
| **1. Von Neumann** *(recommended)* | about 615 | You have any ordinary die. Works even if the die is a little uneven. |
| **2. Fair dice** | exactly 100 | You own precision casino dice. Faster, but an uneven die weakens the result. |
| **3. Dice + chip RNG** | exactly 100 | You want speed. Mixes your rolls with the chip's built-in random generator. |

**2. Roll.** Roll the die and press the number that came up (`1` to `6`), once per roll.
Made a typo? `del` removes the last roll. The progress bar shows how far you are.

**3. Create.** When the bar is full, press `ok`. After a few seconds you see your
**24 words**, 6 per page. Write all of them down in order. Press `/` for the next page.

**4. Prove you wrote them down.** Press `ok`. The device asks for 4 of your words at random.
Type them from your paper. If one is wrong, the check starts over. Nothing is lost, so just
look at your paper again.

**5. Get your address.** After the check passes, the address appears as text and as a QR
code. You can scan it with your phone.

**6. Test before you deposit.** Import the 24 words into a wallet app and make sure it
shows **exactly the same address**. In Solflare, use the advanced import and choose the
path `m/44'/501'/0'/0'` if the address doesn't match at first.

**7. Erase.** Press `del`, then `Y`. Everything is wiped from the device, including the
SD log.

### Keys at a glance

| Key | What it does |
|---|---|
| `1` … `6` | Enter a roll |
| `ok` (Enter) | Confirm / create wallet / start the backup check |
| `del` | Undo the last roll, or erase the wallet (asks `Y` / `N` first) |
| `;` `,` and `.` `/` | Previous / next page |
| `` ` `` (Esc) | Go back |

---

## Is it safe?

**What the device does for you:**

- Wi-Fi and Bluetooth are turned off at startup and checked again before every wallet is
  made. If the device can't confirm they are off, it refuses to continue and shows
  **RADIO ERROR**.
- Your words, rolls and keys are **never saved** anywhere. The optional SD log only holds
  public details: the address, statistics and a fingerprint.
- The address stays hidden until you prove that you wrote the words down.
- Once a wallet exists, the device won't make another one until you erase it, so it can't
  swap out words you've already written down.
- Erasing wipes the memory, the screen and the SD log.

**What it can't protect against:**

- Someone with physical access to the device could install different firmware. Treat it
  like a notebook full of secrets: keep it with you.
- Your paper backup **is** the wallet. Anyone who sees your 24 words can take the funds.
- This firmware is new and has not had an independent audit. Try it with small amounts first.

The full technical threat model is in [SECURITY.md](SECURITY.md).

---

## For developers

<details>
<summary><b>How the cryptography works</b></summary>

```text
physical d6 rolls
→ Von Neumann extraction | exact base-6 rejection (fair dice) | SHA256(dice) XOR SHA256(HWRNG)
→ entropy[32]
→ BIP39: 24 words (256-bit entropy + 8-bit checksum), English wordlist
→ PBKDF2-HMAC-SHA512(words, "mnemonic", 2048) = seed[64]   (empty passphrase, always)
→ SLIP-0010 ed25519, hardened path m/44'/501'/0'/0'
→ ed25519 public key → base58 = Solana address
```

- **Von Neumann:** each pair of rolls gives one bit: lower then higher = 0, higher then
  lower = 1, equal = thrown away. This cancels any fixed bias of the die.
- **Fair dice:** 100 rolls form a number below 6¹⁰⁰. About 11% of batches are rejected so
  that the result is exactly uniform. The device then discards all 100 rolls.
- **Dice + chip RNG:** the hardware RNG is the main source. The dice protect you if it
  fails without being noticed. Health checks stop generation if the RNG output looks
  broken.
- **Audit fingerprint:** `SHA256("DiceWallet audit v1" || entropy)`. It is public and lets
  you compare runs without revealing anything secret.

</details>

<details>
<summary><b>Build it yourself and check the release</b></summary>

Builds are **reproducible**: the same source always produces the same bytes, on any
machine. CI checks this on every push. To confirm a release was built from this code:

```bash
git clone https://github.com/andrzejsantocki/solana-dice-wallet.git
cd solana-dice-wallet
git checkout v0.6.0                       # or the commit shown on the device's first screen

pip install --require-hashes -r requirements-build.txt
python -m platformio run
sha256sum .pio/build/cardputer_adv_launcher/firmware.bin
# must equal the .sha256 file attached to the release
```

</details>

<details>
<summary><b>Tests and screen previews</b></summary>

```bash
SANFLAGS="-fsanitize=address,undefined" bash tests/build_host_test.sh
./tests/host_test/host_test        # → ALL HOST TESTS PASSED
bash tools/ui_preview/build.sh     # renders every screen to .tmp/ui_preview/*.png
```

The crypto code in `lib/wallet_core` is the exact code that runs on the device. The host
tests compile it on a PC and check it against official BIP39 and SLIP-0010 test vectors,
Solana addresses cross-checked with two independent libraries, and full roll-to-address
runs for all three methods.

The screen previews use the real drawing code. They fail if any of the 2048 BIP39 words
doesn't fit on screen.

Not yet done: hardware-in-the-loop testing on a real device. See the checklist in
[SECURITY.md](SECURITY.md).

</details>

<details>
<summary><b>Project layout</b></summary>

| Path | What's inside |
|---|---|
| `lib/wallet_core/` | All crypto and input logic, shared by the firmware and the tests |
| `src/main.cpp` | The firmware: keys, radios, SD card, making the wallet |
| `src/ui.cpp` | Every screen |
| `src/wc_platform_esp.cpp` | Hardware SHA and the ESP32-S3 random generator |
| `tests/` | Host tests and test vectors |
| `tools/` | Vector generators, screen previewer, build helpers |

Vendored libraries: [orlp/ed25519](https://github.com/orlp/ed25519) (public domain),
[utf8proc](https://github.com/JuliaStrings/utf8proc) v2.10.0 (MIT), and the BIP39 English
wordlist (MIT).

</details>

---

*Earlier versions (v0.1–v0.5) were published as
[solana-dice-bip39-wallet-generator-esp32](https://github.com/andrzejsantocki/solana-dice-bip39-wallet-generator-esp32).*
