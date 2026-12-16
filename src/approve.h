#pragma once
#include <stddef.h>
#include <stdint.h>

// The BOOT button right now.
bool bootButtonDown();

// Asks the human: blocks until the BOOT button is newly pressed (true) or 30 s pass (false).
bool waitForApproval(const uint8_t* message, size_t len);
