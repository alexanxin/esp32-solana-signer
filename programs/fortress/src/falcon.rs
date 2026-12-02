//! Falcon-512 verification, the post-quantum half of a Fortress normal spend.
//!
//! Uses Blueshift's `solana-falcon512` (MIT): written for Solana's virtual machine, about
//! 270k compute units with a raw key and about 175k with a "prepared" key. The first checker
//! (fn-dsa) cost 667k. Neither is audited yet.
use solana_falcon512::{Falcon512Pubkey, Falcon512Signature};

/// True if `sig` is a valid Falcon-512 signature of `msg` under `pubkey`.
///
/// Standard Falcon (SHAKE256), compressed signatures. Prototype choice, to revisit before
/// audit: the raw message is signed, with no domain separation.
pub fn verify(pubkey: &[u8], sig: &[u8], msg: &[u8]) -> bool {
    let (Ok(pk), Ok(sig)) = (
        Falcon512Pubkey::<false>::try_from_slice(pubkey),
        Falcon512Signature::try_from_slice(sig),
    ) else {
        return false;
    };
    sig.verify(msg, pk)
}
