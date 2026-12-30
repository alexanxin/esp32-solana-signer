# Post-quantum signing (ML-DSA-44, SIMD-0759) on the CYD

An extra on top of everything Sigly already does: Ed25519 (Ledger protocol), Falcon (Fortress
vault), PIN vault, 3 wallet slots and BIP39 passphrase work as before.

Solana's draft SIMD-0759 adds "typed signers": an account whose address comes from an ML-DSA-44
(FIPS 204) public key and whose transactions carry a post-quantum signature. Only Solana's
**edgenet** test cluster accepts them today (v2 transactions). Not on mainnet.

## The key: from your recovery words, no second backup

| Step | What |
|---|---|
| wallet seed | the unlocked slot's 64-byte BIP39 seed (your 24 words + passphrase, if any) |
| seed32 | SLIP-10 Ed25519 key at **m/44'/501'/0'/0'/759'** |
| xi | sha256("solana-ml-dsa-44-key-derive-v1" &#124;&#124; seed32) (SIMD-0759) |
| key pair | ML-DSA.KeyGen_internal(xi) (FIPS 204) |
| address | sha256("typed-signer" &#124;&#124; 0x01 &#124;&#124; sha256(pk) &#124;&#124; bump &#124;&#124; 32 zero bytes &#124;&#124; "ProgramDerivedAddress"), bump 255 down, first off the Ed25519 curve |

SIMD-0759 takes a 32-byte seed but does not say where a wallet gets it (open question in the
draft). Sigly picks its own SLIP-10 path (759 = the SIMD number):

- each wallet slot and each passphrase gives its own post-quantum key, all restorable from the words;
- it is not the normal Solana key (44'/501'/0'/0'), so exporting that key from Phantom does not
  give away the post-quantum key;
- any tool that does SLIP-10 can rebuild it.

The key is made again for every request and wiped right after; a locked Sigly cannot make it.

### Test vector (the public BIP39 test phrase only, never real funds)

Input: the standard public test mnemonic (eleven times "abandon", then "about"), no
passphrase; its BIP39 seed starts `5eb00bbddcf06908` (the `kTestSeed` of the unit tests).

```
seed32     0f95ede8d2c996ba6a9568435e0d2798b15038c91c7bcdaf2661bec9dbbe25f4
xi         9c6594b526ba21b63a7c9c0438c0ce6bb43ef299edce00bceea4e0a2597aa42d
sha256(pk) 7a976d1036111b79a0ccb75ad385e33ed5b6e7ea8627a58a8c2929a635e9af74
address    9p5aCeWu5kbPpKeK5rzMgMc7ysYNA56QgK7f9pce1EVm (bump 254)
```

Checked three ways: Python (BIP39 + SLIP-10), the Rust reference (blueshift-gg/solana-sdk rev
68650ae, `MlDsa44Keypair::from_seed(seed32)`), and the firmware's own code (`test/test_mldsa`).

## Second recipe (option): the pq-key-registry key

Settings → **Post-quantum key** picks which recipe makes the key. **Sigly** (above) is the
default. **Registry** makes the same key as the
[pq-key-registry](https://github.com/solana-program/pq-key-registry) code: from the same
words, Sigly makes the key that their `derive.rs` makes from the main account's seed. Pinned from
`clients/keys/src/derive.rs` (`WalletSeed::keygen_seed`) at commit `c9fedb9`, 2026-12-21; the
recipe is the same at `2230e07`.

| Step | What |
|---|---|
| wallet | SLIP-10 Ed25519 key at **m/44'/501'/0'/0'**: the main Solana account's 32-byte seed (the first half of a Solana keypair file) |
| PRK | HKDF-Extract: HMAC-SHA256(salt = tag("solana-pq-key-registry/v1/master"), wallet) |
| xi | HKDF-Expand(PRK, info = tag("solana-pq-key-registry/v1/keygen") &#124;&#124; `01 01`, L = 32): HMAC-SHA256(PRK, info &#124;&#124; 0x01) |
| key pair | ML-DSA.KeyGen_internal(xi): xi goes in as is, no extra sha256 |
| address | the same typed-signer address as above, from the public key |

`tag(t)` = one length byte, then `t` (both tags are 32 bytes, so `0x20`). `01 01` is the scheme
id of ML-DSA-44, 0x0101, as a little-endian u16.

**The trade-off.** The registry key comes from the main account's key. Anyone who has that key
can make the post-quantum key too: an "export private key" in Phantom, Solflare or any other
wallet, a keypair file on a laptop, a leaked backup of that one key. With the Sigly recipe that
export gives nothing away, because the post-quantum key sits on its own path (759'). Pick
Registry only if you need the registry tools to make the same key, and never export this
wallet's main key.

Other things to know:

- The two recipes give different keys, so **different post-quantum addresses**. Switching does
  not move coins: what sits at the other address stays there, and switching back reaches it.
- The setting is one for the whole board, not one per wallet slot. A per-slot value in flash
  would show which slots are in use.
- It is saved in flash (`ui` / `pqrecipe`, 0 = Sigly, 1 = Registry) and read at boot. The C3
  has no screen to change it and always uses the default unless that value is set.
- Changing it while a wallet waits between E0 42 and E0 43 makes E0 43 refuse the message: its
  fee payer is the old address.

### Test vector, registry recipe (the same public test phrase)

```
wallet     37df573b3ac4ad5b522e064e25b63ea16bcbe79d449e81a0268d1047948bb445
           (main account HAgk14JpMQLgt6rVgv7cBQFJWFto5Dqxi472uT3DKpqk)
xi         83dafc82a3a092092140c37bfec9c33c76c51a7107335ef25a25753eb87e880c
sha256(pk) f3a83cc9abc7795d49bafc3b31059142369eaa5b52f57abd379d4c7b99d0cf98
address    HCDKcvuoJhLb2DyowXAn22emRBSsnnFEkmf7fzr8Rcn5 (bump 255)
```

Checked against: the registry's own Rust code at `c9fedb9` (`WalletSeed::new(wallet)
.keygen_seed(MlDsa44)`, then `RustCryptoBackend::keypair_from_seed`), which gives the xi and
sha256(pk) above; Python (`hmac`/`hashlib`) for the HKDF and the address; and the firmware
(`test/test_mldsa`). The firmware also passes the registry's own pinned vector
(`WalletSeed::new([7; 32])` → xi `08b6f1f2…c68f`) and RFC 5869 test case 1.

## Commands (our own, CLA E0; the Ledger Solana app has nothing at 0x42/0x43)

- **E0 42**: answer = public key (1,312) | bump (1) | address (32).
- **E0 43**: sign a v2 message (version byte 0x82). Sent in parts like E0 06: P2 0x02 = more
  parts follow, 0x01 = a later part; no path (the key is the slot's own). Answer = the 3,734-byte
  typed signature `0x01 | bump | public key | signature`; the transaction is the message followed
  by it. Up to 4,458 bytes of message (8,192 minus one typed signature).

Before asking you, Sigly works out its own address and refuses any message whose fee payer is not
that address (the phone never tells Sigly which address it is), and anything that is not a plain
SOL transfer (no blind signing for this key, whatever the "Unknown transactions" switch says).
The screen shows the transfer (amount, recipient by groups, press and hold). On the C3 (no
screen) E0 42 works but E0 43 is always refused: nothing there to show the transfer on.
The signature uses the address as FIPS 204 context, as edgenet requires.

Why the whole message is kept (not mldsa-native's external-mu, which could hash it in pieces):
the screen has to read the whole message anyway, and 4.4 KB of heap for the moment of signing
is affordable. Memory: the message, the 3.7 KB answer, the 2.5 KB secret key and a 24 KB helper
stack are borrowed only while a request runs.

## Try it on edgenet

`scripts/pq_ble.py` talks to the CYD over Bluetooth like a wallet does (needs `pip install bleak
cryptography pyserial`; on macOS run it from a terminal app that has Bluetooth permission):

```
python3 scripts/pq_ble.py pq-key
python3 scripts/pq_ble.py pq-send --airdrop          # sign a 0.001 SOL transfer, send to edgenet
python3 scripts/pq_ble.py ed25519-test               # re-checks (dummy, never sent)
python3 scripts/pq_ble.py falcon-test --verifier ./pqverify
```

Edgenet's transactions also need a compute-unit limit and a loaded-accounts-data limit in the
v2 config (left empty they mean zero, and the transfer fails); the script sets both.

## Measured on the CYD (2026-12-21)

Classic ESP32 at 240 MHz, no PSRAM. Signed over Bluetooth, each request approved on the screen.

| | |
|---|---|
| Keygen (on every request) | 96–102 ms |
| Sign, 5 runs | 302 / 65 / 36 / 62 / 63 ms (ML-DSA's rejection sampling makes it vary) |
| Peak stack of the ML-DSA task | 12,448 B of 24,576 |
| Free heap while signing | 92 KB |
| Firmware size | 1,891,696 B, about 24 KB more than without ML-DSA |
| E0 42 round trip over BLE | 333 ms |

First edgenet transaction signed by the CYD (21 December 2026): `12a30c59d4daa2b7f4722290f73a4414db2a8411e7d0c1d586e580eb4c403990` (3,898 bytes, slot 1,814,980). Edgenet was reset afterwards and that chain, with this transaction, no longer exists.

Re-signed on the new edgenet chain on 30 December 2026: `8dba7de662d62c4ab1f935e1640ccd9f855d0998ddfdf265ae01f559dca0b60f` (3,898 bytes, finalized at slot 3,118,704; edgenet may be reset again). Because a transaction ID only points into a ledger, the full signed bytes are kept in [docs/pq-proof](pq-proof/) and can be checked offline: `python3 pq_proof.py verify edgenet-2026-12-30.json`. That shows this key signed exactly these message bytes. It does not show that a Sigly made the signature, or that the network accepted it.
Ed25519 (Ledger protocol) and Falcon (E0 40/41) were re-tested on the same board and still verify.

### Bluetooth: send big answers frame by frame

An E0 43 answer is 15 frames. NimBLE's `notify()` without arguments only marks the value as changed. The stack reads it later, so a following `setValue()` overwrote frames that were not sent yet. `bleTransportSend` therefore sends each frame with `notify(frame, len)`, which copies it at once, and retries while the send buffers are full.

### Serial on macOS

Opening the CYD's USB serial port resets the board. To read its log during a test, open the port once and keep it open; do not use `pq_ble.py --serial` on a board you have just unlocked.
