// JNI bridge: Kotlin host <-> native core. Also owns the Android platform
// probes (Vulkan loader, AAudio, custom driver validation) so the UI can
// show real device capability instead of assumptions.
#include <jni.h>

#include <dlfcn.h>
#include <sys/system_properties.h>
#include <unistd.h>

#include <cstdint>
#include <cstdio>
#include <string>

#include "core/boot_pipeline.h"
#include "core/elf_loader.h"
#include "core/hle_registry.h"
#include "core/pm4.h"
#include "core/x86_scan.h"
#ifdef ANDRO_WITH_FEX
#include "fex/fex_runner.h"
#endif

namespace {

std::string JString(JNIEnv* env, jstring s) {
    if (!s) return {};
    const char* c = env->GetStringUTFChars(s, nullptr);
    std::string out = c ? c : "";
    if (c) env->ReleaseStringUTFChars(s, c);
    return out;
}

jstring ToJString(JNIEnv* env, const std::string& s) { return env->NewStringUTF(s.c_str()); }

std::string Prop(const char* key) {
    char buf[PROP_VALUE_MAX] = {0};
    if (__system_property_get(key, buf) > 0) return buf;
    return {};
}

}  // namespace

extern "C" {

JNIEXPORT jstring JNICALL Java_com_androemulator_app_NativeBridge_nativeVersion(JNIEnv* env,
                                                                                jobject) {
    return ToJString(env, "AndroEmulator core 0.2.0 (ELF/HLE/PM4/x86-scan/FEXCore)");
}

JNIEXPORT jstring JNICALL Java_com_androemulator_app_NativeBridge_inspectElf(JNIEnv* env, jobject,
                                                                             jstring path) {
    const andro::ElfInfo elf = andro::ParseElfFile(JString(env, path));
    std::string j = "{\"elf\":" + andro::ElfInfoToJson(elf);
    if (!elf.entry_code.empty()) {
        const auto scan = andro::ScanX86(elf.entry_code.data(), elf.entry_code.size());
        j += ",\"entry_scan\":" + andro::X86ScanToJson(scan);
    }
    j += ",\"boot\":" + andro::BootReportToJson(andro::AssessBoot(elf)) + "}";
    return ToJString(env, j);
}

JNIEXPORT jstring JNICALL Java_com_androemulator_app_NativeBridge_hleRegistry(JNIEnv* env,
                                                                              jobject) {
    return ToJString(env, andro::HleRegistryToJson());
}

// Validate a user-supplied custom Vulkan driver (e.g. Mesa Turnip .so):
// it must be an AArch64 ELF shared object before we ever dlopen it.
JNIEXPORT jstring JNICALL Java_com_androemulator_app_NativeBridge_validateDriver(JNIEnv* env,
                                                                                 jobject,
                                                                                 jstring path) {
    const andro::ElfInfo elf = andro::ParseElfFile(JString(env, path));
    const bool arm64 = elf.ok && elf.machine == 183;  // EM_AARCH64
    std::string j = "{\"ok\":";
    j += arm64 ? "true" : "false";
    j += ",\"machine\":" + std::to_string(elf.machine);
    j += ",\"detail\":\"" +
         andro::JsonEscape(arm64 ? "AArch64 ELF shared object -- eligible as a custom "
                                   "Vulkan driver (Turnip/PanVK class)"
                                 : elf.ok ? "ELF but not AArch64 -- cannot load on this device"
                                          : elf.error) +
         "\"}";
    return ToJString(env, j);
}

JNIEXPORT jstring JNICALL Java_com_androemulator_app_NativeBridge_deviceProbe(JNIEnv* env,
                                                                              jobject) {
    std::string j = "{";
    j += "\"soc\":\"" + andro::JsonEscape(Prop("ro.soc.model")) + "\"";
    j += ",\"hardware\":\"" + andro::JsonEscape(Prop("ro.hardware")) + "\"";
    j += ",\"device\":\"" + andro::JsonEscape(Prop("ro.product.device")) + "\"";
    j += ",\"android_sdk\":" + (Prop("ro.build.version.sdk").empty()
                                     ? std::string("0")
                                     : Prop("ro.build.version.sdk"));
    const long pages = sysconf(_SC_PHYS_PAGES);
    const long page_size = sysconf(_SC_PAGESIZE);
    if (pages > 0 && page_size > 0) {
        j += ",\"ram_bytes\":" + std::to_string(int64_t(pages) * page_size);
    }
    j += ",\"cpu_cores\":" + std::to_string(sysconf(_SC_NPROCESSORS_ONLN));

    // Vulkan loader probe (no instance creation: version + extension count).
    void* vk = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
    if (vk) {
        using EnumerateVersion = int (*)(uint32_t*);
        auto* fn = reinterpret_cast<EnumerateVersion>(dlsym(vk, "vkEnumerateInstanceVersion"));
        uint32_t version = 0;
        if (fn && fn(&version) == 0) {
            char buf[64];
            std::snprintf(buf, sizeof(buf), ",\"vulkan\":\"%u.%u.%u\"", version >> 22,
                          (version >> 12) & 0x3FF, version & 0xFFF);
            j += buf;
        } else {
            j += ",\"vulkan\":\"loader present, version query failed\"";
        }
        dlclose(vk);
    } else {
        j += ",\"vulkan\":\"libvulkan.so not loadable\"";
    }

    void* aa = dlopen("libaaudio.so", RTLD_NOW | RTLD_LOCAL);
    j += ",\"aaudio\":";
    j += (aa && dlsym(aa, "AAudio_createStreamBuilder")) ? "true" : "false";
    if (aa) dlclose(aa);

    j += "}";
    return ToJString(env, j);
}

// Phase 2: execute the built-in homebrew x86-64 ELF through FEXCore with
// the libkernel HLE syscall surface. Blocking (JIT compile + run); the UI
// calls this off the main thread.
JNIEXPORT jstring JNICALL Java_com_androemulator_app_NativeBridge_runHomebrew(JNIEnv* env,
                                                                              jobject) {
#ifdef ANDRO_WITH_FEX
    return ToJString(env, andro::RunResultToJson(andro::RunHomebrewTest()));
#else
    return ToJString(env, "{\"ok\":false,\"error\":\"built without FEXCore\"}");
#endif
}

}  // extern "C"
