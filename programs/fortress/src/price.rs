//! What is this much SOL worth in dollars? Read from a Pyth price account.
//!
//! Pyth is a price service: it posts signed SOL/USD prices on Solana. The vault reads one of
//! those accounts to turn "lamports" into "micro-dollars" before applying the daily limit.
//!
//! Pyth's `PriceUpdateV2` account (all numbers little-endian):
//!   0..8      account type tag (DISCRIMINATOR)
//!   8..40     who wrote it
//!   40        verification: 1 = Full (all Pyth signers checked), 0 = Partial + 1 count byte
//!   then      feed id (32), price i64, confidence u64, exponent i32, publish time i64, ...
//!
//! The caller must also check that Pyth's receiver program owns the account (RECEIVER).
//! Plain Rust, tested on the computer.

/// The first 8 bytes of sha256("account:PriceUpdateV2").
pub const DISCRIMINATOR: [u8; 8] = [34, 241, 35, 99, 157, 126, 244, 205];

/// Pyth receiver program rec5EKMGg6MxZYaMdyBfgwp4d5rB9T1VQH5pJv5LtFJ (mainnet and devnet).
pub const RECEIVER: [u8; 32] = [
    12, 183, 250, 187, 82, 247, 166, 72, 187, 91, 49, 125, 154, 1, 139, 144, 87, 203, 2, 71, 116,
    250, 254, 1, 230, 196, 223, 152, 204, 56, 88, 129,
];

/// Pyth's SOL/USD feed id.
pub const SOL_USD: [u8; 32] = [
    0xef, 0x0d, 0x8b, 0x6f, 0xda, 0x2c, 0xeb, 0xa4, 0x1d, 0xa1, 0x5d, 0x40, 0x95, 0xd1, 0xda, 0x39,
    0x2a, 0x0d, 0x2f, 0x8e, 0xd0, 0xc6, 0xc7, 0xbc, 0x0f, 0x4c, 0xfa, 0xc8, 0xc2, 0x80, 0xb5, 0x6d,
];

/// A price older than this is refused, so nobody can replay last week's cheaper price.
pub const MAX_AGE_SECS: i64 = 60;

#[derive(Debug, PartialEq, Eq)]
pub enum PriceError {
    NotAPriceAccount,
    NotFullyVerified,
    WrongFeed,
    Stale,
    BadPrice,
}

/// The dollar value, in micro-USD, of `lamports` (1 SOL = 1_000_000_000 lamports).
///
/// Uses price + confidence, the top of Pyth's range. Valuing a spend high is the safe side for
/// a limit: a dodgy low price can never let more out.
pub fn usd_micro(account: &[u8], lamports: u64, now: i64) -> Result<u64, PriceError> {
    if account.len() < 41 || account[0..8] != DISCRIMINATOR {
        return Err(PriceError::NotAPriceAccount);
    }
    // Only Full verification. With Partial there is an extra count byte; we refuse it anyway.
    if account[40] != 1 {
        return Err(PriceError::NotFullyVerified);
    }
    let m = &account[41..];
    if m.len() < 32 + 8 + 8 + 4 + 8 {
        return Err(PriceError::NotAPriceAccount);
    }
    if m[0..32] != SOL_USD {
        return Err(PriceError::WrongFeed);
    }
    let price = i64::from_le_bytes(m[32..40].try_into().unwrap());
    let conf = u64::from_le_bytes(m[40..48].try_into().unwrap());
    let expo = i32::from_le_bytes(m[48..52].try_into().unwrap());
    let published = i64::from_le_bytes(m[52..60].try_into().unwrap());
    if now - published > MAX_AGE_SECS || published > now + MAX_AGE_SECS {
        return Err(PriceError::Stale);
    }
    if price <= 0 || !(-18..=0).contains(&expo) {
        return Err(PriceError::BadPrice);
    }
    let top = (price as u128).checked_add(conf as u128).ok_or(PriceError::BadPrice)?;
    // micro-USD = lamports / 1e9 * (top * 10^expo) * 1e6 = lamports * top / 10^(3 - expo)
    let num = (lamports as u128).checked_mul(top).ok_or(PriceError::BadPrice)?;
    let den = 10u128.pow((3 - expo) as u32);
    let usd = num.div_ceil(den); // round up: again, the safe side
    u64::try_from(usd).map_err(|_| PriceError::BadPrice)
}

#[cfg(test)]
pub fn fake_account(price: i64, conf: u64, expo: i32, published: i64) -> [u8; 134] {
    let mut a = [0u8; 134];
    a[0..8].copy_from_slice(&DISCRIMINATOR);
    a[40] = 1;
    a[41..73].copy_from_slice(&SOL_USD);
    a[73..81].copy_from_slice(&price.to_le_bytes());
    a[81..89].copy_from_slice(&conf.to_le_bytes());
    a[89..93].copy_from_slice(&expo.to_le_bytes());
    a[93..101].copy_from_slice(&published.to_le_bytes());
    a
}

#[cfg(test)]
mod tests {
    use super::*;
    const NOW: i64 = 1_800_000_000;
    const SOL: u64 = 1_000_000_000;

    #[test]
    fn one_sol_at_150_dollars() {
        // Pyth says $150.00000000 (price 15_000_000_000, exponent -8), no uncertainty.
        let a = fake_account(15_000_000_000, 0, -8, NOW);
        assert_eq!(usd_micro(&a, SOL, NOW), Ok(150_000_000));
        assert_eq!(usd_micro(&a, SOL / 2, NOW), Ok(75_000_000));
    }

    #[test]
    fn uses_the_top_of_the_range_and_rounds_up() {
        // $150 +/- $0.10: valued at $150.10.
        let a = fake_account(15_000_000_000, 10_000_000, -8, NOW);
        assert_eq!(usd_micro(&a, SOL, NOW), Ok(150_100_000));
        // 1 lamport is worth a tiny fraction of a micro-dollar: counts as 1, never 0.
        assert_eq!(usd_micro(&a, 1, NOW), Ok(1));
    }

    #[test]
    fn refuses_old_wrong_or_unverified_prices() {
        let a = fake_account(15_000_000_000, 0, -8, NOW - 61);
        assert_eq!(usd_micro(&a, SOL, NOW), Err(PriceError::Stale));
        let mut b = fake_account(15_000_000_000, 0, -8, NOW);
        b[41] ^= 1;
        assert_eq!(usd_micro(&b, SOL, NOW), Err(PriceError::WrongFeed));
        let mut c = fake_account(15_000_000_000, 0, -8, NOW);
        c[40] = 0;
        assert_eq!(usd_micro(&c, SOL, NOW), Err(PriceError::NotFullyVerified));
        let mut d = fake_account(15_000_000_000, 0, -8, NOW);
        d[0] ^= 1;
        assert_eq!(usd_micro(&d, SOL, NOW), Err(PriceError::NotAPriceAccount));
        let e = fake_account(-5, 0, -8, NOW);
        assert_eq!(usd_micro(&e, SOL, NOW), Err(PriceError::BadPrice));
    }
}
