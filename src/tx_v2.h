#pragma once
#include <stddef.h>
#include <stdint.h>

// Reads a Solana v2 transaction message (version byte 0x82), the kind a post-quantum
// (typed) signer signs. Layout, all numbers little-endian (solana-sdk v1 message, rev 68650ae):
//
//   0x82 | signers u8 | read-only signed u8 | read-only unsigned u8 | config mask u32 |
//   blockhash 32 | instructions u8 | accounts u8 | accounts 32 each |
//   config values whose mask bit is set, in this order: priority fee u64 (bits 0b11),
//   compute unit limit u32 (0b100), loaded accounts data limit u32 (0b1000), heap u32 (0b10000) |
//   per instruction: program index u8, account count u8, data length u16 |
//   then per instruction: its account indexes, then its data.
//
// Sigly only shows (and so only lets you sign) the simplest case for now: one System
// Program transfer of SOL from the fee payer, with one signer. Anything else decodes as
// "not a transfer" and the screen offers only Reject.

constexpr size_t kMaxV2Message = 8192 - 3734;  // a v2 transaction is at most 8,192 bytes

struct V2Summary {
  bool valid;       // parsed to the last byte, all indexes in range
  bool isTransfer;  // exactly one System transfer from the fee payer, one signer
  uint8_t signers;
  uint8_t instructions;
  uint8_t feePayer[32];  // account 0: the one who signs and pays
  uint8_t to[32];
  uint64_t lamports;
  bool hasPriorityFee;
  uint64_t priorityFee;
  bool hasComputeLimit;
  uint32_t computeLimit;
};

bool decodeV2Message(const uint8_t* message, size_t len, V2Summary* out);
