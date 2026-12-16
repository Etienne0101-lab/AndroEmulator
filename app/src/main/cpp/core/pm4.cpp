#include "pm4.h"

#include "elf_loader.h"  // JsonEscape

namespace andro {

// PM4 Type-3 opcodes (AMD GCN/RDNA public packet definitions).
const char* Pm4OpcodeName(uint32_t opcode) {
    switch (opcode) {
        case 0x10: return "NOP";
        case 0x11: return "SET_BASE";
        case 0x12: return "CLEAR_STATE";
        case 0x13: return "INDEX_BUFFER_SIZE";
        case 0x14: return "DISPATCH_DIRECT";
        case 0x15: return "DISPATCH_INDIRECT";
        case 0x16: return "ATOMIC_GDS";
        case 0x17: return "OCCLUSION_QUERY";
        case 0x18: return "SET_PREDICATION";
        case 0x19: return "REG_RMW";
        case 0x1A: return "COND_EXEC";
        case 0x1B: return "PRED_EXEC";
        case 0x1C: return "DRAW_INDIRECT";
        case 0x1D: return "DRAW_INDEX_INDIRECT";
        case 0x1E: return "INDEX_BASE";
        case 0x1F: return "DRAW_INDEX_2";
        case 0x20: return "CONTEXT_CONTROL";
        case 0x21: return "INDEX_TYPE";
        case 0x22: return "DRAW_INDEX";
        case 0x23: return "DRAW_INDEX_AUTO";
        case 0x24: return "DRAW_INDEX_OFFSET_2";
        case 0x25: return "DRAW_INDEX_OFFSET";
        case 0x26: return "WRITE_DATA";
        case 0x27: return "DRAW_INDIRECT_MULTI";
        case 0x28: return "DRAW_INDEX_AUTO_MULTI";
        case 0x29: return "NUM_INSTANCES";
        case 0x2A: return "DRAW_INDEX_MULTI_AUTO";
        case 0x2C: return "WAIT_REG_MEM";
        case 0x2D: return "INDIRECT_BUFFER";
        case 0x2E: return "INDIRECT_BUFFER_CNST";
        case 0x2F: return "MODE_CONTROL";
        case 0x31: return "DMA_DATA";
        case 0x32: return "ACQUIRE_MEM";
        case 0x33: return "REWIND";
        case 0x35: return "LOAD_CONFIG_REG";
        case 0x36: return "LOAD_CONTEXT_REG";
        case 0x37: return "LOAD_SH_REG";
        case 0x38: return "LOAD_UCONFIG_REG";
        case 0x39: return "LOAD_CONST_RAM";
        case 0x3A: return "WRITE_CONST_RAM";
        case 0x3B: return "DUMP_CONST_RAM";
        case 0x3C: return "INCREMENT_DE_COUNTER";
        case 0x3D: return "INCREMENT_CE_COUNTER";
        case 0x3E: return "WAIT_ON_CE_COUNTER";
        case 0x40: return "COPY_DATA";
        case 0x41: return "CP_DMA";
        case 0x42: return "PFP_SYNC_ME";
        case 0x43: return "SURFACE_SYNC";
        case 0x44: return "COND_WRITE";
        case 0x45: return "EVENT_WRITE";
        case 0x46: return "EVENT_WRITE_EOP";
        case 0x47: return "EVENT_WRITE_EOS";
        case 0x49: return "RELEASE_MEM";
        case 0x4A: return "PREAMBLE_CNTL";
        case 0x4C: return "PREAMBLE_BEGIN";
        case 0x4D: return "PREAMBLE_END";
        case 0x50: return "SET_CONFIG_REG";
        case 0x51: return "SET_CONTEXT_REG";
        case 0x52: return "SET_SH_REG";
        case 0x53: return "SET_UCONFIG_REG";
        case 0x54: return "SET_RESOURCE";
        case 0x55: return "SET_ALU_CONST";
        case 0x56: return "SET_LOOP_CONST";
        case 0x57: return "SET_BOOL_CONST";
        case 0x58: return "SET_SAMPLER";
        case 0x59: return "SET_VTX_RESOURCE";
        case 0x5A: return "SET_RESOURCE_TABLE";
        case 0x5B: return "SET_VTX_RESOURCE_TABLE";
        case 0x5C: return "SET_GS_RESOURCE";
        case 0x5D: return "SET_GS_SAMPLER";
        case 0x5E: return "SET_GS_ALU_CONST";
        case 0x5F: return "SET_GS_LOOP_CONST";
        case 0x60: return "SET_GS_BOOL_CONST";
        case 0x61: return "SET_PS_RESOURCE";
        case 0x62: return "SET_PS_SAMPLER";
        case 0x63: return "SET_PS_ALU_CONST";
        case 0x64: return "SET_PS_LOOP_CONST";
        case 0x65: return "SET_PS_BOOL_CONST";
        case 0x68: return "SET_CONTEXT_REG_INDIRECT";
        case 0x69: return "SET_SH_REG_INDIRECT";
        case 0x6A: return "SET_UCONFIG_REG_INDIRECT";
        case 0x6B: return "SET_CONFIG_REG_INDIRECT";
        case 0x6C: return "SET_CONTEXT_REG_PAIRS";
        case 0x6D: return "SET_SH_REG_PAIRS";
        case 0x6E: return "SET_UCONFIG_REG_PAIRS";
        case 0x6F: return "SET_CONFIG_REG_PAIRS";
        case 0x70: return "SET_CONTEXT_REG_PAIRS_PACKED";
        case 0x71: return "SET_SH_REG_PAIRS_PACKED";
        case 0x72: return "SET_UCONFIG_REG_PAIRS_PACKED";
        case 0x73: return "SET_CONFIG_REG_PAIRS_PACKED";
        case 0x76: return "SET_SH_REG_OFFSET";
        case 0x77: return "SET_CONTEXT_REG_OFFSET";
        case 0x78: return "SET_UCONFIG_REG_OFFSET";
        case 0x79: return "SET_CONFIG_REG_OFFSET";
        case 0x7A: return "SET_CONTEXT_REG_INDIRECT_N";
        case 0x7B: return "SET_SH_REG_INDIRECT_N";
        case 0x7C: return "SET_UCONFIG_REG_INDIRECT_N";
        case 0x7D: return "SET_CONFIG_REG_INDIRECT_N";
        case 0x80: return "SET_CONTEXT_REG_PAIRS_PACKED_N";
        case 0x81: return "SET_SH_REG_PAIRS_PACKED_N";
        case 0x82: return "SET_UCONFIG_REG_PAIRS_PACKED_N";
        case 0x83: return "SET_CONFIG_REG_PAIRS_PACKED_N";
        default: return "UNKNOWN";
    }
}

Pm4Report DecodePm4(const uint32_t* dwords, size_t count) {
    Pm4Report r;
    size_t i = 0;
    while (i < count) {
        const uint32_t header = dwords[i];
        Pm4Packet pkt;
        pkt.dword_offset = i;
        pkt.type = int(header >> 30);
        if (pkt.type == 3) {
            pkt.opcode = (header >> 8) & 0xFF;
            pkt.count = ((header >> 16) & 0x3FFF) + 1;  // payload dwords
            pkt.name = Pm4OpcodeName(pkt.opcode);
            if (pkt.opcode >= 0x1C && pkt.opcode <= 0x2B && pkt.opcode != 0x1E &&
                pkt.opcode != 0x20 && pkt.opcode != 0x21 && pkt.opcode != 0x26 &&
                pkt.opcode != 0x29)
                ++r.draw_packets;
            if (pkt.opcode == 0x14 || pkt.opcode == 0x15) ++r.dispatch_packets;
            if (pkt.opcode == 0x45 || pkt.opcode == 0x46 || pkt.opcode == 0x47 ||
                pkt.opcode == 0x49)
                ++r.event_packets;
        } else if (pkt.type == 0) {
            pkt.opcode = header & 0xFFFF;               // register offset
            pkt.count = ((header >> 16) & 0x3FFF) + 1;
            pkt.name = "SET_REG";
        } else if (pkt.type == 2) {
            pkt.count = 0;
            pkt.name = "FILLER";
        } else {
            r.error = "reserved PM4 packet type 1 at dword " + std::to_string(i);
            return r;
        }
        if (i + 1 + pkt.count > count) {
            r.error = "truncated PM4 packet at dword " + std::to_string(i) + " (" + pkt.name +
                      " claims " + std::to_string(pkt.count) + " payload dwords)";
            return r;
        }
        r.packets.push_back(pkt);
        i += 1 + pkt.count;
    }
    r.ok = true;
    return r;
}

std::string Pm4ReportToJson(const Pm4Report& r, size_t max_packets) {
    std::string j = "{\"ok\":";
    j += r.ok ? "true" : "false";
    if (!r.error.empty()) j += ",\"error\":\"" + JsonEscape(r.error) + "\"";
    j += ",\"packet_count\":" + std::to_string(r.packets.size());
    j += ",\"draw_packets\":" + std::to_string(r.draw_packets);
    j += ",\"dispatch_packets\":" + std::to_string(r.dispatch_packets);
    j += ",\"event_packets\":" + std::to_string(r.event_packets);
    j += ",\"packets\":[";
    const size_t n = std::min(r.packets.size(), max_packets);
    for (size_t i = 0; i < n; ++i) {
        if (i) j += ",";
        const auto& p = r.packets[i];
        j += "{\"offset\":" + std::to_string(p.dword_offset) +
             ",\"type\":" + std::to_string(p.type) + ",\"name\":\"" + p.name +
             "\",\"count\":" + std::to_string(p.count) + "}";
    }
    j += "]}";
    return j;
}

}  // namespace andro
