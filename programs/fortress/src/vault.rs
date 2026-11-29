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
//! Account layout (all offsets in bytes, numbers little-endian):
//!   0..32     owner: the Sigly key that spends day to day
//!   32..64    rescue: the paper-wallet key, the only place rescue can send to
//!   64..72    daily limit, micro-USD
//!   72..80    spent so far today, micro-USD
//!   80..88    when "today" started, unix seconds
//!   88        frozen: 1 after a canary signed
//!   89        how many canaries are set (0..=3)
//!   90..186   up to 3 canary keys

pub const DAY_SECS: i64 = 86_400;
pub const DELAY_SECS: i64 = 7 * DAY_SECS;
pub const USD: u64 = 1_000_000;
pub const MAX_CANARIES: usize = 3;
pub const SIZE: usize = 90 + 32 * MAX_CANARIES;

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
        }
    }

    /// Rules 1 and 2: decide whether a spend worth `usd` goes now or waits 7 days.
    pub fn spend(&mut self, signer: &Key, usd: u64, now: i64) -> Result<Decision, VaultError> {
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
                Ok(Decision::SendNow)
            }
            _ => Ok(Decision::Wait { unlock_at: now + DELAY_SECS }),
        }
    }

    /// Rule 2, second half: a pending withdrawal may run once its time has come.
    pub fn execute_pending(&self, signer: &Key, unlock_at: i64, now: i64) -> Result<(), VaultError> {
        if self.frozen {
            return Err(VaultError::Frozen);
        }
        if *signer != self.owner {
            return Err(VaultError::NotOwner);
        }
        if now < unlock_at {
            return Err(VaultError::TooEarly);
        }
        Ok(())
    }

    /// Owner or rescue may cancel a pending withdrawal (works even when frozen).
    pub fn cancel_pending(&self, signer: &Key) -> Result<(), VaultError> {
        if *signer == self.owner && !self.frozen {
            return Ok(());
        }
        if *signer == self.rescue {
            return Ok(());
        }
        Err(VaultError::NotOwner)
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
        Ok(())
    }

    pub fn from_bytes(b: &[u8]) -> Result<Self, VaultError> {
        if b.len() != SIZE || b[88] > 1 || b[89] as usize > MAX_CANARIES {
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
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const OWNER: Key = [1; 32];
    const RESCUE: Key = [2; 32];
    const THIEF: Key = [9; 32];
    const CANARY: Key = [7; 32];
    const T0: i64 = 1_800_000_000;

    fn vault() -> Vault {
        Vault::new(OWNER, RESCUE, 500 * USD, T0)
    }

    #[test]
    fn small_spends_go_now_until_the_limit() {
        let mut v = vault();
        assert_eq!(v.spend(&OWNER, 300 * USD, T0), Ok(Decision::SendNow));
        assert_eq!(v.spend(&OWNER, 200 * USD, T0 + 60), Ok(Decision::SendNow));
        // $500 used up: the next dollar waits a week.
        assert_eq!(v.spend(&OWNER, USD, T0 + 120), Ok(Decision::Wait { unlock_at: T0 + 120 + DELAY_SECS }));
    }

    #[test]
    fn the_limit_resets_after_a_day() {
        let mut v = vault();
        v.spend(&OWNER, 500 * USD, T0).unwrap();
        assert_eq!(v.spend(&OWNER, 100 * USD, T0 + DAY_SECS), Ok(Decision::SendNow));
    }

    #[test]
    fn a_big_spend_waits_and_does_not_use_the_daily_limit() {
        let mut v = vault();
        assert!(matches!(v.spend(&OWNER, 2_000 * USD, T0), Ok(Decision::Wait { .. })));
        assert_eq!(v.spend(&OWNER, 500 * USD, T0), Ok(Decision::SendNow));
    }

    #[test]
    fn pending_runs_only_after_seven_days() {
        let v = vault();
        let unlock = T0 + DELAY_SECS;
        assert_eq!(v.execute_pending(&OWNER, unlock, unlock - 1), Err(VaultError::TooEarly));
        assert_eq!(v.execute_pending(&OWNER, unlock, unlock), Ok(()));
        assert_eq!(v.execute_pending(&THIEF, unlock, unlock), Err(VaultError::NotOwner));
    }

    #[test]
    fn only_the_owner_spends() {
        let mut v = vault();
        assert_eq!(v.spend(&THIEF, USD, T0), Err(VaultError::NotOwner));
        assert_eq!(v.spend(&RESCUE, USD, T0), Err(VaultError::NotOwner));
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
        assert_eq!(v.trip_canary(&THIEF), Err(VaultError::NotCanary));
        v.trip_canary(&CANARY).unwrap();
        assert_eq!(v.spend(&OWNER, USD, T0), Err(VaultError::Frozen));
        assert_eq!(v.execute_pending(&OWNER, T0, T0 + DELAY_SECS), Err(VaultError::Frozen));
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
        v.spend(&OWNER, 42 * USD, T0).unwrap();
        let mut b = [0u8; SIZE];
        v.to_bytes(&mut b).unwrap();
        assert_eq!(Vault::from_bytes(&b), Ok(v));
        b[88] = 5;
        assert_eq!(Vault::from_bytes(&b), Err(VaultError::BadLayout));
    }
}
