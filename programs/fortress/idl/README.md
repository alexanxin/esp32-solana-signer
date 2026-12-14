# Fortress IDL

`fortress.idl.json` is the "phrasebook" that lets Solana Explorer and other tools show
readable action names ("Spend", "Rescue", "Add canary") instead of "Unknown Instruction".
It is written by hand from `src/lib.rs` (Fortress is a raw pinocchio program, not Anchor) in
the Anchor IDL format with one-byte instruction numbers. It changes nothing in the program.

Known gaps: `write_buffer` shows only the offset (the raw bytes after it are not decoded),
and the vault account layout is not described yet.

Upload (needs the program's upgrade authority, so run it on your own computer):

```
npx @solana-program/program-metadata write idl AKguAFFfDW3NraQyNhrRNjeneQcL5cLPzZFS1VWABG37 \
  programs/fortress/idl/fortress.idl.json --keypair <upgrade authority keypair> --rpc https://api.devnet.solana.com
```

Check with `npx @solana-program/program-metadata fetch idl <program id>`. Explorer support for
this metadata store may vary: open a Fortress transaction on devnet after uploading.
