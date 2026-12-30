# Post-quantum transaction proof

A Solana transaction ID only points into a ledger. Edgenet is a test chain and gets reset, and after the
reset the old links led nowhere. This folder keeps the signed transaction itself.

- `edgenet-2026-12-30.json`: the 3,898 signed bytes of a Sigly ML-DSA-44 transfer (slot 3,118,704, genesis hash
  `AE5oKD8UMTERYvmqBFaUepp6YFXUHzaeZfsxm4swKqFC`), the public key, address and signature, and the explorer link.
- `pq_proof.py` and `mldsa44_verify.py`: standard library only, offline.

```
python3 pq_proof.py verify edgenet-2026-12-30.json
```

It checks that the saved parts match the transaction, that the address follows from the public key, that the payer
is that address, and that the ML-DSA-44 signature (context = address) is valid over the message.

**What this shows:** this key signed exactly these bytes.
**What it does not show:** that a Sigly made the signature (software could), or that the network accepted the
transaction. For that, the slot, time and explorer page are the record, and only until the next reset.

`pq_proof.py capture TXID` saves a new proof file from a node while it still has the transaction. `mldsa44_verify.py`
is written to be read, not fast, and was checked against signatures from mldsa-native (valid ones pass; a changed
message, wrong context or flipped bit fail).
