//! The signature buffer: a Falcon public key (897 bytes) and signature (666 bytes) are too big
//! for one Solana transaction (1,232 bytes), so they are uploaded in pieces into an account
//! first, and the instruction that checks them reads them from there.
//!
//! Layout (all offsets in bytes):
//!   0..32       uploader: the only key allowed to write (set by the first write)
//!   32..34      message length, little-endian (0..=MAX_MSG)
//!   34..931     Falcon-512 public key
//!   931..1597   Falcon-512 signature
//!   1597..1725  message (only the first `message length` bytes count)
//!
//! Plain Rust, no Solana types, so it is tested on the computer.

pub const UPLOADER: usize = 0;
pub const MSG_LEN: usize = 32;
pub const PUBKEY: usize = 34;
pub const PUBKEY_LEN: usize = 897; // fn_dsa vrfy_key_size(9)
pub const SIG: usize = PUBKEY + PUBKEY_LEN;
pub const SIG_LEN: usize = 666; // fn_dsa signature_size(9)
pub const MSG: usize = SIG + SIG_LEN;
/// Room for the vault's signed message (program id, vault, action, destination, amount, slot
/// = about 120 bytes).
pub const MAX_MSG: usize = 128;
pub const SIZE: usize = MSG + MAX_MSG;

#[derive(Debug, PartialEq, Eq)]
pub enum WriteError {
    /// The account isn't SIZE bytes.
    WrongSize,
    /// Someone other than the uploader tried to write.
    NotUploader,
    /// The piece would run past the end, or into the uploader field.
    OutOfRange,
}

/// Writes `data` at `offset`, counted from the message-length field (offset 0 = byte
/// MSG_LEN; the uploader field can't be written this way). The first write claims the
/// buffer for `signer`.
pub fn write(buf: &mut [u8], signer: &[u8; 32], offset: usize, data: &[u8]) -> Result<(), WriteError> {
    if buf.len() != SIZE {
        return Err(WriteError::WrongSize);
    }
    let owner = &mut buf[UPLOADER..UPLOADER + 32];
    if owner.iter().all(|b| *b == 0) {
        owner.copy_from_slice(signer);
    } else if owner != signer {
        return Err(WriteError::NotUploader);
    }
    let start = MSG_LEN.checked_add(offset).ok_or(WriteError::OutOfRange)?;
    let end = start.checked_add(data.len()).ok_or(WriteError::OutOfRange)?;
    if end > SIZE {
        return Err(WriteError::OutOfRange);
    }
    buf[start..end].copy_from_slice(data);
    Ok(())
}

/// The three parts to verify, or None if the message length is out of range.
pub fn parts(buf: &[u8]) -> Option<(&[u8], &[u8], &[u8])> {
    if buf.len() != SIZE {
        return None;
    }
    let len = u16::from_le_bytes([buf[MSG_LEN], buf[MSG_LEN + 1]]) as usize;
    if len > MAX_MSG {
        return None;
    }
    Some((&buf[PUBKEY..SIG], &buf[SIG..MSG], &buf[MSG..MSG + len]))
}
