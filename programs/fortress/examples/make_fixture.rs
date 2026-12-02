//! Makes a test case for the devnet measurement: a fresh Falcon-512 key pair, a message and
//! its signature, written as the body of a signature buffer (see src/buffer.rs), so the client
//! uploads it byte for byte.  Run: cargo run --release --example make_fixture
#[allow(dead_code)]
#[path = "../src/buffer.rs"]
mod buffer;
#[allow(dead_code)]
#[path = "../src/falcon.rs"]
mod falcon;
use pqcrypto_traits::sign::{DetachedSignature, PublicKey};

fn main() {
    // Standard Falcon-512 (PQClean), the same format Sigly will sign in.
    let (pk, sk) = pqcrypto_falcon::falcon512::keypair();
    let vk = pk.as_bytes().to_vec();
    // About the size of the real signed message (program, vault, action, destination,
    // amount, slot), so the hashing cost is realistic.
    let msg = [0x5Au8; 120];
    let s = pqcrypto_falcon::falcon512::detached_sign(&msg, &sk);
    let mut sig = vec![0u8; 666]; // compressed, padded with zeros
    sig[..s.as_bytes().len()].copy_from_slice(s.as_bytes());
    assert!(falcon::verify(&vk, &sig, &msg));

    let mut body = vec![0u8; buffer::SIZE - buffer::MSG_LEN];
    body[0..2].copy_from_slice(&(msg.len() as u16).to_le_bytes());
    let k = buffer::PUBKEY - buffer::MSG_LEN;
    body[k..k + vk.len()].copy_from_slice(&vk);
    let s = buffer::SIG - buffer::MSG_LEN;
    body[s..s + sig.len()].copy_from_slice(&sig);
    let m = buffer::MSG - buffer::MSG_LEN;
    body[m..m + msg.len()].copy_from_slice(&msg);
    std::fs::write("client/fixture.bin", &body).unwrap();
    println!("wrote client/fixture.bin ({} bytes): key 897 + signature 666 + message 120", body.len());
}
