package com.androemulator.app

/** JNI surface over the native core (app/src/main/cpp). All returns are JSON. */
object NativeBridge {
    init {
        System.loadLibrary("androemulator")
    }

    external fun nativeVersion(): String

    /** ELF parse + entry-code x86 scan + boot-pipeline assessment for [path]. */
    external fun inspectElf(path: String): String

    /** HLE system-library registry with per-library maturity. */
    external fun hleRegistry(): String

    /** Check a user-supplied custom Vulkan driver .so is loadable (AArch64 ELF). */
    external fun validateDriver(path: String): String

    /** Phase 2: execute the built-in homebrew x86-64 ELF via FEXCore. Blocking. */
    external fun runHomebrew(): String

    /** SoC, RAM, cores, Vulkan loader version, AAudio availability. */
    external fun deviceProbe(): String
}
