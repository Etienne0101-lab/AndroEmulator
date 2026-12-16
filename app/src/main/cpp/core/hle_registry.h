#pragma once
// HLE system-library registry.
//
// AndroEmulator does not boot Sony firmware. Like KytyPS5 / SharpEmu / LSX4,
// Orbis OS libraries (libkernel, libSceGnmDriver, ...) are re-implemented
// host-side. This registry is the single source of truth for which guest
// libraries the boot pipeline can satisfy, and at what maturity. A guest
// DT_NEEDED entry that is not at least Stubbed blocks boot with a named
// reason instead of a crash.
#include <string>
#include <vector>

namespace andro {

enum class HleStatus { Missing, Stubbed, Partial, Implemented };

struct HleLibrary {
    std::string name;          // canonical guest name, e.g. "libScePad"
    HleStatus status;
    std::string host_backend;  // what satisfies it on Android
    std::string notes;
};

const std::vector<HleLibrary>& HleRegistry();
// Case-insensitive lookup tolerating ".sprx" / ".so" suffixes. nullptr if unknown.
const HleLibrary* FindHleLibrary(const std::string& guest_name);
const char* HleStatusName(HleStatus s);
std::string HleRegistryToJson();

}  // namespace andro
