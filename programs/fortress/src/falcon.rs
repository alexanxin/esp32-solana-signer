//! Falcon-512 verification, the post-quantum half of a Fortress normal spend.
use fn_dsa_vrfy::{VerifyingKey, VerifyingKey512, DOMAIN_NONE, HASH_ID_RAW};

/// True if `sig` is a valid Falcon-512 signature of `msg` under `pubkey`.
///
/// No heap: the decoded key (about 1 KB) sits in this function's stack frame, and the
/// verifier's 3 KB of scratch sits in its own frame. Solana's limit is 4 KB per frame, not
/// for the whole stack, so each fits.
///
/// Prototype choices, to revisit before audit: no domain separation context and the raw
/// message (HASH_ID_RAW); fn-dsa follows the FN-DSA draft, which may still change.
pub fn verify(pubkey: &[u8], sig: &[u8], msg: &[u8]) -> bool {
    let Some(vk) = VerifyingKey512::decode(pubkey) else {
        return false;
    };
    vk.verify(sig, &DOMAIN_NONE, &HASH_ID_RAW, msg)
}
