#pragma once
// PM4 command-buffer decoder (AMD GCN/RDNA packet format).
//
// PS5 titles submit GPU work as PM4 packets through libSceGnmDriver / AGC.
// The graphics layer translates these to Vulkan. This decoder walks a
// dword stream, classifies Type-0/2/3 packets, and names the common
// Type-3 opcodes so command buffers can be validated and logged before
// any Vulkan submission exists.
#include <cstdint>
#include <string>
#include <vector>

namespace andro {

struct Pm4Packet {
    size_t dword_offset = 0;
    int type = -1;          // 0, 2, 3 (1 is reserved)
    uint32_t opcode = 0;    // Type-3 opcode; register base for Type-0
    uint32_t count = 0;     // payload dwords after the header
    std::string name;
};

struct Pm4Report {
    bool ok = false;
    std::string error;
    std::vector<Pm4Packet> packets;
    size_t draw_packets = 0;      // DRAW_INDEX_* / DRAW_INDIRECT
    size_t dispatch_packets = 0;  // DISPATCH_DIRECT / INDIRECT
    size_t event_packets = 0;     // EVENT_WRITE* / RELEASE_MEM
};

Pm4Report DecodePm4(const uint32_t* dwords, size_t count);
const char* Pm4OpcodeName(uint32_t opcode);
std::string Pm4ReportToJson(const Pm4Report& r, size_t max_packets = 64);

}  // namespace andro
