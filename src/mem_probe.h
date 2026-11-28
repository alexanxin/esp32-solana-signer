#pragma once
// Memory probe: prints how much RAM is free in Signer mode, so we can decide whether
// Falcon-512 signing (the post-quantum lock for Fortress accounts) fits on this board.
//
// One line per checkpoint, for example:
//   [ 12345 ms] MEM unlocked: free 61234, biggest block 45044, lowest ever 52100, loop stack left 5120
//
//   free          bytes free on the heap right now
//   biggest block the largest single piece we could borrow (malloc) in one go
//   lowest ever   the smallest "free" has been since boot (the real worst case)
//   loop stack    bytes of the main loop's 8 KB stack that have never been touched
//
// Then a verdict against Falcon-512's needs (see kFalcon* below).

// Prints the line above, then the Falcon verdict.
void memProbe(const char* when);
