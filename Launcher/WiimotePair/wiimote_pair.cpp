// wiimote-pair: a console menu over runtime/src/wiimote_sync_pair.cpp (the same pairing the game's
// overlay does): list the paired Wii Remotes, add remotes one after another (up to the game's four),
// forget one, or forget them all and start over. Close the game, WiitarThing, WiinUPro and Dolphin first.
//
// Build (llvm-mingw, from the repository):
//   x86_64-w64-mingw32-clang++ -O2 -static -Iruntime/include Launcher/WiimotePair/wiimote_pair.cpp
//       runtime/src/wiimote_sync_pair.cpp -lbthprops -o native-build/wiimote-pair.exe

#include "wiimote_sync_pair.h"

#include <cctype>
#include <cstdio>

namespace {

char Ask(const char* prompt) {
    std::printf("%s", prompt);
    char line[64] = {};
    if (!std::fgets(line, sizeof(line), stdin)) {
        return 'q';
    }
    for (char* c = line; *c; ++c) {
        if (!std::isspace(static_cast<unsigned char>(*c))) {
            return static_cast<char>(std::tolower(static_cast<unsigned char>(*c)));
        }
    }
    return '\n';  // just Enter
}

void PrintLine(const char* line, void*) {
    std::printf("  %s\n", line);
}

void Forget(const WiimoteSyncPair::Remote& r) {
    std::printf("Forgetting %s %s ... %s\n", r.name.c_str(), WiimoteSyncPair::FormatAddress(r.address).c_str(),
                WiimoteSyncPair::Forget(r.address) ? "done" : "failed");
}

// Pairs remotes one after another until the user stops or four are paired.
void AddRemotes() {
    std::vector<uint64_t> skip;
    for (const auto& r : WiimoteSyncPair::Paired()) {
        skip.push_back(r.address);
    }
    const std::atomic<bool> cancel{false};
    while (skip.size() < 4) {
        std::printf("\n");
        WiimoteSyncPair::Remote paired;
        if (WiimoteSyncPair::PairOne(skip, 60000, cancel, PrintLine, nullptr, paired) != WiimoteSyncPair::Result::Paired) {
            return;
        }
        skip.push_back(paired.address);
        if (skip.size() < 4 && Ask("\nPair another remote? [y/N] ") != 'y') {
            return;
        }
    }
    std::printf("Four remotes are paired: that's all the game uses. Forget one to add another.\n");
}

}  // namespace

int main() {
    uint64_t radio = 0;
    if (!WiimoteSyncPair::RadioAddress(radio)) {
        std::printf("No Bluetooth radio found. Is Bluetooth turned on?\n");
        Ask("\nPress Enter to close.");
        return 1;
    }
    std::printf("Wii Remote pairing. Close the game, WiitarThing, WiinUPro and Dolphin first.\n"
                "This PC's Bluetooth address: %s\n",
                WiimoteSyncPair::FormatAddress(radio).c_str());
    for (;;) {
        const auto remotes = WiimoteSyncPair::Paired();
        std::printf("\nWii Remotes paired with this PC:\n");
        if (remotes.empty()) {
            std::printf("  (none)\n");
        }
        for (size_t i = 0; i < remotes.size(); ++i) {
            std::printf("  %zu. %s %s  %s\n", i + 1, remotes[i].name.c_str(),
                        WiimoteSyncPair::FormatAddress(remotes[i].address).c_str(),
                        remotes[i].connected ? "connected" : "not connected");
        }
        const char c = Ask("\n[A] Add remotes   [R] Remove one   [F] Forget all and pair again   [Q] Quit\n> ");
        if (c == 'a') {
            AddRemotes();
        } else if (c == 'r' && !remotes.empty()) {
            const char n = Ask("Number of the remote to forget: ");
            if (n >= '1' && n < '1' + static_cast<char>(remotes.size())) {
                Forget(remotes[n - '1']);
            }
        } else if (c == 'f' && Ask("Forget every paired Wii Remote? [y/N] ") == 'y') {
            for (const auto& r : remotes) {
                Forget(r);
            }
            AddRemotes();
        } else if (c == 'q') {
            return 0;
        }
    }
}
