#!/usr/bin/env python3
"""Keep and check proof of a post-quantum (ML-DSA-44, SIMD-0759) Solana transaction.

  pq_proof.py capture TXID [--rpc URL] [--out proof.json]   fetch the transaction and save a proof file
  pq_proof.py capture --tx-base64 FILE [--out proof.json]   same, from raw bytes you already hold
  pq_proof.py verify proof.json                             check it offline (no network, standard library only)

What a passing check shows: the public key in the transaction made a valid ML-DSA-44 signature over
exactly the message bytes in the transaction, with the address as context, and that address is the
typed-signer address of that key. It does NOT show that a Sigly made the signature (any software could),
and it does not show that the network accepted it; the saved slot, time and explorer screenshot
are the record of that, and only as long as that network's ledger is kept.
"""
import base64, hashlib, json, subprocess, sys
from mldsa44_verify import verify as mldsa_verify

DEFAULT_RPC = "https://edgenet.solana.com"
EXPLORER = "https://explorer.solana.com/tx/{}?cluster=custom&customUrl=https%3A%2F%2Fedgenet.solana.com"
ALPHABET = "123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz"
TYPED_SIG_LEN = 1 + 1 + 1312 + 2420  # scheme 01 | bump | public key | signature
TYPED_ML_DSA_44 = 1
P = 2**255 - 19
D_ED = -121665 * pow(121666, -1, P) % P


def b58(b):
    n, s = int.from_bytes(b, "big"), ""
    while n:
        n, r = divmod(n, 58)
        s = ALPHABET[r] + s
    return "1" * (len(b) - len(b.lstrip(b"\0"))) + s


def on_curve(h):
    y = int.from_bytes(h, "little") & ((1 << 255) - 1)
    if y >= P:
        return False
    num, den = (y * y - 1) % P, (D_ED * y * y + 1) % P
    x2 = num * pow(den, -1, P) % P
    return x2 == 0 or pow(x2, (P - 1) // 2, P) == 1


def typed_address(pk):
    """First bump from 255 down whose hash is off the Ed25519 curve (like a PDA)."""
    head = b"typed-signer" + bytes([TYPED_ML_DSA_44]) + hashlib.sha256(pk).digest()
    for bump in range(255, -1, -1):
        h = hashlib.sha256(head + bytes([bump]) + bytes(32) + b"ProgramDerivedAddress").digest()
        if not on_curve(h):
            return h, bump
    raise ValueError("no off-curve address")


def rpc(url, method, params):
    # curl rather than urllib: works wherever the system trust store does
    body = json.dumps({"jsonrpc": "2.0", "id": 1, "method": method, "params": params})
    out = subprocess.run(["curl", "-s", "-m", "30", "-X", "POST", url, "-H", "content-type: application/json", "-d", body],
                         capture_output=True, text=True, check=True).stdout
    r = json.loads(out)
    if "error" in r:
        raise SystemExit(f"{method}: {r['error']}")
    return r["result"]


def split_tx(tx):
    msg, typed = tx[:-TYPED_SIG_LEN], tx[-TYPED_SIG_LEN:]
    if typed[0] != TYPED_ML_DSA_44:
        raise SystemExit(f"signature scheme byte is {typed[0]}, expected 1 (ML-DSA-44)")
    return msg, typed[1], typed[2:2 + 1312], typed[2 + 1312:]


def capture(args):
    out = "proof.json"
    rpc_url = DEFAULT_RPC
    if "--out" in args:
        out = args[args.index("--out") + 1]
    if "--rpc" in args:
        rpc_url = args[args.index("--rpc") + 1]
    proof = {"format": "sigly-pq-proof/1", "rpc": rpc_url}
    if "--tx-base64" in args:
        tx = base64.b64decode(open(args[args.index("--tx-base64") + 1]).read().strip())
    else:
        txid = args[0]
        r = rpc(rpc_url, "getTransaction", [txid, {"encoding": "base64", "maxSupportedTransactionVersion": 2, "commitment": "finalized"}])
        if r is None:
            raise SystemExit("the node does not have that transaction (wrong id, or the ledger was wiped)")
        tx = base64.b64decode(r["transaction"][0])
        proof.update(txid=txid, slot=r["slot"], block_time=r.get("blockTime"), err=(r.get("meta") or {}).get("err"),
                     fee=(r.get("meta") or {}).get("fee"), explorer=EXPLORER.format(txid))
        proof["genesis_hash"] = rpc(rpc_url, "getGenesisHash", [])
        proof["node_version"] = rpc(rpc_url, "getVersion", [])
    msg, bump, pk, sig = split_tx(tx)
    addr, _ = typed_address(pk)
    proof.update(tx_base64=base64.b64encode(tx).decode(), address=b58(addr), bump=bump,
                 public_key_hex=pk.hex(), message_hex=msg.hex(), signature_hex=sig.hex(), tx_bytes=len(tx))
    json.dump(proof, open(out, "w"), indent=2)
    print(f"saved {out} ({len(tx)} transaction bytes, address {proof['address']})")
    print("now run:  python3 pq_proof.py verify", out)


def check(proof):
    tx = base64.b64decode(proof["tx_base64"])
    msg, bump, pk, sig = split_tx(tx)
    addr, true_bump = typed_address(pk)
    steps = []
    steps.append(("saved key, message and signature match the transaction bytes",
                  pk.hex() == proof["public_key_hex"] and msg.hex() == proof["message_hex"] and sig.hex() == proof["signature_hex"]))
    steps.append((f"address {b58(addr)} follows from the public key (bump {true_bump})",
                  b58(addr) == proof["address"] and bump == true_bump))
    # v2 transfer layout: 82 | 01 00 01 | mask(4) | blockhash(32) | 01 03 | payer(32) ...
    payer = msg[42:74] if msg[:1] == b"\x82" and msg[40:42] == b"\x01\x03" else None
    steps.append(("the paying account in the message is that address", payer == addr if payer is not None else None))
    steps.append(("ML-DSA-44 signature is valid over the message (context = address)", mldsa_verify(pk, msg, sig, addr)))
    return steps


def verify(path):
    proof = json.load(open(path))
    bad = False
    for text, ok in check(proof):
        mark = {True: "PASS", False: "FAIL", None: "skip (layout not recognised)"}[ok]
        bad |= ok is False
        print(f"  [{mark}] {text}")
    print("\nMETA:", {k: proof.get(k) for k in ("txid", "slot", "block_time", "genesis_hash") if proof.get(k) is not None})
    print("Result:", "INVALID" if bad else "this key signed exactly these message bytes (see the note at the top of this file for what that does not show)")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    a = sys.argv[1:]
    if len(a) >= 2 and a[0] == "capture":
        capture(a[1:])
    elif len(a) == 2 and a[0] == "verify":
        verify(a[1])
    else:
        sys.exit(__doc__)
