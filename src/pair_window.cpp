#include "pair_window.h"

bool FreshPress::update(bool down, uint32_t now) {
  if (down) {
    up_ = false;
    return armed_;
  }
  if (!up_) {
    up_ = true;
    upSince_ = now;
  } else if (now - upSince_ >= kReleaseMs) {
    armed_ = true;
  }
  return false;
}

bool PairWindow::update(bool down, uint32_t now) {
  // Forget an expired window, so it can't come back when millis() wraps around.
  if (open_ && !isOpen(now)) open_ = false;

  if (!down) {
    armed_ = true;
    holding_ = false;
    return false;
  }
  if (!armed_) return false;
  if (!holding_) {
    holding_ = true;
    holdStart_ = now;
    return false;
  }
  if (now - holdStart_ < kPairHoldMs) return false;
  armed_ = false;  // release before another hold counts
  holding_ = false;
  open_ = true;
  openedAt_ = now;
  return true;
}

void PairWindow::resync(bool down) {
  armed_ = !down;
  holding_ = false;
}

bool PairWindow::isOpen(uint32_t now) const { return open_ && now - openedAt_ < kPairWindowMs; }

void PairWindow::close() { open_ = false; }
