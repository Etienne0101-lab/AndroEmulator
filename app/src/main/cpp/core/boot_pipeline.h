#pragma once
// Boot pipeline assessment: given a parsed guest ELF, walk the stages a
// real boot needs and report exactly where it stops and why. This keeps
// the app honest -- every stage is either satisfied by code that exists
// in this repo, or named as the next integration step.
#include <string>
#include <vector>
#include "elf_loader.h"

namespace andro {

struct BootStage {
    std::string name;
    bool satisfied = false;
    std::string detail;
};

struct BootReport {
    std::vector<BootStage> stages;
    bool ready_to_execute = false;
    std::string blocking_stage;  // first unsatisfied stage, empty if none
};

BootReport AssessBoot(const ElfInfo& elf);
std::string BootReportToJson(const BootReport& r);

}  // namespace andro
