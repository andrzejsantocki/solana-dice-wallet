# Security

## Current scope

- Cardputer ADV dice-entry firmware
- entropy mode fork at boot: Von Neumann extraction (default, bias removed), fair-d6 raw conversion (bias kept), or Dice + HWRNG
- Von Neumann extraction from physical d6 rolls
- 256 accepted comparison bits
- SHA-256 audit fingerprint display
- BIP39 mnemonic generation (24 words, 256-bit ENT)
- fixed empty BIP39 passphrase; restore is intentionally based on the 24 words alone
- SLIP-0010 Ed25519 derivation, Solana path m/44'/501'/0'/0'
- Solana address derivation (base58 ed25519 pubkey)
- backup verification quiz (4 typed words) gating the address page
- fail-closed radio checks: wallet generation is blocked unless Wi-Fi and Bluetooth are verified off
- SD sanity report that intentionally excludes roll transcript, raw entropy, mnemonic, and seed

## Not implemented yet

- private-key export (intentional)

## Key-material handling

- The mnemonic is displayed on-device for backup. Treat it as the wallet's private key.
- The raw private key and seed are never displayed, exported, or written to SD.
- The firmware contains no Arduino `String` at all: rolls, entropy, mnemonic, address and all UI/report text use fixed buffers (`snprintf`/`printf` only). The address page stays locked until the 4-word backup quiz passes.
- Screens are drawn into one off-screen RGB565 canvas and pushed in a single frame. Every redraw overwrites every canvas pixel, so the next screen after clear-all leaves no rendered words in RAM. The recovery-word copy used for drawing is wiped right after each word is drawn.
- All secret-bearing temporaries in `lib/wallet_core` (HMAC pads, PBKDF2 U/T blocks, SLIP-0010 intermediate keys and chaincodes, the ed25519 private-key temporary, UTF-8 normalization buffers, entropy and seed copies) are wiped with volatile writes (`wc_secure_zero`) before they leave scope or are freed.
- Clear-all (`del` then `Y`) wipes the rolls, mnemonic, the per-word offsets and lengths (these reveal word lengths), quiz positions and input, fingerprint, address, HWRNG display sample and the recent-roll buffer, and deletes the SD report.
- A wallet, once generated, locks both dice input and generation until clear-all. Pressing `ok` again cannot re-generate: in hybrid mode that would draw fresh HWRNG output and silently replace the words the user may already have written down.
- The SD report contains only public metadata: event, firmware version and commit, mode, counters, face histogram, sanity-warning flags, audit fingerprint, the address (only after the backup check), the backup-verified flag and the fixed-empty-passphrase note. It never contains rolls, entropy, mnemonic, seed, keys or any HWRNG sample.

## BIP39 passphrase policy

- The optional BIP39 passphrase is always the empty string. The firmware has no passphrase entry screen or passphrase state.
- The 24-word mnemonic alone determines the BIP39 seed used by this firmware. Users who need a separate passphrase-based wallet must derive and verify it on another trusted signing device.
- Backup-quiz input still uses per-key edge detection; chorded or overlapping keys are rejected visibly.

## Entropy mode fork

At boot the device offers three extraction modes:

- Von Neumann (default): roll pairs with equal values are dropped, the rest
  produce unbiased bits. Recommended. ~615 rolls typical for 256 bits.
- Raw dice: 100 rolls -> X in [0, 6^100); L = 5·2^256. X >= L: whole batch
  rejected (~11.4% of batches). The firmware then discards all 100 rolls
  itself: re-rolling only some of them (e.g. undoing the last roll) would
  make the accepted output non-uniform. X < L: entropy = X mod 2^256
  — exactly uniform for fair independent dice (5 preimages per output), and
  dice bias is NOT corrected by any part of this path. The UI marks raw mode
  "Not recommended" and the sanity page flags it.
- Dice + HWRNG: ENT = SHA256("DiceWallet hybrid hwrng v1" || 512 HWRNG
  bytes) XOR SHA256("DiceWallet hybrid dice v1" || u16be(100) || 100-entry
  transcript).
  Domain separation keeps both digests non-interchangeable with other
  SHA-256 uses. The HWRNG (ESP32-S3 SAR entropy source, enabled only inside
  the critical section, disabled unconditionally after) is the primary
  source; the dice transcript is an auxiliary hedge — it is never claimed to
  be random, and 111111... or 161616... are legitimate inputs. A predictable
  dice transcript cannot weaken an independent uniformly random hardware
  value (XOR argument). A good unpredictable dice transcript can hedge an
  undetected HWRNG failure. Detected catastrophic HWRNG failure (all 16
  32-byte chunks identical) BLOCKS generation — no silent fallback to dice.
  HWRNG is collected at the last possible moment (after entropy entry and
  radio verification), never at boot or mode selection. The SD report
  records metadata only (mode, rolls, conditioner, sample bytes, combiner,
  domain version), never transcripts, digests, or HWRNG samples. Ten 1-6
  values derived from the first HWRNG block are shown on the device's
  Entropy check page as a visual "different every time" check; they are not
  written anywhere.

## Radio posture

- Wi-Fi and Bluetooth are disabled at boot. Generation requires both that the boot-time shutdown succeeded and that the live controller state still reads off; this is re-checked immediately before derivation and again right before HWRNG sampling. Any failure shows `RADIO ERROR` in the status rail and blocks generation (fail closed).

## Device trust / firmware integrity

Build provenance answers one question only: does this binary correspond to
this source? The boot screen shows the version and the source commit. Builds
are reproducible: every dependency is pinned to an immutable git commit (not a
registry version that can be yanked), machine paths are stripped with
`-ffile-prefix-map`, and CI builds twice from different directories and fails
unless the hashes match. It does NOT answer: can unauthorized firmware run on
this physical device?

Current position (deliberate, open-verifiable-device model):

- No Secure Boot, no flash encryption. Any USB-connected computer can
  reflash the device; this is how users install verified builds.
- No JTAG/debug lockdown. The USB-CDC console and flashing interface stay
  open by design.
- Consequence: a device left unattended is reflashable by anyone with
  physical + USB access. Physical access is assumed to be game over.

If this device is to guard substantial funds, the following need explicit
decisions, not defaults:

1. Secure Boot (signed app + trusted bootloader): prevents unauthenticated
   firmware from booting, at the cost of making "flash your own build"
   depend on signing keys.
2. Flash encryption: hides firmware at rest; complicates the
   open/verifiable-device model and brick-recovery.
3. JTAG/console policy: efuse-level disable vs. open debugging.
4. Firmware update trust: who may flash, and how updates are authenticated
   (currently: manual, user-driven, verified-by-hash).
5. Bootloader trust: the stock bootloader is not independently audited
   here.

Until these are decided, treat the device as a signing appliance you
personally control — not as tamper-evident hardware.

## Compatibility caveat

- Wallets use an empty BIP39 passphrase and m/44'/501'/0'/0'. Solflare can import a recovery phrase and offers derivation-path selection in its advanced import flow.
- Verify that the restored address exactly matches the address displayed by this device before depositing funds.

## Verification

`lib/wallet_core` (VN extraction, mnemonic generation, PBKDF2, SLIP-0010, ed25519 pubkey, base58, NFKD) is the exact code that runs on-device, host-compiled and tested against:

- official BIP39 vectors (trezor python-mnemonic, 256-bit ENT)
- official SLIP-0010 ed25519 test vectors
- Solana m/44'/501'/0'/0' addresses cross-checked between two independent implementations
- NFKD equivalence tests (NFD vs NFC passphrase forms)
- a fixed 700-roll transcript run end-to-end: rolls → entropy → fingerprint → mnemonic → seed → address

Run:

```bash
python tools/reference.py        # regenerates tests/reference_vectors.json
python tools/gen_test_vectors.py # regenerates tests/host_test/vectors.inc
bash tests/build_host_test.sh && ./tests/host_test/host_test
```

CI executes the host tests on every push and PR; tag releases publish only after host tests and the firmware build both pass.

The screen layer (`src/ui.cpp`) is compiled on the host as well and renders every
screen to PNG (`tools/ui_preview`); CI fails if any BIP39 word would overflow its card.

## Hardware checklist (not yet performed)

Host tests cannot cover the following. Run them on a real device before relying
on this firmware for real funds:

1. Scripted roll replay: type the `vn` transcript from `tests/reference_vectors.json`
   and confirm that the fingerprint, words and address match the vector.
2. Hybrid mode: build several wallets from the same 100 entries and confirm that the
   fingerprint and the RNG sample differ every time.
3. `bootloader_random_enable()` reconfigures the SAR ADC. After a hybrid build,
   confirm that the battery gauge still reads sensibly (it refreshes every 30 s).
4. Radios: confirm `RADIO ERROR` appears and generation is blocked if Wi-Fi is
   forced on (e.g. by a test build).
5. Clear-all: confirm the SD report is gone and the screen shows no wallet data.

## Reporting issues

Open a GitHub issue for non-secret bug reports.

Never paste dice transcripts, mnemonics, private keys, or wallet seed material into an issue, chat, screenshot, or cloud document.
