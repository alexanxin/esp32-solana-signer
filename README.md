<p align="center">
  <img src="docs/screens/sign-flow.png" alt="Sigly sign flow: review, hold, signing, receipt" width="100%">
</p>

# Sigly

<p align="center">
  <img src="docs/badges/devnet.svg" alt="Devnet only">
  <img src="docs/badges/board.svg" alt="ESP32 CYD">
  <img src="docs/badges/wallets.svg" alt="Phantom and Jupiter">
  <img src="docs/badges/lvgl.svg" alt="LVGL 9">
  <img src="docs/badges/licence.svg" alt="MIT">
</p>

**A Solana hardware signer you can build for the price of a sandwich.**

Sigly is free, open-source firmware that turns a cheap ESP32 board into a Bluetooth
hardware signer. It speaks the open **Ledger Solana app protocol**, so wallets that
already support Ledger over Bluetooth work with it unchanged. Phantom and Jupiter
Mobile both connect, list your accounts and send through it today.

On the [Cheap Yellow Display](https://share.temu.com/XUkkYBght1B) (a ~$10 ESP32 board with a 2.8" touchscreen)
you see exactly what you are signing, then press and hold to approve. Your phone
never holds the key.

> **Not technical?** Installing the tools and flashing a board can be a hassle. I can
> buy a board, flash Sigly on it and mail it to you for a small fee (board, postage and
> a little for my time). Email me at [aleksandar@lll.mk](mailto:aleksandar@lll.mk)
> saying which country you're in and I'll reply with a price. Before posting, I power
> each board on and check that the screen, touch and Bluetooth work. It arrives with no
> wallet on it: you create your own recovery words on the device, so I never see them.

> Not affiliated with Ledger. "Ledger" is their trademark; this project only
> implements the publicly documented protocol.

---

## How I think a hardware wallet should look

Most hardware wallets are a tiny screen and two buttons. They sign, and that's all
they do. I think that wastes the hardware. A $10 CYD has a 2.8" touchscreen, Wi-Fi and
Bluetooth, and I want Sigly to use all of it without giving up on keeping the key safe.

So the design is one board with two modes:

- **Signer.** Bluetooth only, Wi-Fi off. This is the only mode that ever unlocks your
  seed. The phone sends a transaction, you read it, you hold to approve. Everything
  Sigly does today is this mode.
- **Dashboard.** Wi-Fi on, Bluetooth off, seed stays locked. Your portfolio and
  prices on the desk next to you. It only knows your public address (the Signer saves
  it when you unlock), so there is nothing secret for the network side to leak.
  Sigly starts here. Tabs: Home (net worth, all your tokens, a gear for Settings),
  Activity (your last 6 transactions: received, sent, swapped), Market (6 coins you
  pick and order, BTC, ETH, SOL, JUP, BONK, WIF by default, plus a heatmap of your portfolio) and Receive (your address as a QR).
  Tap a token (on Home or Market) for its detail: price, 24h move, a 1D / 1W / 1M price
  chart (from GeckoTerminal, free, asked only when you open it) and what you hold.

The **status light** (the RGB LED on the back of the CYD) tells you things at a glance:
lime = portfolio up over 24 h, orange = down, white flashes = a new transaction (Dashboard);
blue breathing = a phone is connected, amber = a transaction waits for you, then green or
red flashes = signed or rejected (Signer). Settings > Status light: Off / Dim / On.

Switching modes means a reboot. That's deliberate: the code that talks to the internet
and the code that holds your seed never run at the same time. It's a few seconds slower
than a toggle, and I'll take that trade every time. The lime **Send** corner restarts
into the Signer. The Signer goes back to the Dashboard by itself after 2 minutes
without a touch (Settings → Auto-lock: 1, 2, 5 or 10 minutes), or when you press BOOT. A crash or power cut always lands in the
Dashboard, with the seed locked.

**Dashboard setup.** The first time, Sigly opens its own Wi-Fi network
("Sigly-setup", password on the screen, or scan the QR code). Join it from your phone
and a page opens where you pick your Wi-Fi and time zone. Balances come from the free
public Solana RPC (or your own RPC, if you add one on that page), and prices from
Jupiter's free Price API. No account or key needed. Settings → "Wi-Fi and data" opens
the page again. The same page also sets:

- **Network**: mainnet (real money) or devnet (test money), with an optional own RPC
  for each. You can also switch on the device: Settings → Network (it restarts). On
  devnet the Dashboard shows a "DEVNET" tag top left; on mainnet there is none.
- **Market coins**: the 6 coins on the Market tab, in the order you choose.
- **Currency**: USD or EUR (euros use Jupiter's EURC price as the rate).
- **Hide small balances**: show all, or hide tokens under $1 or $10 (SOL always shows).
- **Refresh**: every 1, 2 or 5 minutes.
- **Your own tokens**: up to 8 mint addresses the Signer should name on the sign screen
  (names from Jupiter, even for tokens Jupiter hasn't verified, since you vouch for them).
- **Account**: show account 1, 2 or 3 of your recovery words. The Signer saves the
  addresses of all three each time you unlock it, so unlock it once after updating.
- **Your X handle** (optional): adds an X button next to the gear on Home. It opens a "Follow me on X"
  page with your @handle and a QR code to your profile, for meeting people at events.

**Your picture on the X page (optional, your own build only).** Without one, the page
shows your first letter in a circle. To add your profile picture, run
`python3 scripts/make_avatar.py photo.png` (needs Pillow) and build. It writes
`src/icons/avatar.c`, which is in `.gitignore`, so your picture never lands in the repo.

**Conference build.** `pio run -e cyd-conference -t upload` is the same firmware with
Jupiter's logo and "Companion" in the Dashboard's top-left corner. It is a
separate build, not the default, because Jupiter's logo is their trademark: it stays
opt-in until they say it's fine.

A Ledger is better at protecting a key from someone with a lab. I'm not trying to beat
it there. I want a device you actually look at every day, that happens to guard your
key, instead of a dongle that lives in a drawer.

---

## Status: devnet only

**Not safe for real funds yet.** On the CYD the seed is locked with your PIN
(Argon2id + XChaCha20-Poly1305) and backed up as 24 recovery words, but flash
encryption is not on yet: someone who takes the board and reads its flash chip could
try PINs on a computer, where the 3-try limit doesn't apply. Use devnet, or on
mainnet only amounts you could lose.

### Networks

The Signer has no network setting and no "DEVNET" tag. A Solana transaction doesn't say
which network it is for: it only has a recent blockhash, and Sigly can't look that up
offline. So Sigly signs what your wallet sends, on whatever network the wallet is on,
and the screen shows only what it can prove. The network switch is on the Dashboard,
for the balances it shows.

---

## What it does

### See what you sign

The sign screen decodes the transaction on the device, not on the phone:

- **Amount and recipient** for SOL transfers, with the full address in groups of
  four. The first and last four characters are highlighted, so you can check them
  against the address you meant to pay.
- **Token sends** (USDC, JUP, BONK...): amount and token name for well-known tokens.
  Any other token shows its address in amber instead of a name, because a fake token
  can call itself "USDC". When the wallet also creates the recipient's token account
  (most do for a first payment), Sigly shows the recipient's wallet. Otherwise it shows
  their token account and says so.
- **≈ value** in dollars or euros, under the amount: "≈ $12.50 · 28 Nov 14:02". The
  Signer has no internet, so it uses the prices the Dashboard saved last, and the time
  says how old they are. It's only there to catch a wrong zero; Sigly never decides
  anything from a price.
- **Jupiter swaps** between well-known tokens (Jupiter Wallet, jup.ag): "Swap via
  Jupiter · 3.41231 JUP · you get at least 0.011075 SOL", with the quoted amount,
  slippage and the app's fee. Jupiter hides the token names in lookup tables, so Sigly
  proves them another way: your token account's address is a hash of your wallet and
  the token, so Sigly re-does that hash for each token it knows and checks it matches.
  The "at least" amount is enforced by Jupiter on-chain: the swap fails rather than
  give you less. SOL that also leaves your wallet (Jupiter Wallet pays the network fee
  for you and takes it back) gets its own amber line with the address. "Exact out"
  swaps (you choose what you receive) show "up to X" for what you give.
- **More token names from Jupiter.** Sigly's own list has ~15 big tokens. The Dashboard
  also asks Jupiter (once an hour) for the tokens you hold and the 40 most traded ones,
  keeps only those Jupiter marks *verified*, and saves them for the Signer. A send or swap
  of such a token shows its name, with an amber "Name from Jupiter's list" so you know
  whose word it is. A listed token can never take a name from Sigly's own list (a second
  "USDC"), and odd letters are refused.
- **Network fee**, worked out from the compute budget instructions.
- **Unknown transactions** (swaps, NFTs, anything it can't read yet) are **blocked by
  default**: you see them and can only reject. Turn on *Unknown transactions* in
  Settings when you need a swap (and off again after). Then they get an amber warning,
  a list of the programs involved (Jupiter, DFlow, Token, Token-2022, Memo and others
  are named) and a longer 3 second hold. A swap Sigly can't read says which engine runs
  it: "Swap via DFlow. Sigly can't read the tokens or amounts". DFlow (Phantom's swap
  engine) keeps its tokens in lookup tables and its amounts in a layout that isn't
  published, so Sigly names the engine and invents no numbers. The same goes for a
  Jupiter swap with a token Sigly doesn't know.
- **Red flags** in red, on top: a token *Approve* (someone else may spend your tokens
  later), *SetAuthority* or *Assign* (hands over an account), a *durable nonce* (the
  signature never expires) and a network fee above 0.01 SOL.

<p align="center">
  <img src="docs/screens/red-flags.png" alt="Unknown transaction blocked, red flags, very high fee, the Unknown transactions switch in Settings" width="100%">
</p>
- **Not a transaction at all?** It tells you to reject it.

### Pairing your phone

The first time a phone connects, Sigly asks "Pair this phone?" and shows a 6-digit
code. Your phone shows a code too: tap **Pair** only if both are the same. Until then the
phone can't send Sigly anything, so a stranger's phone nearby gets nowhere. A paired
phone reconnects without asking again. Unlock Sigly before you connect: pairing is only
offered on the idle screen. (The C3 has no screen, so it pairs without a code: the link
is encrypted, but it can't tell your phone from another one.)

### Press and hold to approve

A tap is not enough: you hold the button and a full-screen ring fills in 1.5 s
(3 s for unknown transactions). A thin bar at the top of the screen fills too, in
case your finger covers the ring. Let go early and nothing is signed. The BOOT
button only ever rejects, never approves.

### A receipt after signing

After you sign, the device shows what went out: amount, recipient, fee and the
transaction signature (the same id you'll see in the explorer). It stays up until
you tap Done.

### 24 recovery words

<p align="center">
  <img src="docs/screens/recovery-words.png" alt="Set up, write down the words, check them, restore" width="100%">
</p>

- **New wallet:** Sigly shows 24 words (BIP39) once, on two pages. Write them on paper.
- **Backup check:** it then asks for 3 random positions ("Which is word #16?") and you
  tap the right word out of 4. Wrong answer: look at your paper and try again.
- **Restore:** type the words on an A to Z keyboard where letters that can't lead to a
  word are greyed out. After 2 to 4 letters you tap the word. A wrong word is caught by
  the checksum, and before choosing a PIN you see the address the words give, to
  compare with your wallet app.
- **Standard words:** the same words work in Phantom, Solflare or a Ledger
  (BIP39 → SLIP-10 `44'/501'/n'/0'`), so the backup is useful even without Sigly.
- **3 wrong PINs erase Sigly.** Your words bring the wallet back.
- A wallet from older firmware has no words (its seed was plain random bytes). After
  you unlock, Sigly offers a new wallet with words (new address) or "Later".

### More screens

<p align="center">
  <img src="docs/screens/more-screens.png" alt="Idle screen, unknown transaction, receive address" width="100%">
</p>

- **Idle:** connection status ("Phone connected" or "Waiting for your phone").
- **My address:** your account 1 address as a QR code, shown by the device itself,
  so you can check it against what the wallet app says.
- **Settings:** device name, network, backup status, brightness.

### Works with the wallets you already use

- Shows up as a Bluetooth Ledger running the Solana app.
- Derives addresses exactly like Phantom and Ledger (SLIP-10, `44'/501'/n'/0'`), so
  your accounts line up.
- Makes its recovery words from the ESP32 hardware RNG (with the radio on, so it is
  truly random).

---

## Hardware

| Blend | Board | Approve with | Status |
|---|---|---|---|
| `cyd` | Cheap Yellow Display (ESP32-WROOM, ILI9341 2.8" touch, no PSRAM) | Touchscreen: read it, then press and hold. BOOT rejects. | Working |
| `c3` | ESP32-C3 SuperMini / DevKitM (no screen) | BOOT button (blind signing) | Not built or tested yet |

> **The C3 blend signs blind.** With no screen, pressing BOOT means "sign whatever the
> phone sent". It still keeps the key off the phone, but if the phone is hacked it can
> swap the recipient or the amount and you will never see it. Use the C3 only for
> small amounts, or as a learning board. For real protection use a blend with a screen.

Where to get the CYD: the board used for development is [this one on Temu](https://share.temu.com/XUkkYBght1B).
Any "ESP32-2432S028R" Cheap Yellow Display should work; if the screen stays dark, check the
backlight pin (GPIO 27 here) in `platformio.ini`. If the status light shows the wrong colours, check its
three pins (red 4, green 16, blue 17) at the top of `src/rgb_led.cpp`.

Both are Bluetooth-only: the classic ESP32 has no native USB and the C3's USB is a
fixed serial/JTAG port, so browser extensions (USB HID) can't talk to them. Mobile
wallets can.

---

## Try it

You need [PlatformIO](https://platformio.org/).

```bash
pio run -e cyd -t upload && pio device monitor     # or -e c3
pio test -e native                                 # unit tests, no board needed
```

Then in a mobile wallet: **Add hardware wallet → Ledger → Bluetooth**. Switch the
wallet to devnet, send a small amount, and approve it on the screen.

### Flash a release instead (no PlatformIO)

Each release on the Releases page has the firmware as separate files plus `SHA256SUMS`.
You need [esptool](https://docs.espressif.com/projects/esptool/) (`pip install esptool`).

**1. Check the download first.** In the folder with the files:

```bash
shasum -a 256 -c SHA256SUMS --ignore-missing      # every line must say OK
gh attestation verify sigly-v0.3.0-cyd-firmware.bin --repo alexanxin/esp32-solana-signer
```

The first line proves the files weren't changed after GitHub listed them. The second
(needs the [GitHub CLI](https://cli.github.com/)) proves GitHub itself built that file
from this repository's code, with this repository's build workflow, not on someone's
laptop. Neither proves the code is free of bugs: for that, read it, or build it yourself.

**2. Flash.** Replace `v0.3.0` with the release's version.

```bash
# CYD, first time (bootloader, partition table, boot selector, app):
esptool.py --chip esp32 write_flash 0x1000 sigly-v0.3.0-cyd-bootloader.bin \
  0x8000 sigly-v0.3.0-cyd-partitions.bin 0xe000 sigly-v0.3.0-boot_app0.bin \
  0x10000 sigly-v0.3.0-cyd-firmware.bin
# CYD, update (only the app; your PIN vault and settings stay):
esptool.py --chip esp32 write_flash 0x10000 sigly-v0.3.0-cyd-firmware.bin
# C3: the same, with --chip esp32c3, the c3 files, and the bootloader at 0x0.
```

**Never run `esptool.py erase_flash`, and never flash a single merged image at 0x0.**
Both wipe the area at 0x9000 where your encrypted seed lives. Your 24 words bring the
wallet back, but only if you have them.

---

## How it's built

```
esp32-solana-signer/
├── src/
│   ├── ble_transport.*   # GATT service + Ledger BLE framing (0x05 frames, MTU query)
│   ├── apdu.*            # Solana app commands (E0 04 config, E0 05 pubkey, E0 06/07 sign)
│   ├── keys.*            # SLIP-10 derivation + Ed25519 (Monocypher)
│   ├── bip39.*           # 24 recovery words: word list, checksum, words -> seed
│   ├── pin_vault.*       # the seed locked with your PIN (Argon2id + XChaCha20-Poly1305)
│   ├── seed_store.*      # the vault in flash (NVS), wrong-PIN counter, wipe
│   ├── tx_decode.*       # reads the transaction: amount, recipient, fee, programs, base58
│   ├── known_tokens.*    # names of well-known token mints (USDC, JUP...)
│   ├── mode.*            # Dashboard or Signer: which one this start is (never both)
│   ├── ui_kit.*          # CYD screen + touch, colours, shared builders (LVGL 9)
│   ├── ui_cyd.*          # Signer screens (PIN, words, sign, hold, receipt, address)
│   ├── dash_ui.*         # Dashboard screens (Home, Activity, Market, heatmap, Receive, Settings, setup)
│   ├── dash_net.*        # Dashboard Wi-Fi: setup page, refresh task, HTTPS
│   ├── dash_store.*      # Dashboard settings + last portfolio/activity in flash (no secrets)
│   ├── portfolio.*       # balances + prices -> what the Dashboard shows (tested)
│   ├── activity.*        # recent transactions -> the Activity tab (tested)
│   ├── heatmap.*         # portfolio heatmap layout (squarified treemap, tested)
│   ├── chart.*           # token price chart from GeckoTerminal (paths + parsing, tested)
│   ├── led_pattern.*     # status light colours, breathing and blinks (tested)
│   ├── rgb_led.*         # drives the RGB LED (PWM on 3 pins, CYD)
│   ├── cert_bundle.h     # web root certificates, by scripts/make_cert_bundle.py
│   ├── approve.*         # BOOT-button approval (C3)
│   ├── fonts/            # Inter, generated by scripts/make_fonts.sh
│   └── main.cpp          # glue
├── lib/monocypher/       # Ed25519, vendored
├── test/                 # Unity tests (APDU, transaction decoding, vault, BIP39, portfolio)
└── platformio.ini        # cyd, c3 and native environments
```

| Layer | Detail |
|---|---|
| Board | ESP32-WROOM (CYD), ESP32-C3 |
| Bluetooth | NimBLE-Arduino 2.x, Ledger Nano X GATT profile |
| Crypto | BIP39, SLIP-10, Ed25519, Argon2id via Monocypher 4 |
| Screen | TFT_eSPI + LVGL 9.2, Inter fonts, XPT2046 touch on the shared SPI bus |
| Tests | Unity on the host (`pio test -e native`) |

---

## Security: what Sigly protects you from (and what it doesn't)

Sigly sits between a hot wallet (key on the phone) and a Ledger (key in a secure
element). It is a cheap, open, partial Ledger replacement and a phone or PC companion
that protects you better than a warm wallet. It is **not** as strong as a Ledger. Here
is where the lines are.

**A hacked phone.** Treat everything on the phone screen as a lie: malware can swap an
address in the clipboard, draw over Phantom, or ship a fake wallet app. It still can't
read your key (that never leaves the board) and it can't sign without your thumb on the
screen. What protects you is **reading the Sigly screen**:

- Check the recipient against where the address came from (the QR code, the person,
  the shop's site on another device), not against the phone.
- Unknown transactions are blocked by default. Turn them on only when you need them.
- Red flags (Approve, SetAuthority, Assign, durable nonce, high fee) mean "reject
  unless you know exactly why". A program can also do these things *inside itself*,
  where Sigly can't see it: that's why unknown transactions are blocked, not just
  flagged.

**A fake or tampered firmware.** Anyone can build a "Sigly" that looks the same and
sends your words or PIN out over Wi-Fi (the ESP32 has a Wi-Fi radio built in; this
firmware only turns it on in Dashboard mode, where the seed stays locked and the PIN
is never asked for). So:

- Build it yourself from this repository, or download it only from this repository's
  Releases page and check it as shown in [Flash a release](#flash-a-release-instead-no-platformio):
  the SHA-256 fingerprints and GitHub's build proof.
- Never install a Sigly firmware someone sends you, and don't buy a board that comes
  "with Sigly already on it" from a stranger: flash your own. The one exception is a
  board ordered from this repository's author by email (see the top of
  this page). Even then, once you're comfortable, you can re-flash it yourself from
  this repository and create new words.
- Firmware can only get onto the board over the USB cable. There is no update over
  Wi-Fi or Bluetooth.

**The Dashboard's Wi-Fi.** Dashboard mode talks to the internet, so it's the part an
attacker on your network can reach. What it has: your public address, your Wi-Fi
password (saved in flash so it can rejoin, like any Wi-Fi device) and your RPC URL if
you added one. What it doesn't have: the seed (still locked in the vault, the PIN is
never asked for) and Bluetooth (off). Every request is HTTPS, checked against Mozilla's
root certificates, so someone on the same Wi-Fi can't quietly show you fake balances.
One honest limit: until secure boot is on, a bug in the Wi-Fi code that let someone run
their own code could rewrite the firmware. The mode split stops them reading an
unlocked seed; secure boot will stop them changing the firmware.

**A lost or stolen board.** The seed is locked with your PIN (Argon2id +
XChaCha20-Poly1305). But flash encryption is not on yet, so someone with the board can
copy the flash in seconds and try PINs on a fast computer, where the wrong-PIN limit
doesn't apply. A short PIN falls quickly. Keep real funds on a Ledger until flash
encryption and secure boot are done, and move funds with your recovery words if the
board goes missing.

**The board itself.** Cheap ESP32 boards come from many sellers. The realistic risk is
not a hidden "phone home" chip (that costs money and would be visible), it's someone
putting different firmware on it, which is why you flash your own. You can check:
scan with a Bluetooth app such as nRF Connect (you should see only Sigly) and watch
the board's current with a USB meter in Signer mode (Wi-Fi sending would show as spikes
above 200 mA; Signer mode never turns Wi-Fi on).

**A lab attacker.** The ESP32 is an ordinary chip, not a secure element. Researchers
have broken secure boot and flash encryption on both the classic ESP32 and the C3 with
voltage-glitching equipment. With your board on their bench and time, a skilled
attacker can get the key. A Ledger is built to resist exactly that.

---

## Roadmap

1. **Probe:** do Phantom and Jupiter accept it? *(done)*
2. **Single key:** real Ed25519 key, approval, devnet. *(done)*
3. **CYD touchscreen:** see what you sign, press and hold, receipt. *(done)*
4. **Protect the seed:** PIN + encryption *(done)*, 24 recovery words and wipe after
   3 wrong PINs *(done)*. Later, a second key half from your bank card, read by an
   NFC reader on Sigly itself (no phone involved). Flash encryption last.
5. **Dashboard mode:** portfolio and prices over Wi-Fi, setup from your phone
   *(done: activity, market, heatmap, token charts, status light, setup options)*.
   The "≈ $" value on the sign screen *(done)*.
6. **More decoding:** token sends *(done)*; Jupiter swaps, exact in and exact out, between
   well-known or Jupiter-verified tokens *(done)*; other swaps are named by engine (DFlow) *(done)*, but their amounts can't
   be read offline.
7. **Hardening:** Bluetooth pairing confirmed on the screen (only your phone can
   connect) *(done)*, longer passphrases instead of a PIN, releases with checksums and GitHub build
   proofs *(done)*,
   reproducible builds, then secure boot and flash encryption.

---

## Licence

MIT, see `LICENSE`. Bundles Monocypher (`lib/monocypher`, CC0 / BSD-2-Clause) and the
Inter font (`src/fonts`, SIL Open Font Licence).
