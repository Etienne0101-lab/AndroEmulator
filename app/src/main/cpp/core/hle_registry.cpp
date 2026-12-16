#include "hle_registry.h"

#include <algorithm>
#include <cctype>
#include "elf_loader.h"  // JsonEscape

namespace andro {

const std::vector<HleLibrary>& HleRegistry() {
    // Maturity is deliberately conservative: Stubbed = name is recognised and
    // a no-op/ENOSYS surface is planned; nothing here claims a working
    // implementation until code lands with tests. See docs/ROADMAP.md.
    static const std::vector<HleLibrary> kRegistry = {
        {"libkernel", HleStatus::Partial, "native HLE syscall dispatcher (Phase 2 minimum)",
         "Core Orbis kernel surface: sceKernel* + FreeBSD syscall gate"},
        {"libSceLibcInternal", HleStatus::Stubbed, "bionic libc thunk", "Guest libc imports"},
        {"libSceGnmDriver", HleStatus::Stubbed, "PM4 -> Vulkan 1.3 translation",
         "Graphics command submission; PM4 decoder exists, Vulkan backend is Phase 3"},
        {"libSceAgc", HleStatus::Missing, "PM4 -> Vulkan 1.3 translation",
         "PS5 AGC graphics API, successor to GNM"},
        {"libSceVideoOut", HleStatus::Stubbed, "ANativeWindow + Vulkan swapchain",
         "Display buffers / flip"},
        {"libScePad", HleStatus::Stubbed, "Android GameController / touch overlay",
         "DualSense input"},
        {"libSceAudioOut", HleStatus::Stubbed, "AAudio direct thunk", "Low-latency audio output"},
        {"libSceAudioIn", HleStatus::Missing, "AAudio input", "Microphone input"},
        {"libSceNet", HleStatus::Missing, "bionic sockets", "Networking"},
        {"libSceNpManager", HleStatus::Missing, "offline stub identity", "PSN -- offline only"},
        {"libSceSaveData", HleStatus::Stubbed, "app-private storage", "Save slots"},
        {"libSceSystemService", HleStatus::Stubbed, "Android lifecycle", "Focus / suspend events"},
        {"libSceUserService", HleStatus::Stubbed, "local profile", "User identity, offline"},
        {"libSceIme", HleStatus::Missing, "Android IME", "On-screen keyboard"},
        {"libSceFont", HleStatus::Missing, "bundled open font", "System fonts"},
        {"libSceAvPlayer", HleStatus::Missing, "MediaCodec", "Video playback"},
        {"libSceRtc", HleStatus::Stubbed, "CLOCK_REALTIME", "Real-time clock"},
        {"libSceRandom", HleStatus::Stubbed, "getrandom(2)", "Entropy"},
        {"libScePosix", HleStatus::Stubbed, "bionic POSIX thunk", "POSIX surface"},
    };
    return kRegistry;
}

namespace {
std::string Normalize(std::string s) {
    for (const char* suffix : {".sprx", ".so", ".prx"}) {
        const std::string suf = suffix;
        if (s.size() > suf.size() &&
            std::equal(suf.rbegin(), suf.rend(), s.rbegin(),
                       [](char a, char b) { return std::tolower(a) == std::tolower(b); })) {
            s.erase(s.size() - suf.size());
            break;
        }
    }
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return char(std::tolower(c)); });
    return s;
}
}  // namespace

const HleLibrary* FindHleLibrary(const std::string& guest_name) {
    const std::string want = Normalize(guest_name);
    for (const auto& lib : HleRegistry()) {
        if (Normalize(lib.name) == want) return &lib;
    }
    return nullptr;
}

const char* HleStatusName(HleStatus s) {
    switch (s) {
        case HleStatus::Missing: return "missing";
        case HleStatus::Stubbed: return "stubbed";
        case HleStatus::Partial: return "partial";
        case HleStatus::Implemented: return "implemented";
    }
    return "unknown";
}

std::string HleRegistryToJson() {
    std::string j = "[";
    bool first = true;
    for (const auto& lib : HleRegistry()) {
        if (!first) j += ",";
        first = false;
        j += "{\"name\":\"" + JsonEscape(lib.name) + "\",\"status\":\"" +
             HleStatusName(lib.status) + "\",\"host_backend\":\"" +
             JsonEscape(lib.host_backend) + "\",\"notes\":\"" + JsonEscape(lib.notes) + "\"}";
    }
    j += "]";
    return j;
}

}  // namespace andro
