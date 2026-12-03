//! Falcon-512 helper for the devnet demo (stands in for Sigly, which will sign on the device).
//!   cargo run -q --release --example falcon_tool -- keygen <dir>     writes falcon.pk, falcon.sk
//!   cargo run -q --release --example falcon_tool -- sign <dir> <hex>  prints a 666-byte signature, hex
//!
//! And the Winternitz rescue key, the "paper" one (its whole secret is one 32-byte seed):
//!   ... -- wots-keygen <dir>                     writes rescue.seed, prints the key hash (hex)
//!   ... -- wots-sign <dir> <vault hex> <dest hex>  prints the 1,088-byte rescue signature (hex)
#[allow(dead_code)]
#[path = "../src/winternitz.rs"]
mod winternitz;
use winternitz::{offline, CHAINS};
use pqcrypto_traits::sign::{DetachedSignature, PublicKey, SecretKey};

fn main() {
    let args: Vec<String> = std::env::args().collect();
    match args.get(1).map(String::as_str) {
        Some("keygen") => {
            let (pk, sk) = pqcrypto_falcon::falcon512::keypair();
            std::fs::write(format!("{}/falcon.pk", args[2]), pk.as_bytes()).unwrap();
            std::fs::write(format!("{}/falcon.sk", args[2]), sk.as_bytes()).unwrap();
        }
        Some("sign") => {
            let sk_bytes = std::fs::read(format!("{}/falcon.sk", args[2])).unwrap();
            let sk = pqcrypto_falcon::falcon512::SecretKey::from_bytes(&sk_bytes).unwrap();
            let msg: Vec<u8> = (0..args[3].len())
                .step_by(2)
                .map(|i| u8::from_str_radix(&args[3][i..i + 2], 16).unwrap())
                .collect();
            let s = pqcrypto_falcon::falcon512::detached_sign(&msg, &sk);
            let mut sig = [0u8; 666];
            sig[..s.as_bytes().len()].copy_from_slice(s.as_bytes());
            println!("{}", sig.iter().map(|b| format!("{b:02x}")).collect::<String>());
        }
        Some("wots-keygen") => {
            let mut seed = [0u8; 32];
            std::io::Read::read_exact(&mut std::fs::File::open("/dev/urandom").unwrap(), &mut seed).unwrap();
            std::fs::write(format!("{}/rescue.seed", args[2]), seed).unwrap();
            println!("{}", hex(&offline::key_hash(&chains(&seed))));
        }
        Some("wots-sign") => {
            let seed: [u8; 32] = std::fs::read(format!("{}/rescue.seed", args[2])).unwrap().try_into().unwrap();
            let digest = winternitz::rescue_digest(&unhex32(&args[3]), &unhex32(&args[4]));
            println!("{}", hex(&offline::sign(&chains(&seed), &digest)));
        }
        _ => eprintln!("usage: falcon_tool keygen|sign|wots-keygen|wots-sign ..."),
    }
}

/// The 34 secret chain starts, all grown from one seed: start i = sha256(seed, i).
fn chains(seed: &[u8; 32]) -> [[u8; 32]; CHAINS] {
    core::array::from_fn(|i| solana_sha256_hasher::hashv(&[seed, &[i as u8]]).to_bytes())
}

fn hex(b: &[u8]) -> String {
    b.iter().map(|b| format!("{b:02x}")).collect()
}

fn unhex32(s: &str) -> [u8; 32] {
    core::array::from_fn(|i| u8::from_str_radix(&s[2 * i..2 * i + 2], 16).unwrap())
}
