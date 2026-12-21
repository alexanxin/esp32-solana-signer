#!/usr/bin/env python3
"""Talk to a Sigly CYD over Bluetooth from a Mac, like a wallet does (Ledger BLE framing).

Used for the post-quantum hardware test (ML-DSA-44, SIMD-0759) on Solana's edgenet, and to
re-check that the old signers still work. Nothing here ever sends to mainnet.

  pip install bleak cryptography pyserial
  pq_ble.py info                      app version, config, Solana address 44'/501'/0'/0'
  pq_ble.py pq-key                    post-quantum public key, bump, address (E0 42)
  pq_ble.py pq-send [--airdrop] [--lamports N] [--to ADDR] [--runs N]
                                      sign a v2 SOL transfer on the CYD (E0 43) and send it to
                                      edgenet; --runs N signs N times (only the last is sent)
  pq_ble.py ed25519-test              E0 06 on a dummy transfer, checked against E0 05 (not sent)
  pq_ble.py falcon-test --verifier P  E0 41 on a dummy vault request, checked with E0 40's key
                                      by the Mac tool P ("pqverify", built from the firmware)

Options: --serial PORT also records the board's USB log (stats lines, timings) without
resetting it; --name NAME picks the board (default: any Sigly/Nano X service).
Every signature needs press-and-hold on the CYD screen.
"""
import argparse, asyncio, base64, hashlib, json, os, struct, subprocess, sys, tempfile, threading, time

from bleak import BleakClient, BleakScanner

SERVICE = "13d63400-2c97-0004-0000-4c6564676572"
NOTIFY = "13d63400-2c97-0004-0001-4c6564676572"
WRITE = "13d63400-2c97-0004-0002-4c6564676572"
RPC = "https://edgenet.solana.com"
EXPLORER = "https://explorer.solana.com/tx/{}?cluster=custom&customUrl=https%3A%2F%2Fedgenet.solana.com"
PATH_0 = [44, 501, 0, 0]

# ---------- Solana helpers ----------
AL = "123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz"
P = 2**255 - 19
D = (-121665 * pow(121666, P - 2, P)) % P


def b58(b):
    n = int.from_bytes(b, "big")
    s = ""
    while n:
        n, r = divmod(n, 58)
        s = AL[r] + s
    return "1" * (len(b) - len(b.lstrip(b"\0"))) + s


def unb58(s, size=32):
    n = 0
    for ch in s:
        n = n * 58 + AL.index(ch)
    raw = n.to_bytes((n.bit_length() + 7) // 8, "big") if n else b""
    raw = b"\0" * (len(s) - len(s.lstrip("1"))) + raw
    return raw.rjust(size, b"\0")


def on_curve(b):
    y = int.from_bytes(b, "little") & ((1 << 255) - 1)
    if y >= P:
        return False
    u, v = (y * y - 1) % P, (D * y * y + 1) % P
    x2 = u * pow(v, P - 2, P) % P
    return x2 == 0 and not (b[31] >> 7) or pow(x2, (P - 1) // 2, P) == 1


def typed_address(pk):
    for bump in range(255, -1, -1):
        h = hashlib.sha256(b"typed-signer" + b"\x01" + hashlib.sha256(pk).digest() + bytes([bump])
                           + bytes(32) + b"ProgramDerivedAddress").digest()
        if not on_curve(h):
            return h, bump
    raise SystemExit("no off-curve address")


def v2_transfer(payer, to, lamports, blockhash, cu=10_000, loaded=64 * 1024):
    """Unsigned v2 message: one System transfer, CU and loaded-data limits set (without them
    edgenet fails the transaction). Same bytes as the Rust reference (pq_send unsigned)."""
    keys = payer + to + bytes(32)
    m = bytes([0x82, 1, 0, 1]) + struct.pack("<I", 0b1100) + blockhash + bytes([1, 3]) + keys
    m += struct.pack("<II", cu, loaded)
    m += bytes([2, 2]) + struct.pack("<H", 12) + bytes([0, 1]) + struct.pack("<IQ", 2, lamports)
    return m


def legacy_transfer(payer, to, lamports):
    """A legacy transfer message with a zero blockhash: only for the Ed25519 re-test, never sent."""
    hdr = bytes([1, 0, 1, 3]) + payer + to + bytes(32) + bytes(32)
    return hdr + bytes([1, 2, 2, 0, 1, 12]) + struct.pack("<IQ", 2, lamports)


def rpc(method, params):
    body = json.dumps({"jsonrpc": "2.0", "id": 1, "method": method, "params": params})
    out = subprocess.check_output(["curl", "-s", "-m", "30", "-X", "POST", "-H",
                                   "content-type: application/json", "-d", body, RPC])
    return json.loads(out)


# ---------- the board's USB log (optional) ----------
class SerialLog:
    def __init__(self, port):
        import serial
        s = serial.Serial()
        s.port, s.baudrate, s.timeout = port, 115200, 0.2
        s.dtr = False  # set BEFORE open: a CH340 resets the ESP32 otherwise
        s.rts = False
        s.open()
        self.s, self.lines, self.stop = s, [], False
        threading.Thread(target=self.run, daemon=True).start()

    def run(self):
        buf = b""
        while not self.stop:
            buf += self.s.read(4096)
            while b"\n" in buf:
                line, buf = buf.split(b"\n", 1)
                self.lines.append((time.time(), line.decode(errors="ignore").rstrip()))

    def find(self, text, since=0):
        return [(t, l) for t, l in self.lines if t >= since and text in l]


# ---------- Ledger BLE transport ----------
class Ledger:
    def __init__(self, client):
        self.c, self.q, self.frame = client, asyncio.Queue(), 20

    async def start(self):
        await self.c.start_notify(NOTIFY, lambda _h, d: self.q.put_nowait(bytes(d)))
        await self.c.write_gatt_char(WRITE, bytes([0x08, 0, 0, 0, 0]), response=True)
        # the first write can start pairing: number check on the CYD and on the Mac, by hand
        ans = await asyncio.wait_for(self.q.get(), 60)
        if ans[0] == 0x08:
            self.frame = ans[5]

    async def exchange(self, apdu, timeout=60):
        seq, off = 0, 0
        while True:
            head = bytes([0x05]) + struct.pack(">H", seq) + (struct.pack(">H", len(apdu)) if seq == 0 else b"")
            take = apdu[off:off + self.frame - len(head)]
            await self.c.write_gatt_char(WRITE, head + take, response=True)
            off += len(take)
            seq += 1
            if off >= len(apdu):
                break
        out, need, seq = b"", None, 0
        while need is None or len(out) < need:
            f = await asyncio.wait_for(self.q.get(), timeout)
            if f[0] != 0x05 or struct.unpack(">H", f[1:3])[0] != seq:
                continue
            if seq == 0:
                need = struct.unpack(">H", f[3:5])[0]
                out += f[5:]
            else:
                out += f[3:]
            seq += 1
        return out[:-2], out[-2] << 8 | out[-1]


def apdu(ins, data=b"", p1=0, p2=0, cla=0xE0):
    return bytes([cla, ins, p1, p2, len(data)]) + data


def path_bytes(path):
    return bytes([len(path)]) + b"".join(struct.pack(">I", 0x80000000 | i) for i in path)


async def connect(name):
    print("looking for the board (Bluetooth)...")
    dev = await BleakScanner.find_device_by_filter(
        lambda d, ad: (SERVICE in [u.lower() for u in ad.service_uuids]) and (not name or (d.name or "") == name),
        timeout=20)
    if not dev:
        sys.exit("no Sigly found: is it in Signer mode and unlocked?")
    client = BleakClient(dev)
    await client.connect()
    led = Ledger(client)
    await led.start()
    print(f"connected to {dev.name} ({dev.address}), frame {led.frame} bytes")
    return client, led


def ok(sw, what):
    if sw != 0x9000:
        sys.exit(f"{what}: refused, status {sw:04x}")


async def pq_key(led):
    t = time.time()
    data, sw = await led.exchange(apdu(0x42))
    ok(sw, "E0 42")
    pk, bump, addr = data[:1312], data[1312], data[1313:1345]
    mine, mybump = typed_address(pk)
    assert (mine, mybump) == (addr, bump), "the board's address differs from the one worked out here"
    return pk, bump, addr, time.time() - t


async def pq_sign(led, msg, log):
    """E0 43 in parts of up to 255 bytes. Returns the 3,734-byte typed signature + timings."""
    parts = [msg[i:i + 255] for i in range(0, len(msg), 255)] or [b""]
    t0 = time.time()
    for i, part in enumerate(parts):
        p2 = (0x01 if i else 0) | (0x02 if i < len(parts) - 1 else 0)
        if i < len(parts) - 1:
            _, sw = await led.exchange(apdu(0x43, part, p2=p2))
            ok(sw, "E0 43 part")
    sent = time.time()
    print("message on the board: approve it on the screen (press and hold)...")
    data, sw = await led.exchange(apdu(0x43, parts[-1], p2=(0x01 if len(parts) > 1 else 0)), timeout=90)
    done = time.time()
    ok(sw, "E0 43")
    assert len(data) == 3734 and data[0] == 1, f"unexpected answer: {len(data)} bytes"
    t = {"message_to_board_s": sent - t0, "total_s": done - t0}
    if log:
        appr = log.find("approved", since=t0)
        stats = log.find("mldsa: keygen", since=t0)
        if appr:
            t["approved_to_signature_on_mac_s"] = done - appr[-1][0]
        if stats:
            t["board"] = stats[-1][1]
    return data, t


async def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("cmd", choices=["info", "pq-key", "pq-send", "ed25519-test", "falcon-test"])
    ap.add_argument("--name")
    ap.add_argument("--serial")
    ap.add_argument("--airdrop", action="store_true")
    ap.add_argument("--lamports", type=int, default=1_000_000)
    ap.add_argument("--to")
    ap.add_argument("--runs", type=int, default=1)
    ap.add_argument("--verifier")
    ap.add_argument("--out", default=tempfile.mkdtemp(prefix="sigly-pq-"))
    a = ap.parse_args()
    log = SerialLog(a.serial) if a.serial else None
    client, led = await connect(a.name)
    try:
        if a.cmd == "info":
            for name, cmd in [("app", apdu(0x01, cla=0xB0)), ("config", apdu(0x04)),
                              ("address 44'/501'/0'/0'", apdu(0x05, path_bytes(PATH_0)))]:
                t = time.time()
                data, sw = await led.exchange(cmd)
                shown = b58(data) if name.startswith("address") and sw == 0x9000 else data.hex()
                print(f"{name}: {sw:04x} {shown} ({(time.time() - t) * 1000:.0f} ms)")

        elif a.cmd == "pq-key":
            pk, bump, addr, dt = await pq_key(led)
            print(f"post-quantum address {b58(addr)} bump {bump}, public key {len(pk)} bytes, "
                  f"sha256 {hashlib.sha256(pk).hexdigest()} ({dt * 1000:.0f} ms)")
            if log:
                await asyncio.sleep(0.5)
                print("board:", (log.find("mldsa: keygen") or [(0, "?")])[-1][1])

        elif a.cmd == "pq-send":
            pk, bump, addr, _ = await pq_key(led)
            A = b58(addr)
            print("from (post-quantum):", A)
            if a.airdrop:
                print("airdrop:", rpc("requestAirdrop", [A, 1_000_000_000]).get("result"))
                time.sleep(15)
            print("balance:", rpc("getBalance", [A])["result"]["value"], "lamports")
            to = unb58(a.to) if a.to else hashlib.sha256(b"sigly pq edgenet test recipient").digest()
            if not a.to:  # a fixed throwaway recipient that is a valid (on-curve) key
                to = next(h for h in (hashlib.sha256(to + bytes([i])).digest() for i in range(256)) if on_curve(h))
            for run in range(a.runs):
                bh = unb58(rpc("getLatestBlockhash", [{"commitment": "finalized"}])["result"]["value"]["blockhash"])
                msg = v2_transfer(addr, to, a.lamports, bh)
                sig, t = await pq_sign(led, msg, log)
                print(f"run {run + 1}: {json.dumps(t)}")
                assert sig[1] == bump and sig[2:1314] == pk
                if a.verifier:
                    for n, b in [("pk", pk), ("msg", msg), ("ctx", addr), ("sig", sig[1314:])]:
                        open(os.path.join(a.out, n), "wb").write(b)
                    v = subprocess.run([a.verifier, "mldsa", *(os.path.join(a.out, n) for n in ["pk", "msg", "ctx", "sig"])],
                                       capture_output=True, text=True).stdout.strip()
                    print("  checked on the Mac:", v)
            tx = msg + sig
            print("transaction bytes:", len(tx), "to", b58(to))
            res = rpc("sendTransaction", [base64.b64encode(tx).decode(), {"encoding": "base64"}])
            print("send:", json.dumps(res)[:300])
            txid = res.get("result")
            if txid:
                for _ in range(40):
                    st = rpc("getSignatureStatuses", [[txid]])["result"]["value"][0]
                    if st and st.get("confirmationStatus") == "finalized":
                        print(f"FINALIZED slot {st['slot']} err {st.get('err')}")
                        break
                    time.sleep(2)
                print("explorer:", EXPLORER.format(txid))

        elif a.cmd == "ed25519-test":
            data, sw = await led.exchange(apdu(0x05, path_bytes(PATH_0)))
            ok(sw, "E0 05")
            from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PublicKey
            to = hashlib.sha256(b"sigly ed25519 re-test recipient").digest()
            msg = legacy_transfer(data, to, 1)  # zero blockhash: can never land
            body = bytes([1]) + path_bytes(PATH_0) + msg
            print("dummy transfer on the board (never sent): approve it on the screen...")
            t = time.time()
            sig, sw = await led.exchange(apdu(0x06, body, p2=0), timeout=90)
            ok(sw, "E0 06")
            Ed25519PublicKey.from_public_bytes(data).verify(sig, msg)  # raises if wrong
            print(f"Ed25519 OK: signature verifies for {b58(data)} ({time.time() - t:.1f} s incl. approval)")

        elif a.cmd == "falcon-test":
            t = time.time()
            pk, sw = await led.exchange(apdu(0x40), timeout=30)
            ok(sw, "E0 40")
            print(f"Falcon public key {len(pk)} bytes ({time.time() - t:.1f} s)")
            req = (b"fortress-spend" + hashlib.sha256(b"dummy vault").digest() + hashlib.sha256(b"dummy to").digest()
                   + struct.pack("<QQ", 1, 1))
            print("dummy vault request on the board (never sent): approve it on the screen...")
            t = time.time()
            sig, sw = await led.exchange(apdu(0x41, req), timeout=90)
            ok(sw, "E0 41")
            print(f"Falcon signature {len(sig)} bytes ({time.time() - t:.1f} s incl. approval)")
            if a.verifier:
                for n, b in [("fpk", pk), ("fmsg", req), ("fsig", sig)]:
                    open(os.path.join(a.out, n), "wb").write(b)
                v = subprocess.run([a.verifier, "falcon", *(os.path.join(a.out, n) for n in ["fpk", "fmsg", "fsig"])],
                                   capture_output=True, text=True).stdout.strip()
                print("checked on the Mac:", v)
    finally:
        await client.disconnect()
        if log:
            log.stop = True
            path = os.path.join(a.out, "board.log")
            open(path, "w").write("\n".join(f"{t:.3f} {l}" for t, l in log.lines))
            print("board log:", path)


if __name__ == "__main__":
    asyncio.run(main())
