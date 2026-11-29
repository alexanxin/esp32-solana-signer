//! Fortress, milestone 1: can a Solana program verify Falcon-512, and at what cost?
//!
//! Two instructions (the first byte of the instruction data picks one):
//!   0 WriteBuffer  accounts: [buffer (writable), uploader (signer)]
//!                  data: [0, offset u16 LE, bytes...]  (see buffer.rs for the layout)
//!   1 Verify       accounts: [buffer]
//!                  data: [1]
//!                  Logs the compute units the verification used. Fails if the signature
//!                  is not valid, so a test transaction shows the result either way.
//!
//! This is a measuring tool, not the vault yet: the vault instructions (CreateVault,
//! SpendNormal...) come in milestone 2 and reuse buffer.rs and falcon.rs as they are.
#![cfg_attr(target_os = "solana", no_std)]

pub mod buffer;
pub mod falcon;
pub mod vault;

#[cfg(target_os = "solana")]
mod program {
    use crate::{buffer, falcon};
    use pinocchio::{entrypoint, error::ProgramError, AccountView, Address, ProgramResult};
    use pinocchio_log::{log, logger::remaining_compute_units};

    entrypoint!(process_instruction);

    pub fn process_instruction(
        program_id: &Address,
        accounts: &mut [AccountView],
        data: &[u8],
    ) -> ProgramResult {
        match data.first() {
            Some(0) => write_buffer(program_id, accounts, &data[1..]),
            Some(1) => verify(program_id, accounts),
            _ => Err(ProgramError::InvalidInstructionData),
        }
    }

    fn write_buffer(program_id: &Address, accounts: &mut [AccountView], data: &[u8]) -> ProgramResult {
        let [buf, uploader, ..] = accounts else {
            return Err(ProgramError::NotEnoughAccountKeys);
        };
        if !uploader.is_signer() {
            return Err(ProgramError::MissingRequiredSignature);
        }
        if !buf.owned_by(program_id) {
            return Err(ProgramError::IncorrectProgramId);
        }
        if data.len() < 2 {
            return Err(ProgramError::InvalidInstructionData);
        }
        let offset = u16::from_le_bytes([data[0], data[1]]) as usize;
        let signer: [u8; 32] = uploader.address().as_ref().try_into().unwrap();
        let mut bytes = buf.try_borrow_mut()?;
        buffer::write(&mut bytes, &signer, offset, &data[2..]).map_err(|e| match e {
            buffer::WriteError::NotUploader => ProgramError::IllegalOwner,
            _ => ProgramError::InvalidArgument,
        })
    }

    fn verify(program_id: &Address, accounts: &mut [AccountView]) -> ProgramResult {
        let [buf, ..] = accounts else {
            return Err(ProgramError::NotEnoughAccountKeys);
        };
        if !buf.owned_by(program_id) {
            return Err(ProgramError::IncorrectProgramId);
        }
        let bytes = buf.try_borrow()?;
        let (pubkey, sig, msg) = buffer::parts(&bytes).ok_or(ProgramError::InvalidAccountData)?;
        let before = remaining_compute_units();
        let ok = falcon::verify(pubkey, sig, msg);
        let used = before - remaining_compute_units();
        log!("fortress: falcon-512 verify used {} CU, valid={}", used, ok as u8);
        if ok {
            Ok(())
        } else {
            Err(ProgramError::InvalidArgument)
        }
    }
}

#[cfg(test)]
mod tests {
    use super::{buffer, falcon};
    use fn_dsa::{
        sign_key_size, signature_size, vrfy_key_size, KeyPairGenerator, KeyPairGeneratorStandard,
        SigningKey, SigningKeyStandard, DOMAIN_NONE, FN_DSA_LOGN_512, HASH_ID_RAW,
    };
    use rand_core::OsRng;

    fn keypair() -> (Vec<u8>, Vec<u8>) {
        let mut kg = KeyPairGeneratorStandard::default();
        let mut sk = vec![0u8; sign_key_size(FN_DSA_LOGN_512)];
        let mut vk = vec![0u8; vrfy_key_size(FN_DSA_LOGN_512)];
        kg.keygen(FN_DSA_LOGN_512, &mut OsRng, &mut sk, &mut vk);
        (sk, vk)
    }

    fn sign(sk: &[u8], msg: &[u8]) -> Vec<u8> {
        let mut k = SigningKeyStandard::decode(sk).unwrap();
        let mut sig = vec![0u8; signature_size(FN_DSA_LOGN_512)];
        k.sign(&mut OsRng, &DOMAIN_NONE, &HASH_ID_RAW, msg, &mut sig);
        sig
    }

    #[test]
    fn sizes_match_the_layout() {
        assert_eq!(vrfy_key_size(FN_DSA_LOGN_512), buffer::PUBKEY_LEN);
        assert_eq!(signature_size(FN_DSA_LOGN_512), buffer::SIG_LEN);
        assert_eq!(buffer::SIZE, 1725);
    }

    #[test]
    fn verifies_good_and_rejects_bad() {
        let (sk, vk) = keypair();
        let msg = b"fortress | vault | SpendNormal | dest | 1000000 | slot 42";
        let sig = sign(&sk, msg);
        assert!(falcon::verify(&vk, &sig, msg));
        assert!(!falcon::verify(&vk, &sig, b"fortress | vault | SpendNormal | dest | 9000000 | slot 42"));
        let mut bent = sig.clone();
        bent[100] ^= 1;
        assert!(!falcon::verify(&vk, &bent, msg));
        let (_, other) = keypair();
        assert!(!falcon::verify(&other, &sig, msg));
        assert!(!falcon::verify(&vk[..10], &sig, msg)); // a broken key is "no", not a crash
    }

    #[test]
    fn upload_in_pieces_then_verify() {
        let (sk, vk) = keypair();
        let msg = b"hello fortress";
        let sig = sign(&sk, msg);
        let me = [7u8; 32];
        let mut buf = vec![0u8; buffer::SIZE];
        // What a client sends: message length + message, then the key and signature in
        // ~900-byte pieces (each fits one transaction).
        let mut body = vec![0u8; buffer::SIZE - buffer::MSG_LEN];
        body[0..2].copy_from_slice(&(msg.len() as u16).to_le_bytes());
        body[2..2 + 897].copy_from_slice(&vk);
        body[2 + 897..2 + 897 + 666].copy_from_slice(&sig);
        body[2 + 897 + 666..2 + 897 + 666 + msg.len()].copy_from_slice(msg);
        for (i, piece) in body.chunks(900).enumerate() {
            buffer::write(&mut buf, &me, i * 900, piece).unwrap();
        }
        let (k, s, m) = buffer::parts(&buf).unwrap();
        assert_eq!(m, msg);
        assert!(falcon::verify(k, s, m));
    }

    #[test]
    fn only_the_uploader_writes() {
        let mut buf = vec![0u8; buffer::SIZE];
        buffer::write(&mut buf, &[1; 32], 0, &[0, 0]).unwrap();
        assert_eq!(buffer::write(&mut buf, &[2; 32], 0, &[5]), Err(buffer::WriteError::NotUploader));
        assert_eq!(
            buffer::write(&mut buf, &[1; 32], buffer::SIZE, &[5]),
            Err(buffer::WriteError::OutOfRange)
        );
        assert_eq!(buffer::write(&mut vec![0u8; 10], &[1; 32], 0, &[]), Err(buffer::WriteError::WrongSize));
    }

    #[test]
    fn message_length_is_bounded() {
        let mut buf = vec![0u8; buffer::SIZE];
        buf[buffer::MSG_LEN..buffer::MSG_LEN + 2].copy_from_slice(&200u16.to_le_bytes());
        assert!(buffer::parts(&buf).is_none());
    }
}
