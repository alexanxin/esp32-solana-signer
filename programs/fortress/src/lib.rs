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
//!   2 InitVault     [vault (w), owner (signer), buffer]
//!                   data: [2, rescue address 32, rescue key hash 32, daily limit u64 micro-USD,
//!                          rescue delay i64 seconds]   the buffer holds the owner's Falcon-512 key
//!   3 Spend         [vault (w), owner (s), to (w), price, buffer]  data: [3, lamports u64]
//!                   the buffer holds a Falcon signature of Vault::spend_message (error 300 if not)
//!                   within today's limit: sent now; over it: waits 7 days
//!   4 RunPending    [vault (w), owner (s), to (w)]         data: [4]
//!   5 CancelPending [vault (w), owner (s)]                 data: [5]
//!   6 Rescue        [vault (w), anyone (s), rescue address (w), buffer]   data: [6]
//!                   first call: the buffer holds the 1,088-byte Winternitz signature (from
//!                   byte 34). Starts the slow clock, or pays at once if frozen.
//!                   later call: once the delay has passed, pays everything to the rescue address
//!   7 AddCanary     [vault (w), owner (s)]                 data: [7, canary_hash(secret) 32]
//!   8 TripCanary    [vault (w), anyone (s)]                data: [8, canary secret 32]   freezes
//!   9 StopRescue    [vault (w), owner (s), buffer]         data: [9]   Falcon-signed
//!  10 SetRescueKey  [vault (w), owner (s), buffer]         data: [10, new key hash 32]   Falcon-signed
//!  11 CloseVault    [vault (w), owner (s), to (w), buffer] data: [11]   empty vault only,
//!                   Falcon-signed; the rent deposit goes to `to`
//!  12 CloseBuffer   [buffer (w), uploader (s), to (w)]     data: [12]   rent back to `to`
//! A rescue also closes the vault: everything, rent included, goes to the rescue address.
#![cfg_attr(target_os = "solana", no_std)]

pub mod buffer;
pub mod falcon;
pub mod price;
pub mod vault;
pub mod winternitz;

#[cfg(target_os = "solana")]
mod program {
    use crate::{buffer, falcon, price, vault, winternitz};
    use pinocchio::{
        error::ProgramError,
        sysvars::{clock::Clock, rent::Rent, Sysvar},
        AccountView, Address, ProgramResult,
    };
    use pinocchio_log::log;

    // Solana programs run without Rust's standard library, so we pick the entry point, the
    // memory allocator and what happens on a panic ourselves.
    pinocchio::program_entrypoint!(process_instruction);
    pinocchio::no_allocator!();
    pinocchio::nostd_panic_handler!();

    pub fn process_instruction(
        program_id: &Address,
        accounts: &mut [AccountView],
        data: &[u8],
    ) -> ProgramResult {
        match data.first() {
            Some(0) => write_buffer(program_id, accounts, &data[1..]),
            Some(1) => verify(program_id, accounts),
            Some(2..=11) => vault_ix(program_id, accounts, data),
            Some(12) => close_buffer(program_id, accounts),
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

    /// Close an account this program owns: every lamport (rent included) to `to`, data wiped.
    /// An account left with 0 lamports is removed by Solana at the end of the transaction.
    fn close(acc: &mut AccountView, to: &mut AccountView) -> ProgramResult {
        let got = to.lamports().checked_add(acc.lamports()).ok_or(ProgramError::ArithmeticOverflow)?;
        to.set_lamports(got);
        acc.set_lamports(0);
        acc.try_borrow_mut()?.fill(0);
        Ok(())
    }

    #[inline(never)]
    fn close_buffer(program_id: &Address, accounts: &mut [AccountView]) -> ProgramResult {
        let [buf, uploader, to, ..] = accounts else {
            return Err(ProgramError::NotEnoughAccountKeys);
        };
        let who = signer_key(uploader)?;
        drop(owner_buffer(program_id, buf, &who)?); // ours, and this signer uploaded it
        close(buf, to)
    }

    /// A signature buffer this program owns and the owner uploaded.
    fn owner_buffer<'a>(
        program_id: &Address,
        buf: &'a AccountView,
        owner: &vault::Key,
    ) -> Result<pinocchio::account::Ref<'a, [u8]>, ProgramError> {
        if !buf.owned_by(program_id) {
            return Err(ProgramError::IncorrectProgramId);
        }
        let bytes = buf.try_borrow()?;
        if bytes.len() != buffer::SIZE || bytes[buffer::UPLOADER..buffer::UPLOADER + 32] != owner[..] {
            return Err(ProgramError::IllegalOwner);
        }
        Ok(bytes)
    }

    /// The owner's Falcon key signed exactly `want` (Custom error 300 if not).
    fn falcon_ok(
        program_id: &Address,
        vault_acc: &AccountView,
        buf: &AccountView,
        owner: &vault::Key,
        want: &[u8],
    ) -> ProgramResult {
        let bytes = owner_buffer(program_id, buf, owner)?;
        let (_, sig, msg) = buffer::parts(&bytes).ok_or(ProgramError::InvalidAccountData)?;
        let stored = vault_acc.try_borrow()?;
        let falcon_key = &stored[vault::FALCON_KEY..vault::FALCON_KEY + vault::FALCON_KEY_LEN];
        if msg != want || !falcon::verify_prepared(falcon_key, sig, msg) {
            return Err(ProgramError::Custom(300));
        }
        Ok(())
    }

    /// The Winternitz rescue signature sits in a buffer (any uploader), from byte 34.
    #[inline(never)]
    fn winternitz_ok(program_id: &Address, buf: &AccountView, v: &vault::Vault, vault_key: &vault::Key) -> ProgramResult {
        if !buf.owned_by(program_id) {
            return Err(ProgramError::IncorrectProgramId);
        }
        let bytes = buf.try_borrow()?;
        let sig = bytes
            .get(buffer::PUBKEY..buffer::PUBKEY + winternitz::SIG_LEN)
            .ok_or(ProgramError::InvalidAccountData)?;
        let digest = winternitz::rescue_digest(vault_key, &v.rescue);
        if !winternitz::verify(&v.rescue_key_hash, &digest, sig) {
            return Err(ProgramError::Custom(301));
        }
        Ok(())
    }

    fn u64_arg(d: &[u8]) -> Result<u64, ProgramError> {
        Ok(u64::from_le_bytes(d.get(0..8).ok_or(ProgramError::InvalidInstructionData)?.try_into().unwrap()))
    }

    #[inline(never)]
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
            // InitVault: only a blank account, and whoever signs becomes the owner. The owner's
            // Falcon key comes from a signature buffer they uploaded (it is too big for the
            // instruction itself), and is stored prepared.
            let [buf, ..] = rest else {
                return Err(ProgramError::NotEnoughAccountKeys);
            };
            if args.len() != 80 || !vault::Vault::is_blank(&vault_acc.try_borrow()?) {
                return Err(ProgramError::AccountAlreadyInitialized);
            }
            let rescue: vault::Key = args[0..32].try_into().unwrap();
            let rescue_key: vault::Key = args[32..64].try_into().unwrap();
            let delay = u64_arg(&args[72..])? as i64;
            if delay < vault::MIN_RESCUE_DELAY {
                return Err(rule_error(vault::VaultError::BadDelay));
            }
            let v = vault::Vault::with_rescue_key(who, rescue, rescue_key, delay, u64_arg(&args[64..])?, now);
            let bytes = owner_buffer(program_id, buf, &who)?;
            let (falcon_key, _, _) = buffer::parts(&bytes).ok_or(ProgramError::InvalidAccountData)?;
            let mut out = vault_acc.try_borrow_mut()?;
            if !falcon::prepare(falcon_key, &mut out[vault::FALCON_KEY..vault::FALCON_KEY + vault::FALCON_KEY_LEN]) {
                return Err(ProgramError::InvalidArgument);
            }
            return v.to_bytes(&mut out).map_err(rule_error);
        }

        let mut v = vault::Vault::from_bytes(&vault_acc.try_borrow()?).map_err(rule_error)?;
        match op {
            3 => {
                let [to, price_acc, buf, ..] = rest else {
                    return Err(ProgramError::NotEnoughAccountKeys);
                };
                if !price_acc.owned_by(&Address::from(price::RECEIVER)) {
                    return Err(ProgramError::IllegalOwner);
                }
                let lamports = u64_arg(args)?;
                // The quantum-safe half: the owner's Falcon key must have signed exactly this
                // spend (vault, destination, amount, counter). Ed25519 is checked above.
                if who == v.owner {
                    let want = vault::Vault::spend_message(&key(vault_acc), &key(to), lamports, v.spend_count);
                    falcon_ok(program_id, vault_acc, buf, &who, &want)?;
                }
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
                // Anyone may send this (the paper key holder pays the fee), but money only
                // ever goes to the rescue address fixed at setup.
                let [dest, buf, ..] = rest else {
                    return Err(ProgramError::NotEnoughAccountKeys);
                };
                if key(dest) != v.rescue {
                    return Err(ProgramError::InvalidAccountData);
                }
                let pay_now = if v.rescue_at == 0 {
                    winternitz_ok(program_id, buf, &v, &key(vault_acc))?;
                    v.start_rescue(now).map_err(rule_error)? == vault::RescueStep::PayNow
                } else {
                    v.finish_rescue(now).map_err(rule_error)?;
                    true
                };
                if pay_now {
                    // The vault's job is done: everything, rent included, to the rescue address.
                    return close(vault_acc, dest);
                }
            }
            7 => {
                let canary: vault::Key = args.get(0..32).ok_or(ProgramError::InvalidInstructionData)?.try_into().unwrap();
                v.add_canary(&who, canary).map_err(rule_error)?;
            }
            8 => {
                let secret: vault::Key = args.get(0..32).ok_or(ProgramError::InvalidInstructionData)?.try_into().unwrap();
                v.trip_canary(&secret).map_err(rule_error)?;
            }
            9 | 10 => {
                let [buf, ..] = rest else {
                    return Err(ProgramError::NotEnoughAccountKeys);
                };
                let (tag, target): (&[u8; 14], vault::Key) = if op == 9 {
                    (vault::STOP_RESCUE_TAG, key(vault_acc))
                } else {
                    (vault::NEW_RESCUE_KEY_TAG, args.get(0..32).ok_or(ProgramError::InvalidInstructionData)?.try_into().unwrap())
                };
                let want = vault::Vault::signed_message(tag, &key(vault_acc), &target, 0, v.spend_count);
                falcon_ok(program_id, vault_acc, buf, &who, &want)?;
                if op == 9 {
                    v.stop_rescue(&who).map_err(rule_error)?;
                } else {
                    v.set_rescue_key(&who, target).map_err(rule_error)?;
                }
            }
            11 => {
                let [to, buf, ..] = rest else {
                    return Err(ProgramError::NotEnoughAccountKeys);
                };
                let spendable = vault_acc.lamports().saturating_sub(rent_floor()?);
                v.check_close(&who, spendable).map_err(rule_error)?;
                let want = vault::Vault::signed_message(vault::CLOSE_TAG, &key(vault_acc), &key(to), 0, v.spend_count);
                falcon_ok(program_id, vault_acc, buf, &who, &want)?;
                return close(vault_acc, to);
            }
            _ => return Err(ProgramError::InvalidInstructionData),
        }
        v.to_bytes(&mut vault_acc.try_borrow_mut()?).map_err(rule_error)
    }

    #[inline(never)]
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

    #[inline(never)]
    fn verify(program_id: &Address, accounts: &mut [AccountView]) -> ProgramResult {
        let [buf, ..] = accounts else {
            return Err(ProgramError::NotEnoughAccountKeys);
        };
        if !buf.owned_by(program_id) {
            return Err(ProgramError::IncorrectProgramId);
        }
        let bytes = buf.try_borrow()?;
        let (pubkey, sig, msg) = buffer::parts(&bytes).ok_or(ProgramError::InvalidAccountData)?;
        // Devnet doesn't offer the newer "remaining compute units" call yet, so log the meter
        // before and after ("consumption: N units remaining"); the difference is the cost.
        unsafe { pinocchio::syscalls::sol_log_compute_units_() };
        let ok = falcon::verify(pubkey, sig, msg);
        unsafe { pinocchio::syscalls::sol_log_compute_units_() };
        log!("fortress: falcon-512 valid={}", ok as u8);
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

    /// A Falcon-512 key pair and a signature in the standard (PQClean) format the verifier takes:
    /// compressed, padded with zeros to 666 bytes.
    fn keypair() -> (pqcrypto_falcon::falcon512::SecretKey, Vec<u8>) {
        use pqcrypto_traits::sign::PublicKey;
        let (pk, sk) = pqcrypto_falcon::falcon512::keypair();
        (sk, pk.as_bytes().to_vec())
    }

    fn sign(sk: &pqcrypto_falcon::falcon512::SecretKey, msg: &[u8]) -> Vec<u8> {
        use pqcrypto_traits::sign::DetachedSignature;
        let s = pqcrypto_falcon::falcon512::detached_sign(msg, sk);
        let mut sig = vec![0u8; 666];
        sig[..s.as_bytes().len()].copy_from_slice(s.as_bytes());
        sig
    }

    #[test]
    fn sizes_match_the_layout() {
        assert_eq!(solana_falcon512::FALCON_512_PUBKEY_LEN, buffer::PUBKEY_LEN);
        assert_eq!(solana_falcon512::FALCON_512_SIGNATURE_LEN, buffer::SIG_LEN);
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
