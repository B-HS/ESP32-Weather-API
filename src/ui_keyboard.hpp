#pragma once
#include <cstddef>

// On-screen touch keyboard. Non-modal — caller drives it via poll() each loop
// tick. Designed for 320×240 landscape; renders into the full framebuffer
// (caller should save/restore or just redraw its own UI when keyboard closes).
//
// Usage:
//   keyboardOpen("Enter SSID", 32);
//   while (keyboardPoll() == KbResult::NONE) { /* idle */ }
//   const char* text = keyboardBuffer();

enum class KbMode   { ASCII, HANGUL };    // HANGUL is a stub for v1
enum class KbResult { NONE, SUBMITTED, CANCELLED };

void        keyboardOpen(const char* prompt, size_t maxLen, KbMode mode = KbMode::ASCII);
KbResult    keyboardPoll();
const char* keyboardBuffer();
