<p align="center">
  <img src="docs/screens/sign-flow.png" alt="Sigly sign flow: review, hold, signing, receipt" width="100%">
</p>

# Sigly

<p align="center">
  <img src="docs/badges/network.svg" alt="Mainnet and devnet">
  <img src="docs/badges/board.svg" alt="ESP32 CYD">
  <img src="docs/badges/wallets.svg" alt="Phantom, Jupiter and Solflare">
</p>

**A Solana hardware wallet you can own for the price of a sandwich.**

Sigly turns a cheap ESP32 touchscreen board into a hardware wallet for Solana. Your
key lives on the board, never on your phone. When your wallet app wants to send
something, Sigly shows you exactly what it is, and nothing is signed until you press
and hold your thumb on the screen.

It works with the wallets you already use: **Phantom**, **Jupiter Mobile** and **Solflare** connect
to it over Bluetooth, just like they would to a hardware wallet.

> **Not technical?** I can buy a board, put Sigly on it and mail it to you for a small
> fee (board, postage and a little for my time). Email
> [aleksandar@lll.mk](mailto:aleksandar@lll.mk) with your country and I'll reply with
> a price. Every board is tested before posting and arrives empty: you create your own
> recovery words on the device, so I never see them.

---

## Status: beta

**Sigly works on mainnet and devnet, and is still in beta. On mainnet, keep only
amounts you could afford to lose on it for now.** The final protection of the board's memory is not
switched on yet. Until it is, someone who steals the board has a better chance of
breaking your PIN than they would with a finished product.

---

## What it does

### See what you sign

<p align="center">
  <img src="docs/screens/swap.png" alt="A Jupiter swap on the sign screen, and the receipt" width="70%">
</p>

- **Sends of SOL and tokens:** the amount, the token and the full recipient address,
  with the start and end highlighted so you can compare them at a glance.
- **Swaps on Jupiter:** what you give, the least you will get back, slippage and fees.
  Swaps Sigly can't fully read say so plainly instead of guessing.
- **The value in dollars or euros** under the amount, to catch a wrong zero.
- **Red flags in red:** anything that would let someone else take control of your
  tokens or accounts later, or a fee that is far too high.
- **Unknown transactions are blocked by default.** You can switch them on in Settings
  when you need them, with a clear warning and a longer hold.

<p align="center">
  <img src="docs/screens/red-flags.png" alt="Unknown transaction blocked, red flags, very high fee" width="100%">
</p>

### Press and hold to approve

A tap is not enough. You hold the button while a ring fills. Let go early and nothing
is signed. After signing you get a receipt with what went out.

### Your phone, and only your phone

The first time a phone connects, Sigly and the phone each show a 6-digit code. Tap
Pair only if they match. A stranger's phone nearby gets nowhere.

<p align="center">
  <img src="docs/screens/pair.png" alt="Pair this phone? with a 6-digit code" width="30%">
</p>

### PIN and 24 recovery words

<p align="center">
  <img src="docs/screens/pin.png" alt="Choose a PIN, enter PIN, wrong PIN" width="100%">
</p>

<p align="center">
  <img src="docs/screens/recovery-words.png" alt="Write down the words, check them, restore" width="100%">
</p>

- Your wallet is locked with a PIN of 6 or more characters (PINs of 4 or 5 made with
  older firmware still work). **3 wrong PINs erase the board**, and your words
  bring the wallet back.
- A new wallet gets **24 recovery words**, shown once. Sigly then checks that you wrote
  them down correctly.
- The words are the standard kind, so they also work in Phantom, Solflare or a Ledger.
- Restoring is easy: a keyboard that only lets you type real words.
- Sigly locks itself after a few minutes without a touch (1, 2, 5 or 10, your choice).

### Two modes: Signer and Dashboard

One board, two jobs, never at the same time:

- **Signer:** Bluetooth only. The only mode that ever unlocks your wallet.
- **Dashboard:** Wi-Fi only, wallet stays locked. Your portfolio on your desk.

Switching modes restarts the board, on purpose: the part that talks to the internet
and the part that holds your key never run together.

### The Dashboard

<p align="center">
  <img src="docs/screens/dashboard.png" alt="Home, all tokens, Activity and Market" width="100%">
</p>

- **Home:** your net worth, 24h change and every token you hold.
- **Activity:** your latest transactions: received, sent, swapped.
- **Market:** 6 coins you choose, plus a heatmap of your portfolio.
- **Token detail:** price, 24h move and a 1D / 1W / 1M chart.
- **Receive:** your address as a QR code.
- **Status light:** the LED on the back glows when your portfolio is up or down,
  flashes on a new transaction, and shows when a phone is waiting for you to sign.
- **Mainnet or devnet**, dollars or euros, and hide small balances.
- **Setup from your phone:** Sigly opens its own Wi-Fi, you join it and pick your
  network on a simple page. No account, no sign-up.

<p align="center">
  <img src="docs/screens/token-detail.png" alt="Token detail with a price chart" width="100%">
</p>

### Meet people at events

Add your X handle and Sigly shows a "Follow me on X" page with a QR code to your
profile, with your photo if you add one.

<p align="center">
  <img src="docs/screens/x-profile.png" alt="Follow me on X page with QR code" width="80%">
</p>

---

## What you need

| Board | Approve with | Status |
|---|---|---|
| Cheap Yellow Display (ESP32, 2.8" touchscreen, ~$10) | Read the screen, press and hold | Working |
| ESP32-C3 SuperMini (no screen) | BOOT button | Planned |

The board used for development is [this one on Temu](https://share.temu.com/XUkkYBght1B).

> **The C3 has no screen, so it can't show you what you sign.** It still keeps the key
> off your phone, but use it only for small amounts.

**Pairing a phone with the C3:** hold BOOT for about 3 seconds, then connect from your
wallet app within 60 seconds. Outside that window new phones are refused; paired phones
reconnect as usual. If an attempt was refused, choose "forget device" on the phone before
trying again. The C3 can't compare codes, so pair when nobody else is nearby.

**Starting over on the C3:** hold BOOT for 10 seconds until the blue light blinks fast,
let go, then press once within 10 seconds. This erases the key and every paired phone, and
the board comes back with no wallet and a new address. Then run the USB setup below for a
new wallet. If this C3 was set up with the USB setup, your 24 words bring the wallet back
(import them in Phantom, Solflare or a CYD Sigly). A C3 from older firmware has no words, so
**move your funds first**. Then choose "forget device" on your phone and pair again.

**First-time setup of a C3 (24 recovery words over the USB cable):** a new or freshly erased C3
has no wallet. With only the C3 plugged in, run
`pip install pyserial` and `python3 scripts/c3_setup.py <port>`, press BOOT when asked, write the
24 words on paper, and type back three of them when asked. The words travel only over the cable
(no Wi-Fi, no Bluetooth), are shown once, and nothing is saved until you pass the check. Run it
with nobody looking at your screen; the script clears the screen at the end.

## Install

Download the firmware from this repository's **Releases** page only. Each release
comes with checksums and a GitHub build proof, so you can check that nobody changed
the file. Then flash it to the board over USB. Or email me and I'll send you a board
that's ready to go.

**Never install a Sigly firmware someone sends you**, and don't buy a board that comes
"with Sigly on it" from a stranger. A fake Sigly could look the same and steal your
words.

---

## Honest about security

Sigly sits between a phone wallet (key on the phone) and a Ledger (key in a special
secure chip).

- **A hacked phone** can't read your key and can't sign without your thumb on Sigly.
  Always check the address on Sigly's screen against where it came from, not against
  your phone.
- **A lost board** is protected by your PIN, but not yet as strongly as it will be.
  Move your funds with your recovery words if it goes missing.
- **Flash encryption is not on yet.** Someone with a stolen board can copy its flash and
  guess the PIN offline, on their own computer, where the 3-try erase doesn't apply. Use a
  long PIN, and until flash encryption is on, keep only small amounts on Sigly.
- **A lab with special equipment** can get the key out of any ordinary chip, and the
  ESP32 is an ordinary chip. A Ledger is built to resist that. Sigly is not trying to
  beat it there: it's a wallet you actually look at every day.

---

## Scope

- **What Sigly reads.** SOL sends, checked token sends (SPL Token and Token-2022) and
  Jupiter swaps are shown on the screen. Token sends with a transfer hook or a multisig
  are not read. What Sigly can't read is flagged, and unknown transactions are blocked
  unless you switch them on.
- **Token rules.** Signing with Sigly doesn't change what is already set on a token. A
  delegate, a freeze authority or a Token-2022 extension keeps the powers the token
  program gives it.
- **Signatures.** Everyday transactions are signed with Ed25519, Solana's own signature,
  so they are not quantum-safe.
- **Fortress, the post-quantum vault.** Experimental, devnet only and not audited. It
  holds SOL only. To spend, or to change the vault's rules, it asks for a Falcon-512
  signature (NIST security category 1; its standard, FIPS 206, is not final yet), made
  and approved on Sigly, on top of Ed25519. A rescue to your backup vault uses a
  hash-based (Winternitz) paper key instead. Fees and consensus stay on Ed25519.

---

## Roadmap

- Done: real signing, touchscreen, PIN, recovery words, Dashboard, token sends,
  Jupiter swaps, phone pairing, checked releases.
- Next: a second key half from your bank card, read by Sigly itself.
- Then: full protection of the board's memory, and the screenless C3 version.

---

## Donations

To support Sigly's development, send SOL or tokens on Solana mainnet to:

`soLANabAaNW6vwSUQaEF1dL7x6wmrCq2Mx97fiYsZHs`

---

## Licence

All rights reserved, see `LICENSE`. Not affiliated with Ledger, Phantom, Jupiter or Solflare.
