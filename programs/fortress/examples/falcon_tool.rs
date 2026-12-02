//! Falcon-512 helper for the devnet demo (stands in for Sigly, which will sign on the device).
//!   cargo run -q --release --example falcon_tool -- keygen <dir>     writes falcon.pk, falcon.sk
//!   cargo run -q --release --example falcon_tool -- sign <dir> <hex>  prints a 666-byte signature, hex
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
        _ => eprintln!("usage: falcon_tool keygen <dir> | sign <dir> <hex message>"),
    }
}
