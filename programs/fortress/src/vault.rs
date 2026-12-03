//! The vault's 4 rules, as plain Rust (no Solana types), so they are tested on the computer.
//!
//! Think of a bank safe with a strict teller:
//!   1. Daily limit: up to `daily_limit_usd` a day goes out right away.
//!   2. 7-day delay: anything bigger waits 7 days, and can be cancelled while it waits.
//!   3. Rescue: a one-time Winternitz key (quantum-safe, on paper in a drawer) can move
//!      everything to your backup vault (a second Fortress vault, linked at setup), and nowhere
//!      else. The backup must be a vault, not a plain wallet: a plain wallet is protected only
//!      by Ed25519, which a quantum computer could break, and the thief would wait at the end
//!      of the rescue to sweep it. It is slow on purpose:
//!      it waits `rescue_delay` (7 days in real use), and the owner can stop it meanwhile. Once a
//!      canary has frozen the vault, rescue is instant.
//!   4. Canaries: tripwire secrets. Each is a random 32-byte secret; the vault stores only its
//!      hash. Hide them where only a thief would look (a fake "seed backup" note, a decoy
//!      wallet file). Whoever reveals one freezes the vault, and then only rescue works. A
//!      watcher bot can hold a copy and reveal it the moment a decoy wallet moves.
//!
//! Money is counted in micro-dollars (1 USD = 1_000_000), so there are no fractions. The dollar
//! value of a spend is worked out from a price feed by the instruction that calls `spend`.
//!
//! The vault account holds the SOL and this data (all offsets in bytes, numbers little-endian):
//!   0..32     owner: the Sigly key that spends day to day
//!   32..64    rescue: the backup vault that rescue sends to (another Fortress vault)
//!   64..72    daily limit, micro-USD
//!   72..80    spent so far today, micro-USD
//!   80..88    when "today" started, unix seconds
//!   88        frozen: 1 after a canary secret was revealed
//!   89        how many canaries are set (0..=3)
//!   90..186   up to 3 canary hashes, canary_hash(secret)
//!   186       1 once set up (a fresh account is all zeros)
//!   187       1 while a big withdrawal is waiting (one at a time)
//!   188..220  where the waiting withdrawal goes
//!   220..228  how many lamports
//!   228..236  when it unlocks, unix seconds
//!   236..244  spend counter: goes up by one on every spend, so a signed spend can't be replayed
//!   244..1268 the owner's Falcon-512 key, "prepared" (decoded once at setup, 1,024 bytes).
//!             Read in place by the program; the Vault struct below leaves it out.
//!   1268..1300 sha256 of the Winternitz rescue public key
//!   1300..1308 rescue delay, seconds
//!   1308..1316 when a started rescue may finish, unix seconds (0 = no rescue started)
//!   1316      1 once the rescue key has signed (it is one-time)
//!   1317..1320 unused
//!   1320..1328 the slot this vault was set up in (its "birth certificate", never changes)
//!   1328..1336 the backup vault's birth slot, read when it was linked (0 = not linked yet).
//!             If the backup is ever closed and someone makes a new account at the same
//!             address, the new one has a different birth slot, so rescue refuses it.

pub const DAY_SECS: i64 = 86_400;
pub const DELAY_SECS: i64 = 7 * DAY_SECS;
pub const USD: u64 = 1_000_000;
pub const MAX_CANARIES: usize = 3;
pub const SIZE: usize = 1336;
/// Where a vault's birth slot sits (read from the backup vault at link and rescue time).
pub const BORN_SLOT: usize = 1320;
pub const FALCON_KEY: usize = 244;
pub const FALCON_KEY_LEN: usize = 1024;
/// The words the owner's Falcon key signs for a spend (see `spend_message`).
pub const SPEND_TAG: &[u8; 14] = b"fortress-spend";
/// Owner stops a rescue in progress (Falcon-signed).
pub const STOP_RESCUE_TAG: &[u8; 14] = b"fortress-cnclr";
/// Owner sets a new rescue key (Falcon-signed; the key hash goes where the destination would).
pub const NEW_RESCUE_KEY_TAG: &[u8; 14] = b"fortress-rskey";
/// Tag for the owner closing an empty vault (rent goes to `to`).
pub const CLOSE_TAG: &[u8; 14] = b"fortress-close";
/// Owner cancels the waiting withdrawal (Falcon-signed; names its destination and amount).
pub const CANCEL_TAG: &[u8; 14] = b"fortress-cancl";
/// Owner adds a canary (Falcon-signed; the canary hash goes where the destination would).
pub const CANARY_TAG: &[u8; 14] = b"fortress-canry";
/// Owner links a backup vault for rescue (Falcon-signed; the backup's address is the target).
pub const LINK_TAG: &[u8; 14] = b"fortress-rlink";
/// Shortest rescue delay allowed (devnet demos); real vaults use 7 days.
pub const MIN_RESCUE_DELAY: i64 = 10;
pub const SPEND_MSG_LEN: usize = 14 + 32 + 32 + 8 + 8;

pub type Key = [u8; 32];

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Vault {
    pub owner: Key,
    pub rescue: Key,
    pub daily_limit_usd: u64,
    pub spent_today_usd: u64,
    pub day_start: i64,
    pub frozen: bool,
    pub canaries: [Key; MAX_CANARIES],
    pub canary_count: u8,
    pub pending: Option<Pending>,
    pub spend_count: u64,
    pub rescue_key_hash: Key,
    pub rescue_delay: i64,
    pub rescue_at: i64,
    pub rescue_key_used: bool,
    pub born_slot: u64,
    pub rescue_born_slot: u64,
}

#[derive(Debug, PartialEq, Eq)]
pub enum RescueStep {
    /// Started; it may finish at this time unless the owner stops it.
    Started { finish_at: i64 },
    /// Pay everything to `rescue` now.
    PayNow,
}

/// A big withdrawal waiting out its 7 days.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Pending {
    pub to: Key,
    pub lamports: u64,
    pub unlock_at: i64,
}

#[derive(Debug, PartialEq, Eq)]
pub enum Decision {
    /// Within today's limit: send now.
    SendNow,
    /// Over the limit: becomes a pending withdrawal that unlocks at this time.
    Wait { unlock_at: i64 },
}

#[derive(Debug, PartialEq, Eq)]
pub enum VaultError {
    Frozen,
    NotOwner,
    NotRescue,
    NotCanary,
    TooEarly,
    TooManyCanaries,
    BadLayout,
    NothingPending,
    AlreadyPending,
    RescueKeyUsed,
    NoRescue,
    BadDelay,
    NotEmpty,
    RescueRunning,
}

impl Vault {
    pub fn new(owner: Key, rescue: Key, daily_limit_usd: u64, now: i64) -> Self {
        Self::with_rescue_key(owner, rescue, [0; 32], 7 * DAY_SECS, daily_limit_usd, now)
    }

    pub fn with_rescue_key(owner: Key, rescue: Key, rescue_key_hash: Key, rescue_delay: i64, daily_limit_usd: u64, now: i64) -> Self {
        Vault {
            owner,
            rescue,
            daily_limit_usd,
            spent_today_usd: 0,
            day_start: now,
            frozen: false,
            canaries: [[0; 32]; MAX_CANARIES],
            canary_count: 0,
            pending: None,
            spend_count: 0,
            rescue_key_hash,
            rescue_delay,
            rescue_at: 0,
            rescue_key_used: false,
            born_slot: 0,
            rescue_born_slot: 0,
        }
    }

    /// Rules 1 and 2: a spend of `lamports` (worth `usd`) to `to` goes now, or waits 7 days.
    /// A waiting one is saved in `pending`; only one can wait at a time.
    pub fn spend(&mut self, signer: &Key, to: Key, lamports: u64, usd: u64, now: i64) -> Result<Decision, VaultError> {
        if self.frozen {
            return Err(VaultError::Frozen);
        }
        if *signer != self.owner {
            return Err(VaultError::NotOwner);
        }
        if now >= self.day_start + DAY_SECS {
            // A new day: the counter starts again.
            self.day_start = now;
            self.spent_today_usd = 0;
        }
        match self.spent_today_usd.checked_add(usd) {
            Some(total) if total <= self.daily_limit_usd => {
                self.spent_today_usd = total;
                self.spend_count += 1;
                Ok(Decision::SendNow)
            }
            _ => {
                if self.pending.is_some() {
                    return Err(VaultError::AlreadyPending);
                }
                let unlock_at = now + DELAY_SECS;
                self.pending = Some(Pending { to, lamports, unlock_at });
                self.spend_count += 1;
                Ok(Decision::Wait { unlock_at })
            }
        }
    }

    /// Rule 2, second half: the waiting withdrawal may run once its time has come.
    /// Returns it (and clears it) so the caller can move the SOL.
    pub fn execute_pending(&mut self, signer: &Key, now: i64) -> Result<Pending, VaultError> {
        if self.frozen {
            return Err(VaultError::Frozen);
        }
        if *signer != self.owner {
            return Err(VaultError::NotOwner);
        }
        let p = self.pending.ok_or(VaultError::NothingPending)?;
        if now < p.unlock_at {
            return Err(VaultError::TooEarly);
        }
        self.pending = None;
        Ok(p)
    }

    /// The owner may cancel a pending withdrawal (not once frozen: then only rescue acts).
    pub fn cancel_pending(&mut self, signer: &Key) -> Result<(), VaultError> {
        self.owner_acts(signer)?;
        if self.pending.take().is_none() {
            return Err(VaultError::NothingPending);
        }
        self.spend_count += 1;
        Ok(())
    }

    /// The owner may close the vault once it is empty (only the rent deposit left, which
    /// `spendable` leaves out) and nothing is waiting. The rent then goes back to them.
    pub fn check_close(&self, signer: &Key, spendable: u64) -> Result<(), VaultError> {
        self.owner_acts(signer)?;
        if self.pending.is_some() {
            return Err(VaultError::AlreadyPending);
        }
        if spendable > 0 {
            return Err(VaultError::NotEmpty);
        }
        Ok(())
    }

    fn owner_acts(&self, signer: &Key) -> Result<(), VaultError> {
        if self.frozen {
            return Err(VaultError::Frozen);
        }
        if *signer != self.owner {
            return Err(VaultError::NotOwner);
        }
        Ok(())
    }

    /// Rule 3, first half: the Winternitz key signed (the caller checked the signature).
    /// Uses up the key. Frozen vault: pay now. Otherwise start the slow clock.
    pub fn start_rescue(&mut self, now: i64) -> Result<RescueStep, VaultError> {
        if self.rescue_key_used {
            return Err(VaultError::RescueKeyUsed);
        }
        self.rescue_key_used = true;
        if self.frozen {
            return Ok(RescueStep::PayNow);
        }
        let finish_at = now + self.rescue_delay;
        self.rescue_at = finish_at;
        Ok(RescueStep::Started { finish_at })
    }

    /// Rule 3, second half: anyone may finish a started rescue once its time has come (or
    /// straight away if a canary froze the vault meanwhile). The money only goes to `rescue`.
    pub fn finish_rescue(&mut self, now: i64) -> Result<(), VaultError> {
        if self.rescue_at == 0 {
            return Err(VaultError::NoRescue);
        }
        if now < self.rescue_at && !self.frozen {
            return Err(VaultError::TooEarly);
        }
        self.rescue_at = 0;
        self.pending = None;
        Ok(())
    }

    /// The owner (Ed25519 + Falcon, checked by the caller) stops a rescue they didn't start.
    /// The rescue key is now used up, so they should set a new one.
    pub fn stop_rescue(&mut self, signer: &Key) -> Result<(), VaultError> {
        self.owner_acts(signer)?;
        if self.rescue_at == 0 {
            return Err(VaultError::NoRescue);
        }
        self.rescue_at = 0;
        self.spend_count += 1;
        Ok(())
    }

    pub fn set_rescue_key(&mut self, signer: &Key, key_hash: Key) -> Result<(), VaultError> {
        self.owner_acts(signer)?;
        self.rescue_key_hash = key_hash;
        self.rescue_key_used = false;
        self.spend_count += 1;
        Ok(())
    }

    pub fn add_canary(&mut self, signer: &Key, canary: Key) -> Result<(), VaultError> {
        if self.frozen {
            return Err(VaultError::Frozen);
        }
        if *signer != self.owner {
            return Err(VaultError::NotOwner);
        }
        let n = self.canary_count as usize;
        if n >= MAX_CANARIES {
            return Err(VaultError::TooManyCanaries);
        }
        self.canaries[n] = canary;
        self.canary_count += 1;
        self.spend_count += 1;
        Ok(())
    }

    /// The owner (Ed25519 + Falcon) links a backup vault: from now on rescue sends there.
    /// `born_slot` is the backup's birth slot, read from its account by the caller. Not while a
    /// rescue is running: that one must land where the paper key said.
    pub fn link_rescue(&mut self, signer: &Key, backup: Key, born_slot: u64) -> Result<(), VaultError> {
        self.owner_acts(signer)?;
        if self.rescue_at != 0 {
            return Err(VaultError::RescueRunning);
        }
        if born_slot == 0 {
            return Err(VaultError::NotRescue);
        }
        self.rescue = backup;
        self.rescue_born_slot = born_slot;
        self.spend_count += 1;
        Ok(())
    }

    /// Is this account (its address and its birth slot) the backup vault that was linked?
    pub fn is_linked_backup(&self, address: &Key, born_slot: u64) -> bool {
        self.rescue_born_slot != 0 && *address == self.rescue && born_slot == self.rescue_born_slot
    }

    /// Rule 4: someone revealed a canary secret, so your decoys were found. Freeze.
    pub fn trip_canary(&mut self, secret: &Key) -> Result<(), VaultError> {
        let n = self.canary_count as usize;
        if !self.canaries[..n].contains(&canary_hash(secret)) {
            return Err(VaultError::NotCanary);
        }
        self.frozen = true;
        Ok(())
    }

    pub fn to_bytes(&self, out: &mut [u8]) -> Result<(), VaultError> {
        if out.len() != SIZE {
            return Err(VaultError::BadLayout);
        }
        out[0..32].copy_from_slice(&self.owner);
        out[32..64].copy_from_slice(&self.rescue);
        out[64..72].copy_from_slice(&self.daily_limit_usd.to_le_bytes());
        out[72..80].copy_from_slice(&self.spent_today_usd.to_le_bytes());
        out[80..88].copy_from_slice(&self.day_start.to_le_bytes());
        out[88] = self.frozen as u8;
        out[89] = self.canary_count;
        for (i, c) in self.canaries.iter().enumerate() {
            out[90 + 32 * i..122 + 32 * i].copy_from_slice(c);
        }
        out[186] = 1;
        let p = self.pending.unwrap_or(Pending { to: [0; 32], lamports: 0, unlock_at: 0 });
        out[187] = self.pending.is_some() as u8;
        out[188..220].copy_from_slice(&p.to);
        out[220..228].copy_from_slice(&p.lamports.to_le_bytes());
        out[228..236].copy_from_slice(&p.unlock_at.to_le_bytes());
        out[236..244].copy_from_slice(&self.spend_count.to_le_bytes());
        out[1268..1300].copy_from_slice(&self.rescue_key_hash);
        out[1300..1308].copy_from_slice(&self.rescue_delay.to_le_bytes());
        out[1308..1316].copy_from_slice(&self.rescue_at.to_le_bytes());
        out[1316] = self.rescue_key_used as u8;
        out[1320..1328].copy_from_slice(&self.born_slot.to_le_bytes());
        out[1328..1336].copy_from_slice(&self.rescue_born_slot.to_le_bytes());
        Ok(())
    }

    pub fn from_bytes(b: &[u8]) -> Result<Self, VaultError> {
        if b.len() != SIZE || b[186] != 1 || b[1316] > 1 || b[88] > 1 || b[187] > 1 || b[89] as usize > MAX_CANARIES {
            return Err(VaultError::BadLayout);
        }
        let key = |at: usize| -> Key { b[at..at + 32].try_into().unwrap() };
        let u64_at = |at: usize| u64::from_le_bytes(b[at..at + 8].try_into().unwrap());
        Ok(Vault {
            owner: key(0),
            rescue: key(32),
            daily_limit_usd: u64_at(64),
            spent_today_usd: u64_at(72),
            day_start: u64_at(80) as i64,
            frozen: b[88] == 1,
            canary_count: b[89],
            canaries: [key(90), key(122), key(154)],
            pending: if b[187] == 1 {
                Some(Pending { to: key(188), lamports: u64_at(220), unlock_at: u64_at(228) as i64 })
            } else {
                None
            },
            spend_count: u64_at(236),
            rescue_key_hash: key(1268),
            rescue_delay: u64_at(1300) as i64,
            rescue_at: u64_at(1308) as i64,
            rescue_key_used: b[1316] == 1,
            born_slot: u64_at(1320),
            rescue_born_slot: u64_at(1328),
        })
    }

    /// What the owner's Falcon key must sign to spend: tag, vault, destination, lamports and
    /// the spend counter. The counter makes each signature good for one spend only.
    pub fn spend_message(vault: &Key, to: &Key, lamports: u64, count: u64) -> [u8; SPEND_MSG_LEN] {
        Self::signed_message(SPEND_TAG, vault, to, lamports, count)
    }

    /// The same shape for the owner's other Falcon-signed actions: stop rescue, new rescue key,
    /// cancel, add canary, link a backup vault, close.
    pub fn signed_message(tag: &[u8; 14], vault: &Key, to: &Key, lamports: u64, count: u64) -> [u8; SPEND_MSG_LEN] {
        let mut m = [0u8; SPEND_MSG_LEN];
        m[0..14].copy_from_slice(tag);
        m[14..46].copy_from_slice(vault);
        m[46..78].copy_from_slice(to);
        m[78..86].copy_from_slice(&lamports.to_le_bytes());
        m[86..94].copy_from_slice(&count.to_le_bytes());
        m
    }

    /// True for a fresh, all-zero account that nobody has set up yet.
    pub fn is_blank(b: &[u8]) -> bool {
        b.len() == SIZE && b[186] == 0
    }
}

/// What the vault stores for a canary: the hash, never the secret itself. Like a padlock
/// photo: seeing it doesn't open anything, but the real key will match it.
pub fn canary_hash(secret: &Key) -> Key {
    solana_sha256_hasher::hashv(&[b"fortress-canary", secret]).to_bytes()
}

#[cfg(test)]
mod tests {
    use super::*;

    const OWNER: Key = [1; 32];
    const RESCUE: Key = [2; 32];
    const THIEF: Key = [9; 32];
    const CANARY: Key = [7; 32];
    const SHOP: Key = [5; 32];
    const T0: i64 = 1_800_000_000;
    const L: u64 = 1_000; // lamports; the rules only look at the dollar value

    fn vault() -> Vault {
        Vault::new(OWNER, RESCUE, 500 * USD, T0)
    }

    #[test]
    fn small_spends_go_now_until_the_limit() {
        let mut v = vault();
        assert_eq!(v.spend(&OWNER, SHOP, L, 300 * USD, T0), Ok(Decision::SendNow));
        assert_eq!(v.spend(&OWNER, SHOP, L, 200 * USD, T0 + 60), Ok(Decision::SendNow));
        // $500 used up: the next dollar waits a week.
        let unlock_at = T0 + 120 + DELAY_SECS;
        assert_eq!(v.spend(&OWNER, SHOP, L, USD, T0 + 120), Ok(Decision::Wait { unlock_at }));
        assert_eq!(v.pending, Some(Pending { to: SHOP, lamports: L, unlock_at }));
    }

    #[test]
    fn the_limit_resets_after_a_day() {
        let mut v = vault();
        v.spend(&OWNER, SHOP, L, 500 * USD, T0).unwrap();
        assert_eq!(v.spend(&OWNER, SHOP, L, 100 * USD, T0 + DAY_SECS), Ok(Decision::SendNow));
    }

    #[test]
    fn a_big_spend_waits_and_does_not_use_the_daily_limit() {
        let mut v = vault();
        assert!(matches!(v.spend(&OWNER, SHOP, L, 2_000 * USD, T0), Ok(Decision::Wait { .. })));
        assert_eq!(v.spend(&OWNER, SHOP, L, 500 * USD, T0), Ok(Decision::SendNow));
    }

    #[test]
    fn only_one_withdrawal_waits_at_a_time() {
        let mut v = vault();
        v.spend(&OWNER, SHOP, L, 2_000 * USD, T0).unwrap();
        assert_eq!(v.spend(&OWNER, THIEF, L, 3_000 * USD, T0), Err(VaultError::AlreadyPending));
    }

    #[test]
    fn pending_runs_only_after_seven_days() {
        let mut v = vault();
        v.spend(&OWNER, SHOP, L, 2_000 * USD, T0).unwrap();
        let unlock = T0 + DELAY_SECS;
        assert_eq!(v.execute_pending(&OWNER, unlock - 1), Err(VaultError::TooEarly));
        assert_eq!(v.execute_pending(&THIEF, unlock), Err(VaultError::NotOwner));
        assert_eq!(v.execute_pending(&OWNER, unlock), Ok(Pending { to: SHOP, lamports: L, unlock_at: unlock }));
        assert_eq!(v.execute_pending(&OWNER, unlock), Err(VaultError::NothingPending));
    }

    #[test]
    fn owner_cancels_a_pending_withdrawal() {
        let mut v = vault();
        v.spend(&OWNER, SHOP, L, 2_000 * USD, T0).unwrap();
        assert_eq!(v.cancel_pending(&THIEF), Err(VaultError::NotOwner));
        assert_eq!(v.cancel_pending(&OWNER), Ok(()));
        assert_eq!(v.spend_count, 2); // the cancel moved the counter too: no replaying it
        assert_eq!(v.cancel_pending(&OWNER), Err(VaultError::NothingPending));
    }

    #[test]
    fn adding_a_canary_moves_the_counter() {
        let mut v = vault();
        assert_eq!(v.add_canary(&THIEF, [3; 32]), Err(VaultError::NotOwner));
        v.add_canary(&OWNER, [3; 32]).unwrap();
        assert_eq!(v.spend_count, 1);
    }

    #[test]
    fn rescue_goes_only_to_the_linked_backup_vault() {
        let mut v = vault();
        const BACKUP: Key = [4; 32];
        assert!(!v.is_linked_backup(&RESCUE, 0)); // never linked: no rescue target at all
        assert_eq!(v.link_rescue(&THIEF, BACKUP, 77), Err(VaultError::NotOwner));
        assert_eq!(v.link_rescue(&OWNER, BACKUP, 0), Err(VaultError::NotRescue));
        v.link_rescue(&OWNER, BACKUP, 77).unwrap();
        assert_eq!((v.rescue, v.spend_count), (BACKUP, 1));
        assert!(v.is_linked_backup(&BACKUP, 77));
        // Same address, but a new account born later (the old backup was closed and remade).
        assert!(!v.is_linked_backup(&BACKUP, 78));
        assert!(!v.is_linked_backup(&THIEF, 77));
        // No moving the target while a rescue runs.
        v.start_rescue(T0).unwrap();
        assert_eq!(v.link_rescue(&OWNER, THIEF, 90), Err(VaultError::RescueRunning));
    }

    #[test]
    fn every_spend_moves_the_counter() {
        let mut v = vault();
        v.spend(&OWNER, SHOP, L, USD, T0).unwrap();
        v.spend(&OWNER, SHOP, L, 2_000 * USD, T0).unwrap();
        assert_eq!(v.spend_count, 2);
        assert_eq!(v.spend(&THIEF, SHOP, L, USD, T0), Err(VaultError::NotOwner));
        assert_eq!(v.spend_count, 2);
    }

    #[test]
    fn spend_message_names_everything() {
        let m = Vault::spend_message(&[3; 32], &SHOP, 77, 9);
        assert_eq!(&m[0..14], b"fortress-spend");
        assert_eq!(&m[14..46], &[3; 32]);
        assert_eq!(&m[46..78], &SHOP);
        assert_eq!(&m[78..86], &77u64.to_le_bytes());
        assert_eq!(&m[86..94], &9u64.to_le_bytes());
    }

    #[test]
    fn only_the_owner_spends() {
        let mut v = vault();
        assert_eq!(v.spend(&THIEF, SHOP, L, USD, T0), Err(VaultError::NotOwner));
        assert_eq!(v.spend(&RESCUE, SHOP, L, USD, T0), Err(VaultError::NotOwner));
    }

    #[test]
    fn rescue_is_slow_and_the_owner_can_stop_it() {
        let mut v = vault();
        let d = v.rescue_delay;
        assert_eq!(v.finish_rescue(T0), Err(VaultError::NoRescue));
        assert_eq!(v.start_rescue(T0), Ok(RescueStep::Started { finish_at: T0 + d }));
        assert_eq!(v.start_rescue(T0), Err(VaultError::RescueKeyUsed)); // one-time key
        assert_eq!(v.finish_rescue(T0 + d - 1), Err(VaultError::TooEarly));
        assert_eq!(v.stop_rescue(&THIEF), Err(VaultError::NotOwner));
        assert_eq!(v.stop_rescue(&OWNER), Ok(()));
        assert_eq!(v.finish_rescue(T0 + d), Err(VaultError::NoRescue));
        // A new paper key, and the next rescue runs to the end.
        v.set_rescue_key(&OWNER, [8; 32]).unwrap();
        v.spend(&OWNER, SHOP, L, 2_000 * USD, T0).unwrap();
        assert!(matches!(v.start_rescue(T0), Ok(RescueStep::Started { .. })));
        assert_eq!(v.finish_rescue(T0 + d), Ok(()));
        assert_eq!(v.pending, None);
    }

    #[test]
    fn a_canary_freezes_everything_but_rescue() {
        let mut v = vault();
        v.add_canary(&OWNER, canary_hash(&CANARY)).unwrap();
        v.spend(&OWNER, SHOP, L, 2_000 * USD, T0).unwrap();
        assert_eq!(v.trip_canary(&THIEF), Err(VaultError::NotCanary));
        v.trip_canary(&CANARY).unwrap();
        assert_eq!(v.spend(&OWNER, SHOP, L, USD, T0), Err(VaultError::Frozen));
        assert_eq!(v.execute_pending(&OWNER, T0 + DELAY_SECS), Err(VaultError::Frozen));
        assert_eq!(v.cancel_pending(&OWNER), Err(VaultError::Frozen));
        assert_eq!(v.set_rescue_key(&OWNER, [8; 32]), Err(VaultError::Frozen));
        // Frozen: rescue is instant.
        assert_eq!(v.start_rescue(T0), Ok(RescueStep::PayNow));
    }

    #[test]
    fn a_canary_during_a_slow_rescue_lets_it_finish_now() {
        let mut v = vault();
        v.add_canary(&OWNER, canary_hash(&CANARY)).unwrap();
        v.start_rescue(T0).unwrap();
        v.trip_canary(&CANARY).unwrap();
        assert_eq!(v.stop_rescue(&OWNER), Err(VaultError::Frozen));
        assert_eq!(v.finish_rescue(T0 + 1), Ok(()));
    }

    #[test]
    fn at_most_three_canaries() {
        let mut v = vault();
        for i in 0..3 {
            v.add_canary(&OWNER, [10 + i; 32]).unwrap();
        }
        assert_eq!(v.add_canary(&OWNER, [20; 32]), Err(VaultError::TooManyCanaries));
    }

    #[test]
    fn layout_round_trip() {
        let mut v = vault();
        v.add_canary(&OWNER, canary_hash(&CANARY)).unwrap();
        v.spend(&OWNER, SHOP, L, 42 * USD, T0).unwrap();
        v.spend(&OWNER, SHOP, 77, 2_000 * USD, T0).unwrap();
        v.set_rescue_key(&OWNER, [6; 32]).unwrap();
        v.born_slot = 12;
        v.link_rescue(&OWNER, [4; 32], 34).unwrap();
        v.start_rescue(T0).unwrap();
        let mut b = vec![0u8; SIZE];
        assert!(Vault::is_blank(&b));
        v.to_bytes(&mut b).unwrap();
        assert!(!Vault::is_blank(&b));
        assert_eq!(Vault::from_bytes(&b), Ok(v));
        b[88] = 5;
        assert_eq!(Vault::from_bytes(&b), Err(VaultError::BadLayout));
        assert_eq!(Vault::from_bytes(&vec![0u8; SIZE]), Err(VaultError::BadLayout));
    }

    #[test]
    fn close_only_when_empty_and_calm() {
        let mut v = vault();
        assert_eq!(v.check_close(&THIEF, 0), Err(VaultError::NotOwner));
        assert_eq!(v.check_close(&OWNER, 1), Err(VaultError::NotEmpty));
        assert_eq!(v.check_close(&OWNER, 0), Ok(()));
        v.spend(&OWNER, SHOP, L, 2_000 * USD, T0).unwrap();
        assert_eq!(v.check_close(&OWNER, 0), Err(VaultError::AlreadyPending));
        v.cancel_pending(&OWNER).unwrap();
        v.add_canary(&OWNER, canary_hash(&CANARY)).unwrap();
        v.trip_canary(&CANARY).unwrap();
        assert_eq!(v.check_close(&OWNER, 0), Err(VaultError::Frozen));
    }
}
