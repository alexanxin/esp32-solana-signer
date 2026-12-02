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
//! Milestone 2, the vault (rules in vault.rs, dollar prices in price.rs). The vault is an
//! account this program owns: it holds the SOL and the rules' data. The client creates it
//! (236 bytes, rent-exempt, owner = this program) and sets it up in the same transaction.
//! Anyone can deposit with a normal SOL transfer to it.
//!   2 InitVault     [vault (w), owner (signer)]           data: [2, rescue 32, daily limit u64 micro-USD]
//!   3 Spend         [vault (w), owner (s), to (w), price]  data: [3, lamports u64]
//!                   within today's limit: sent now; over it: waits 7 days
//!   4 RunPending    [vault (w), owner (s), to (w)]         data: [4]
//!   5 CancelPending [vault (w), owner or rescue (s)]       data: [5]
//!   6 Rescue        [vault (w), rescue (s, w)]             data: [6]   everything to rescue
//!   7 AddCanary     [vault (w), owner (s)]                 data: [7, canary 32]
//!   8 TripCanary    [vault (w), canary (s)]                data: [8]   freezes the vault
#![cfg_attr(target_os = "solana", no_std)]

pub mod buffer;
#[cfg(feature = "falcon")]
pub mod falcon;
pub mod price;
pub mod vault;

#[cfg(target_os = "solana")]
mod program {
    use crate::{buffer, price, vault};
    #[cfg(feature = "falcon")]
    use crate::falcon;
    use pinocchio::{
        error::ProgramError,
        sysvars::{clock::Clock, rent::Rent, Sysvar},
        AccountView, Address, ProgramResult,
    };
    #[cfg(feature = "falcon")]
    use pinocchio_log::{log, logger::remaining_compute_units};

    // Solana programs run without Rust's standard library, so we pick the entry point, the
    // memory allocator and what happens on a panic ourselves.
    pinocchio::program_entrypoint!(process_instruction);
    // Falcon decodes its 1 KB key onto the heap (Box); the vault alone never allocates.
    #[cfg(feature = "falcon")]
    pinocchio::default_allocator!();
    #[cfg(not(feature = "falcon"))]
    pinocchio::no_allocator!();
    pinocchio::nostd_panic_handler!();

    pub fn process_instruction(
        program_id: &Address,
        accounts: &mut [AccountView],
        data: &[u8],
    ) -> ProgramResult {
        match data.first() {
            Some(0) => write_buffer(program_id, accounts, &data[1..]),
            #[cfg(feature = "falcon")]
            Some(1) => verify(program_id, accounts),
            Some(2..=8) => vault_ix(program_id, accounts, data),
            _ => Err(ProgramError::InvalidInstructionData),
        }
    }

    fn key(a: &AccountView) -> vault::Key {
        a.address().as_ref().try_into().unwrap()
    }

    fn signer_key(a: &AccountView) -> Result<vault::Key, ProgramError> {
        if !a.is_signer() {
            return Err(ProgramError::MissingRequiredSignature);
        }
        Ok(key(a))
    }

    fn rule_error(e: vault::VaultError) -> ProgramError {
        // Custom error numbers, so a failed transaction says which rule stopped it.
        ProgramError::Custom(100 + e as u32)
    }

    /// The smallest balance that keeps the vault account alive (rent-exempt).
    fn rent_floor() -> Result<u64, ProgramError> {
        Rent::get()?.try_minimum_balance(vault::SIZE)
    }

    /// Move lamports out of the vault, never below what keeps it alive (rent-exempt).
    fn pay(vault_acc: &mut AccountView, to: &mut AccountView, lamports: u64) -> ProgramResult {
        let keep = rent_floor()?;
        let left = vault_acc.lamports().checked_sub(lamports).ok_or(ProgramError::InsufficientFunds)?;
        if left < keep {
            return Err(ProgramError::InsufficientFunds);
        }
        let got = to.lamports().checked_add(lamports).ok_or(ProgramError::ArithmeticOverflow)?;
        vault_acc.set_lamports(left);
        to.set_lamports(got);
        Ok(())
    }

    fn u64_arg(d: &[u8]) -> Result<u64, ProgramError> {
        Ok(u64::from_le_bytes(d.get(0..8).ok_or(ProgramError::InvalidInstructionData)?.try_into().unwrap()))
    }

    fn vault_ix(program_id: &Address, accounts: &mut [AccountView], data: &[u8]) -> ProgramResult {
        let (op, args) = (data[0], &data[1..]);
        let [vault_acc, signer, rest @ ..] = accounts else {
            return Err(ProgramError::NotEnoughAccountKeys);
        };
        if !vault_acc.owned_by(program_id) || !vault_acc.is_writable() {
            return Err(ProgramError::IncorrectProgramId);
        }
        let who = signer_key(signer)?;
        let now = Clock::get()?.unix_timestamp;

        if op == 2 {
            // InitVault: only a blank account, and whoever signs becomes the owner.
            if args.len() != 40 || !vault::Vault::is_blank(&vault_acc.try_borrow()?) {
                return Err(ProgramError::AccountAlreadyInitialized);
            }
            let rescue: vault::Key = args[0..32].try_into().unwrap();
            let v = vault::Vault::new(who, rescue, u64_arg(&args[32..])?, now);
            return v.to_bytes(&mut vault_acc.try_borrow_mut()?).map_err(rule_error);
        }

        let mut v = vault::Vault::from_bytes(&vault_acc.try_borrow()?).map_err(rule_error)?;
        match op {
            3 => {
                let [to, price_acc, ..] = rest else {
                    return Err(ProgramError::NotEnoughAccountKeys);
                };
                if !price_acc.owned_by(&Address::from(price::RECEIVER)) {
                    return Err(ProgramError::IllegalOwner);
                }
                let lamports = u64_arg(args)?;
                let usd = price::usd_micro(&price_acc.try_borrow()?, lamports, now)
                    .map_err(|e| ProgramError::Custom(200 + e as u32))?;
                if v.spend(&who, key(to), lamports, usd, now).map_err(rule_error)? == vault::Decision::SendNow {
                    pay(vault_acc, to, lamports)?;
                }
            }
            4 => {
                let [to, ..] = rest else {
                    return Err(ProgramError::NotEnoughAccountKeys);
                };
                let p = v.execute_pending(&who, now).map_err(rule_error)?;
                if key(to) != p.to {
                    return Err(ProgramError::InvalidAccountData);
                }
                pay(vault_acc, to, p.lamports)?;
            }
            5 => v.cancel_pending(&who).map_err(rule_error)?,
            6 => {
                v.rescue(&who).map_err(rule_error)?;
                let keep = rent_floor()?;
                let all = vault_acc.lamports().saturating_sub(keep);
                v.pending = None;
                pay(vault_acc, signer, all)?;
            }
            7 => {
                let canary: vault::Key = args.get(0..32).ok_or(ProgramError::InvalidInstructionData)?.try_into().unwrap();
                v.add_canary(&who, canary).map_err(rule_error)?;
            }
            8 => v.trip_canary(&who).map_err(rule_error)?,
            _ => return Err(ProgramError::InvalidInstructionData),
        }
        v.to_bytes(&mut vault_acc.try_borrow_mut()?).map_err(rule_error)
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

    #[cfg(feature = "falcon")]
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

#[cfg(all(test, feature = "falcon"))]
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
