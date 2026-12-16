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

bool ResetGesture::update(bool down, uint32_t now) {
  if (armed_) {
    if (!isArmed(now)) {
      resync(down);  // too late: start over
    } else if (confirm_.update(down, now)) {
      armed_ = false;
      return true;
    }
    return false;
  }
  if (!down) {
    ready_ = true;
    holding_ = false;
    return false;
  }
  if (!ready_) return false;
  if (!holding_) {
    holding_ = true;
    holdStart_ = now;
  } else if (now - holdStart_ >= kResetHoldMs) {
    ready_ = false;
    holding_ = false;
    armed_ = true;
    armedAt_ = now;
    confirm_ = FreshPress{};  // the hold still going on must be released first
  }
  return false;
}

void ResetGesture::resync(bool down) {
  ready_ = !down;
  holding_ = false;
  armed_ = false;
}

bool ResetGesture::isArmed(uint32_t now) const { return armed_ && now - armedAt_ < kResetConfirmMs; }
