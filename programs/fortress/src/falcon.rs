//! Falcon-512 verification, the post-quantum half of a Fortress normal spend.
use fn_dsa_vrfy::{VerifyingKey, VerifyingKey512, DOMAIN_NONE, HASH_ID_RAW};

/// True if `sig` is a valid Falcon-512 signature of `msg` under `pubkey`.
///
/// The key is decoded onto the heap: it is 1 KB, and Solana gives each function call only
/// 4 KB of stack, which the verifier's own scratch space (3 KB) already mostly uses.
///
/// Prototype choices, to revisit before audit: no domain separation context and the raw
/// message (HASH_ID_RAW); fn-dsa follows the FN-DSA draft, which may still change.
pub fn verify(pubkey: &[u8], sig: &[u8], msg: &[u8]) -> bool {
    extern crate alloc;
    let Some(vk) = VerifyingKey512::decode(pubkey).map(alloc::boxed::Box::new) else {
        return false;
    };
    vk.verify(sig, &DOMAIN_NONE, &HASH_ID_RAW, msg)
}
