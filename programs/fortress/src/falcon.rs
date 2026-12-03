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
#[inline(never)] // own stack frame: Solana allows 4 KB per frame
pub fn verify(pubkey: &[u8], sig: &[u8], msg: &[u8]) -> bool {
    let (Ok(pk), Ok(sig)) = (
        Falcon512Pubkey::<false>::try_from_slice(pubkey),
        Falcon512Signature::try_from_slice(sig),
    ) else {
        return false;
    };
    sig.verify(msg, pk)
}

/// Decode a raw 897-byte Falcon key into its "prepared" 1,024-byte form, written to `out`.
/// Done once when the vault is set up, so every spend skips the decoding (~95k compute units).
#[inline(never)] // own stack frame: Solana allows 4 KB per frame
pub fn prepare(pubkey: &[u8], out: &mut [u8]) -> bool {
    use solana_falcon512::FALCON_512_PREPARED_PUBKEY_LEN as LEN;
    let Ok(pk) = Falcon512Pubkey::<false>::try_from_slice(pubkey) else {
        return false;
    };
    let Ok(prepared) = pk.try_prepare_pubkey() else {
        return false;
    };
    if out.len() != LEN {
        return false;
    }
    out.copy_from_slice(prepared.as_bytes());
    true
}

/// True if `sig` signs `msg` under a key stored by `prepare`.
#[inline(never)] // own stack frame: Solana allows 4 KB per frame
pub fn verify_prepared(prepared: &[u8], sig: &[u8], msg: &[u8]) -> bool {
    use solana_falcon512::Falcon512PreparedPubkey;
    let (Ok(key), Ok(sig)) = (
        Falcon512PreparedPubkey::<false>::try_from_slice(prepared),
        Falcon512Signature::try_from_slice(sig),
    ) else {
        return false;
    };
    sig.verify_with_prepared(msg, key)
}

#[cfg(test)]
mod tests {
    use pqcrypto_traits::sign::{DetachedSignature, PublicKey};

    #[test]
    fn prepared_key_verifies_like_the_raw_key() {
        let (pk, sk) = pqcrypto_falcon::falcon512::keypair();
        let msg = b"fortress-spend ...";
        let s = pqcrypto_falcon::falcon512::detached_sign(msg, &sk);
        let mut sig = vec![0u8; 666];
        sig[..s.as_bytes().len()].copy_from_slice(s.as_bytes());
        let mut prepared = vec![0u16; 512]; // u16 storage: 2-byte aligned, like account data
        let out = unsafe { core::slice::from_raw_parts_mut(prepared.as_mut_ptr() as *mut u8, 1024) };
        assert!(super::prepare(pk.as_bytes(), out));
        assert!(super::verify_prepared(out, &sig, msg));
        assert!(super::verify(pk.as_bytes(), &sig, msg));
        assert!(!super::verify_prepared(out, &sig, b"fortress-spend ..!"));
        assert!(!super::prepare(&pk.as_bytes()[..10], out));
    }
}
