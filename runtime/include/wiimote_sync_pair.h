#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

// Pairs Wii Remotes with Windows the way Dolphin's "Sync" button does.
//
// Windows' Add device pairs a Wii Remote with an empty PIN: a bond the remote doesn't keep, so after
// it turns off a button press won't bring it back. Pressed with the red SYNC button, a remote takes
// the PC's Bluetooth address as the PIN instead and remembers the PC: any button reconnects it later.
// Windows' UI can't type that PIN (six raw bytes), so this does. No admin rights needed.
//
// Windows only: elsewhere Supported() is false and the rest does nothing. No runtime dependencies:
// Launcher/WiimotePair builds this file into its own exe too.
// Method after Dolphin's Source/Core/Core/HW/WiimoteReal/IOWin.cpp (GPL-2.0-or-later).
namespace WiimoteSyncPair {

struct Remote {
    std::string name;      // UTF-8, "Nintendo RVL-CNT-01" or "-TR" (MotionPlus inside)
    uint64_t address = 0;  // Bluetooth address (BLUETOOTH_ADDRESS::ullLong)
    bool connected = false;
};

bool Supported();
// The first Bluetooth radio's address; false when there is none (Bluetooth off or missing).
bool RadioAddress(uint64_t& address);
// The Wii Remotes Windows has paired, connected or not.
std::vector<Remote> Paired();
bool Forget(uint64_t address);
std::string FormatAddress(uint64_t address);  // "D8:6B:F7:2B:57:87"

enum class Result { Paired, TimedOut, Cancelled, NoRadio };

using StatusFn = void (*)(const char* line, void* user);

// Searches until a Wii Remote in sync mode that isn't in `skip` shows up, pairs it with the PC's
// address as the PIN and switches on its controller (HID) service. Remotes in `skip` (already paired)
// are left alone, switched off or not. Blocks for each ~2.5 s search: run it off the UI thread.
// `status` gets a line per event; `paired` is filled on Result::Paired.
Result PairOne(const std::vector<uint64_t>& skip, uint32_t timeoutMs, const std::atomic<bool>& cancel,
               StatusFn status, void* user, Remote& paired);

}  // namespace WiimoteSyncPair
