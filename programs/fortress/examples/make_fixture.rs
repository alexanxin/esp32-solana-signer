//! Makes a test case for the devnet measurement: a fresh Falcon-512 key pair, a message and
//! its signature, written as the body of a signature buffer (see src/buffer.rs), so the client
//! uploads it byte for byte.  Run: cargo run --release --example make_fixture
use fn_dsa::{
    sign_key_size, signature_size, vrfy_key_size, KeyPairGenerator, KeyPairGeneratorStandard,
    SigningKey, SigningKeyStandard, DOMAIN_NONE, FN_DSA_LOGN_512, HASH_ID_RAW,
};
use fortress::buffer;
use rand_core::OsRng;

fn main() {
    let mut kg = KeyPairGeneratorStandard::default();
    let mut sk = vec![0u8; sign_key_size(FN_DSA_LOGN_512)];
    let mut vk = vec![0u8; vrfy_key_size(FN_DSA_LOGN_512)];
    kg.keygen(FN_DSA_LOGN_512, &mut OsRng, &mut sk, &mut vk);
    // About the size of the real signed message (program, vault, action, destination,
    // amount, slot), so the hashing cost is realistic.
    let msg = [0x5Au8; 120];
    let mut sig = vec![0u8; signature_size(FN_DSA_LOGN_512)];
    SigningKeyStandard::decode(&sk).unwrap().sign(&mut OsRng, &DOMAIN_NONE, &HASH_ID_RAW, &msg, &mut sig);
    assert!(fortress::falcon::verify(&vk, &sig, &msg));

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
