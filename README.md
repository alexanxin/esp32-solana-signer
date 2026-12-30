<p align="center">
  <img src="docs/screens/sign-flow.png" alt="Sigly sign flow: review, hold, signing, receipt" width="100%">
</p>

# Sigly

<p align="center">
  <img src="docs/badges/network.svg" alt="Mainnet and devnet">
  <img src="docs/badges/board.svg" alt="ESP32 CYD">
  <img src="docs/badges/wallets.svg" alt="Phantom, Jupiter and Solflare">
</p>

**An open-source Solana hardware wallet you can own for the price of a sandwich.**

Website: <https://sigly.lll.mk/>

Sigly turns a cheap ESP32 touchscreen board into a hardware wallet for Solana. Your
key lives on the board, never on your phone. When your wallet app wants to send
something, Sigly shows you exactly what it is, and nothing is signed until you press
and hold your thumb on the screen.

It works with the wallets you already use: **Phantom**, **Jupiter Mobile** and **Solflare** connect
to it over Bluetooth, just like they would to a hardware wallet.

**Post-quantum signing on real hardware.** Sigly also signs with **ML-DSA-44**
(FIPS 204, formerly CRYSTALS-Dilithium), the post-quantum signature in Solana's
SIMD-0759 typed-signer proposal. On 21 December 2026 a Sigly board signed a Solana
v2 transaction with ML-DSA-44, approved on its screen, and Solana's Edgenet finalized
it. Edgenet was later reset and the 21 December transaction is gone, so on 30 December a Sigly signed a new one
([transaction](https://explorer.solana.com/tx/8dba7de662d62c4ab1f935e1640ccd9f855d0998ddfdf265ae01f559dca0b60f?cluster=custom&customUrl=https%3A%2F%2Fedgenet.solana.com), edgenet, may be reset). The full signed bytes and an offline check are in
[docs/pq-proof](docs/pq-proof). Details in
[Post-quantum signing](#post-quantum-signing-ml-dsa-44-and-falcon-512).

> **Not technical?** Setting it up yourself is the safest way, because then nobody else
> ever touches your board. If you get stuck, email
> [aleksandar@lll.mk](mailto:aleksandar@lll.mk) and I'll help you through it. I never
> handle your board, and I will never ask for your PIN or your recovery words.

---

## Status: beta

**Sigly works on mainnet and devnet, and is still in beta. On mainnet, keep only
amounts you could afford to lose on it, on either board.** A new board has no protection
for its memory (see [Honest about security](#honest-about-security)), and no outside
security review has been done.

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
  <img src="docs/screens/pin.png" alt="Full keyboard: digits, lowercase, capitals with the eye button, symbols, enter PIN, wrong PIN" width="100%">
</p>

<p align="center">
  <img src="docs/screens/recovery-words.png" alt="Write down the words, check them, restore" width="100%">
</p>

- Your wallet is locked with a PIN of 6 to 64 characters, typed on a full keyboard:
  digits, letters, capitals, symbols and spaces. A long phrase works as a PIN. The digit
  keys move around each time, and an eye button lets you check what you typed (PINs of 4 or
  5 made with older firmware still work). **3 wrong PINs erase the board**, and your words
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

## Post-quantum signing (ML-DSA-44 and Falcon-512)

Quantum computers would break Ed25519, the signature every Solana wallet uses today.
Solana is preparing post-quantum signatures, and Sigly already makes them on the board:

- **ML-DSA-44 (FIPS 204, SIMD-0759 typed signer).** Your post-quantum key comes from
  the same 24 recovery words, on its own path (`m/44'/501'/0'/0'/759'`), so there is
  no second backup. The secret key is in memory only while one signature is made, then
  it is wiped. Every post-quantum send is shown on the screen and needs a press and
  hold, like any other send.
- **Falcon-512 (FIPS 206 draft)** for the Fortress vault, see [Scope](#scope).

Measured on the board (classic ESP32 at 240 MHz, no PSRAM):

| | |
|---|---|
| Signing | usually about 60 ms, at most 302 ms in our runs |
| Making the key from your recovery words | about 100 ms |
| Memory | about 12 KB of stack; 92 KB of heap still free |
| Firmware size | about 24 KB more |
| Signed transaction | 3,898 bytes, 1 ML-DSA-44 signer |

The first post-quantum transaction signed by Sigly is
[finalized on Edgenet](https://explorer.solana.com/tx/8dba7de662d62c4ab1f935e1640ccd9f855d0998ddfdf265ae01f559dca0b60f?cluster=custom&customUrl=https%3A%2F%2Fedgenet.solana.com) (a test chain that may be reset; the signed bytes and an offline check are in [docs/pq-proof](docs/pq-proof)).
How it works, the test vector and how to try it yourself:
[docs/post-quantum.md](docs/post-quantum.md).

**Test networks only for now.** Solana mainnet does not accept ML-DSA signatures yet,
so this is for Edgenet. The screenless C3 board refuses post-quantum signing, because
it cannot show you what you sign.

---

## What you need

| Board | Approve with | Status |
|---|---|---|
| Cheap Yellow Display ESP32-2432S024R (2.4" resistive touchscreen, ~$10) | Read the screen, press and hold | Working |
| Sigly Mini: ESP32-C3 SuperMini (no screen) | BOOT button | Working, at your own risk (you sign blindly) |

Buy the resistive version, ESP32-2432S024**R**. The `C` version has a capacitive touch chip that this firmware does not read, and the `N` version has no touch.

The board used for development is [this one on Temu](https://www.temu.com/goods.html?goods_id=606642737410318&sku_id=115015063470562) (ESP32-2432S024R, resistive touch; the capacitive version will not work). The ESP32-C3 board for Sigly Mini is [here](https://www.temu.com/goods.html?goods_id=601101259583765&sku_id=17598970728567). We don't sell boards or earn from these links.

> **Use the Sigly Mini (the C3 board) at your own risk: you sign transactions blindly.** It has no screen, so you
> can't see the amount or the recipient on the board. You press BOOT and have to trust what
> your phone shows. The CYD shows both on its own screen, so a hacked phone can't fool you.
> Two smaller things: at setup the 24 recovery words pass through your computer's screen,
> and someone with lab equipment can attack the C3 chip more easily. The C3 still keeps the
> key off your phone. The CYD's screen helps you check what you sign, but keep small amounts on both boards. Details in [the C3 guide](docs/c3.md).

**Sigly Mini** (Sigly on the ESP32-C3 board). It pairs with Phantom, Jupiter Mobile and Solflare like the CYD does.
You approve a transaction by pressing the BOOT button, and a new wallet gets 24 recovery words
over the USB cable. It locks with a passphrase and erases itself after 5 wrong tries (firmware v0.6.0 and newer);
the [Tally](https://tally.lll.mk) app can unlock it for you. **Full guide: [how to flash and use the Sigly Mini](docs/c3.md).**

## Install

Download the firmware from this repository's **Releases** page only. Each release
comes with checksums and a GitHub build proof, so you can check that nobody changed
the file. Then flash it to the board over USB (the C3 has [its own step-by-step guide](docs/c3.md)). Stuck? Email
[aleksandar@lll.mk](mailto:aleksandar@lll.mk) and I'll help you through it.

**Never install a Sigly firmware someone sends you**, and don't buy a board that comes
"with Sigly on it" from anyone, me included. A fake Sigly could look the same and steal
your words. Set up your own board, so you are the only one who ever touches it.

---

## Honest about security

Sigly sits between a phone wallet (key on the phone) and a Ledger (key in a special
secure chip). No outside security review has been done. Keep small amounts on either board.

- **The screen (Sigly).** It shows SOL sends, token sends and Jupiter swaps on its own screen,
  so you can check the amount and address there instead of trusting your phone. Anything it
  can't read (other swaps, token approvals, sign-in messages) is blocked by default. If you
  switch on "Unknown transactions", you sign those after a 3 second hold, without seeing the
  details, and a hacked phone could dress a drain up as a swap.
- **No screen (Sigly Mini).** You can't check what you sign on the board; you trust your
  phone's screen. At setup the 24 recovery words pass through your computer.
- **A lost or stolen board.** Your PIN (Sigly, 6 to 64 characters) or passphrase (Sigly Mini,
  8 to 64) locks the wallet. Wrong tries erase the board (3 on Sigly, 5 on the Mini). But a
  new board has **no memory protection**: a thief can copy its memory to a computer and
  guess your PIN there, as often as they like, and the wipe doesn't apply. Think of a
  thief who photocopies your locked diary and tries keys at home, where no alarm goes off.
  The defence is a long PIN or passphrase. You type it once, then the board stays open until
  its auto-lock time passes (1, 2, 5 or 10 minutes; Sigly's default is 2 without a touch,
  the Mini's is 5 after your last signature). It is not typed for every signature.
- **A Mini made before v0.6.0** has no passphrase and is an open wallet. Write down and
  check your 24 words, note your address, update with an official release, set a passphrase,
  and check the address is the same before you add funds.
- **Turning on memory protection (flash encryption) is possible but one-way.** It can't be
  undone, and a protected board can no longer be updated from the web install page. Even
  then, USB/JTAG stays open and secure boot is off, so it raises the bar for a thief and
  is not Ledger-grade. A guide is planned. Read it before you do it.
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
  so they are not quantum-safe. Post-quantum ML-DSA-44 signing works on test networks
  (Edgenet) until Solana mainnet accepts it.
- **Fortress, the post-quantum vault.** Experimental, devnet only and not audited. It
  holds SOL only. To spend, or to change the vault's rules, it asks for a Falcon-512
  signature (NIST security category 1; its standard, FIPS 206, is not final yet), made
  and approved on Sigly, on top of Ed25519. A rescue to your backup vault uses a
  hash-based (Winternitz) paper key instead. Fees and consensus stay on Ed25519.

---

## Roadmap

- Done: real signing, touchscreen, PIN, recovery words, Dashboard, token sends,
  Jupiter swaps, phone pairing, checked releases, post-quantum signing with ML-DSA-44
  (Edgenet, v0.5.0) and Falcon-512, and the passphrase lock for Sigly Mini (v0.6.0).
  The Tally phone app unlocks the Mini and has a post-quantum send preview (Edgenet only).
- Next: a second key half from your bank card, read by Sigly itself.
- Then: a guide for turning on memory protection (one-way, for people who like to experiment).

---

## Donations

To support Sigly's development, send SOL or tokens on Solana mainnet to:

`soLANabAaNW6vwSUQaEF1dL7x6wmrCq2Mx97fiYsZHs`

---

## Licence

Open source under the [Apache License 2.0](LICENSE). Bundled libraries in `lib/` keep
their own licences. Not affiliated with Ledger, Phantom, Jupiter or Solflare.
