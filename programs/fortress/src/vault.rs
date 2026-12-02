//! The vault's 4 rules, as plain Rust (no Solana types), so they are tested on the computer.
//!
//! Think of a bank safe with a strict teller:
//!   1. Daily limit: up to `daily_limit_usd` a day goes out right away.
//!   2. 7-day delay: anything bigger waits 7 days, and can be cancelled while it waits.
//!   3. Rescue: a cold key (a paper wallet in a drawer) can take everything, but only to itself.
//!   4. Canaries: decoy keys. If one ever signs, the vault freezes and only rescue works.
//!
//! Money is counted in micro-dollars (1 USD = 1_000_000), so there are no fractions. The dollar
//! value of a spend is worked out from a price feed by the instruction that calls `spend`.
//!
//! The vault account holds the SOL and this data (all offsets in bytes, numbers little-endian):
//!   0..32     owner: the Sigly key that spends day to day
//!   32..64    rescue: the paper-wallet key, the only place rescue can send to
//!   64..72    daily limit, micro-USD
//!   72..80    spent so far today, micro-USD
//!   80..88    when "today" started, unix seconds
//!   88        frozen: 1 after a canary signed
//!   89        how many canaries are set (0..=3)
//!   90..186   up to 3 canary keys
//!   186       1 once set up (a fresh account is all zeros)
//!   187       1 while a big withdrawal is waiting (one at a time)
//!   188..220  where the waiting withdrawal goes
//!   220..228  how many lamports
//!   228..236  when it unlocks, unix seconds
//!   236..244  spend counter: goes up by one on every spend, so a signed spend can't be replayed
//!   244..1268 the owner's Falcon-512 key, "prepared" (decoded once at setup, 1,024 bytes).
//!             Read in place by the program; the Vault struct below leaves it out.

pub const DAY_SECS: i64 = 86_400;
pub const DELAY_SECS: i64 = 7 * DAY_SECS;
pub const USD: u64 = 1_000_000;
pub const MAX_CANARIES: usize = 3;
pub const SIZE: usize = 1268;
pub const FALCON_KEY: usize = 244;
pub const FALCON_KEY_LEN: usize = 1024;
/// The words the owner's Falcon key signs for a spend (see `spend_message`).
pub const SPEND_TAG: &[u8; 14] = b"fortress-spend";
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
}

impl Vault {
    pub fn new(owner: Key, rescue: Key, daily_limit_usd: u64, now: i64) -> Self {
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

    /// Owner or rescue may cancel a pending withdrawal (works even when frozen).
    pub fn cancel_pending(&mut self, signer: &Key) -> Result<(), VaultError> {
        let allowed = (*signer == self.owner && !self.frozen) || *signer == self.rescue;
        if !allowed {
            return Err(VaultError::NotOwner);
        }
        if self.pending.take().is_none() {
            return Err(VaultError::NothingPending);
        }
        Ok(())
    }

    /// Rule 3: only the rescue key, and the money can only go to the rescue key.
    /// Works even when frozen: that is what it is for.
    pub fn rescue(&self, signer: &Key) -> Result<Key, VaultError> {
        if *signer != self.rescue {
            return Err(VaultError::NotRescue);
        }
        Ok(self.rescue)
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
        Ok(())
    }

    /// Rule 4: a canary key signed, so someone has found your decoys. Freeze.
    pub fn trip_canary(&mut self, signer: &Key) -> Result<(), VaultError> {
        let n = self.canary_count as usize;
        if !self.canaries[..n].contains(signer) {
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
        Ok(())
    }

    pub fn from_bytes(b: &[u8]) -> Result<Self, VaultError> {
        if b.len() != SIZE || b[186] != 1 || b[88] > 1 || b[187] > 1 || b[89] as usize > MAX_CANARIES {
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
        })
    }

    /// What the owner's Falcon key must sign to spend: tag, vault, destination, lamports and
    /// the spend counter. The counter makes each signature good for one spend only.
    pub fn spend_message(vault: &Key, to: &Key, lamports: u64, count: u64) -> [u8; SPEND_MSG_LEN] {
        let mut m = [0u8; SPEND_MSG_LEN];
        m[0..14].copy_from_slice(SPEND_TAG);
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
    fn owner_or_rescue_can_cancel() {
        let mut v = vault();
        v.spend(&OWNER, SHOP, L, 2_000 * USD, T0).unwrap();
        assert_eq!(v.cancel_pending(&THIEF), Err(VaultError::NotOwner));
        assert_eq!(v.cancel_pending(&RESCUE), Ok(()));
        assert_eq!(v.cancel_pending(&OWNER), Err(VaultError::NothingPending));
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
    fn rescue_only_pays_itself() {
        let v = vault();
        assert_eq!(v.rescue(&RESCUE), Ok(RESCUE));
        assert_eq!(v.rescue(&OWNER), Err(VaultError::NotRescue));
    }

    #[test]
    fn a_canary_freezes_everything_but_rescue() {
        let mut v = vault();
        v.add_canary(&OWNER, CANARY).unwrap();
        v.spend(&OWNER, SHOP, L, 2_000 * USD, T0).unwrap();
        assert_eq!(v.trip_canary(&THIEF), Err(VaultError::NotCanary));
        v.trip_canary(&CANARY).unwrap();
        assert_eq!(v.spend(&OWNER, SHOP, L, USD, T0), Err(VaultError::Frozen));
        assert_eq!(v.execute_pending(&OWNER, T0 + DELAY_SECS), Err(VaultError::Frozen));
        assert_eq!(v.cancel_pending(&OWNER), Err(VaultError::NotOwner));
        assert_eq!(v.cancel_pending(&RESCUE), Ok(()));
        assert_eq!(v.rescue(&RESCUE), Ok(RESCUE));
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
        v.add_canary(&OWNER, CANARY).unwrap();
        v.spend(&OWNER, SHOP, L, 42 * USD, T0).unwrap();
        v.spend(&OWNER, SHOP, 77, 2_000 * USD, T0).unwrap();
        let mut b = vec![0u8; SIZE];
        assert!(Vault::is_blank(&b));
        v.to_bytes(&mut b).unwrap();
        assert!(!Vault::is_blank(&b));
        assert_eq!(Vault::from_bytes(&b), Ok(v));
        b[88] = 5;
        assert_eq!(Vault::from_bytes(&b), Err(VaultError::BadLayout));
        assert_eq!(Vault::from_bytes(&vec![0u8; SIZE]), Err(VaultError::BadLayout));
    }
}
