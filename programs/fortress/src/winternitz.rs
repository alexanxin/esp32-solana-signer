//! Winternitz one-time signatures: the quantum-safe rescue key.
//!
//! Built only from a hash function (SHA-256), which quantum computers don't break. Think of 34
//! chains of 255 links. The secret key is the first link of each chain, the public key is the
//! last link. To sign, you reveal a link part-way along each chain, chosen by the message. The
//! checker hashes onward to the end and compares. Revealing links shows part of the secret, so
//! each key signs ONE message only: after a rescue the vault marks the key used.
//!
//!   n = 32-byte links, w = 256 (one message byte per chain)
//!   32 chains for the message digest + 2 for a checksum (stops forging by walking further)
//!   signature = 34 x 32 = 1,088 bytes; the vault stores only sha256(public key), 32 bytes
use solana_sha256_hasher::hashv;

pub const CHAINS: usize = 34;
pub const SIG_LEN: usize = CHAINS * 32;

/// How far along each chain the signature for `digest` sits.
fn positions(digest: &[u8; 32]) -> [u8; CHAINS] {
    let mut p = [0u8; CHAINS];
    p[..32].copy_from_slice(digest);
    // Checksum: if someone walks a message chain further (making a byte bigger), the checksum
    // gets smaller, which would need walking a chain backwards. Hashes can't go backwards.
    let sum: u16 = digest.iter().map(|b| 255 - *b as u16).sum();
    p[32..].copy_from_slice(&sum.to_be_bytes());
    p
}

fn walk(link: &[u8; 32], steps: u32) -> [u8; 32] {
    let mut x = *link;
    for _ in 0..steps {
        x = hashv(&[&x]).to_bytes();
    }
    x
}

/// The digest a rescue signs: tag, vault and destination.
pub fn rescue_digest(vault: &[u8; 32], dest: &[u8; 32]) -> [u8; 32] {
    hashv(&[b"fortress-rescue", vault, dest]).to_bytes()
}

/// True if `sig` signs `digest` under the public key whose hash is `key_hash`.
#[inline(never)]
pub fn verify(key_hash: &[u8; 32], digest: &[u8; 32], sig: &[u8]) -> bool {
    if sig.len() != SIG_LEN {
        return false;
    }
    let pos = positions(digest);
    let mut ends = [0u8; SIG_LEN];
    for i in 0..CHAINS {
        let link: &[u8; 32] = sig[i * 32..i * 32 + 32].try_into().unwrap();
        ends[i * 32..i * 32 + 32].copy_from_slice(&walk(link, 255 - pos[i] as u32));
    }
    hashv(&[&ends]).to_bytes() == *key_hash
}

/// Key generation and signing, for the paper backup (computer only, never on-chain).
#[cfg(not(target_os = "solana"))]
pub mod offline {
    use super::*;

    /// The public key hash the vault stores, from the 34 secret first links.
    pub fn key_hash(secret: &[[u8; 32]; CHAINS]) -> [u8; 32] {
        let mut ends = [0u8; SIG_LEN];
        for i in 0..CHAINS {
            ends[i * 32..i * 32 + 32].copy_from_slice(&walk(&secret[i], 255));
        }
        hashv(&[&ends]).to_bytes()
    }

    pub fn sign(secret: &[[u8; 32]; CHAINS], digest: &[u8; 32]) -> Vec<u8> {
        let pos = positions(digest);
        (0..CHAINS).flat_map(|i| walk(&secret[i], pos[i] as u32)).collect()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn secret(seed: u8) -> [[u8; 32]; CHAINS] {
        core::array::from_fn(|i| hashv(&[&[seed, i as u8]]).to_bytes())
    }

    #[test]
    fn signs_and_verifies_once() {
        let sk = secret(1);
        let pk = offline::key_hash(&sk);
        let d = rescue_digest(&[3; 32], &[4; 32]);
        let sig = offline::sign(&sk, &d);
        assert_eq!(sig.len(), SIG_LEN);
        assert!(verify(&pk, &d, &sig));
        // Another destination, another key, or a bent signature: no.
        assert!(!verify(&pk, &rescue_digest(&[3; 32], &[5; 32]), &sig));
        assert!(!verify(&offline::key_hash(&secret(2)), &d, &sig));
        let mut bent = sig.clone();
        bent[100] ^= 1;
        assert!(!verify(&pk, &d, &bent));
        assert!(!verify(&pk, &d, &sig[..64]));
    }

    #[test]
    fn checksum_always_adds_up() {
        // Message bytes + checksum: total steps along all chains is fixed, so making any message
        // byte bigger forces a checksum byte to get smaller.
        let p = positions(&[0xff; 32]);
        assert_eq!(&p[32..], &[0, 0]);
        let p = positions(&[0; 32]);
        assert_eq!(u16::from_be_bytes([p[32], p[33]]), 32 * 255);
    }
}
