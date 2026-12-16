package com.androemulator.app

import android.app.Activity
import android.content.Intent
import android.graphics.Color
import android.graphics.Typeface
import android.net.Uri
import android.os.Bundle
import android.provider.OpenableColumns
import android.view.ViewGroup
import android.widget.Button
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.util.concurrent.Executors

/**
 * AndroEmulator host shell (v0.1.0).
 *
 * What works today, for real: device capability probe (Vulkan/AAudio/RAM),
 * decrypted eboot.bin inspection through the native core (ELF parse, HLE
 * coverage, entry-code x86 scan, boot-pipeline assessment), custom Vulkan
 * driver (.so) validation, and a persisted library of inspected titles.
 *
 * What does not exist yet, and is labelled as such in every report: CPU
 * execution (Phase 2, FEXCore integration) and GPU submission (Phase 3,
 * PM4/RDNA2 -> Vulkan). No game runs in this build.
 */
class MainActivity : Activity() {

    private val executor = Executors.newSingleThreadExecutor()
    private lateinit var reportView: TextView
    private lateinit var deviceView: TextView
    private lateinit var libraryView: TextView

    private companion object {
        const val REQ_EBOOT = 1001
        const val REQ_DRIVER = 1002
        const val PREFS = "androemulator"
        const val KEY_LIBRARY = "library_json"
        val BG = Color.rgb(13, 17, 23)
        val CARD = Color.rgb(22, 27, 34)
        val FG = Color.rgb(230, 237, 243)
        val MUTED = Color.rgb(139, 148, 158)
        val ACCENT = Color.rgb(63, 185, 80)
        val WARN = Color.rgb(210, 153, 34)
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        val root = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setBackgroundColor(BG)
            setPadding(dp(16), dp(16), dp(16), dp(24))
        }

        root.addView(title("AndroEmulator"))
        root.addView(body(
            "PS5 translation layer for Android (arm64-v8a, Vulkan 1.3 target).\n" +
                "v0.2.0: FEXCore CPU translation is integrated and verified " +
                "in CI on the homebrew test ELF -- run it on this device " +
                "below. Commercial titles still stop at dynamic linking " +
                "and the Phase 3 GPU/HLE surfaces (see the boot report)."
        ))

        root.addView(section("Device"))
        deviceView = card("Probing…")
        root.addView(deviceView)

        root.addView(section("Title"))
        root.addView(button("Pick decrypted eboot.bin") { pickFile(REQ_EBOOT) })
        root.addView(button("Validate custom Vulkan driver (.so)") { pickFile(REQ_DRIVER) })
        root.addView(body(
            "Supply only a decrypted eboot.bin dumped from your own console. " +
                "Encrypted retail .pkg / SELF files are rejected by design; " +
                "no firmware, keys, or game data are included or downloaded."
        ))

        root.addView(section("Homebrew execution (Phase 2)"))
        root.addView(button("Run homebrew test ELF (FEXCore)") { runHomebrew() })

        root.addView(section("Library"))
        libraryView = card("")
        root.addView(libraryView)

        root.addView(section("Report"))
        reportView = card("Pick an eboot.bin to run the boot-pipeline assessment.")
        root.addView(reportView)

        root.addView(section("HLE system libraries"))
        root.addView(button("Show HLE registry") { showHleRegistry() })

        setContentView(ScrollView(this).apply {
            setBackgroundColor(BG)
            addView(root, ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT))
        })

        refreshDevice()
        refreshLibrary()
    }

    // ---- actions -------------------------------------------------------

    private fun pickFile(request: Int) {
        val intent = Intent(Intent.ACTION_OPEN_DOCUMENT).apply {
            addCategory(Intent.CATEGORY_OPENABLE)
            type = "*/*"
        }
        startActivityForResult(intent, request)
    }

    @Deprecated("framework Activity result API; no AndroidX in this shell")
    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        val uri = data?.data ?: return
        if (resultCode != RESULT_OK) return
        when (requestCode) {
            REQ_EBOOT -> inspectPicked(uri, isDriver = false)
            REQ_DRIVER -> inspectPicked(uri, isDriver = true)
        }
    }

    private fun inspectPicked(uri: Uri, isDriver: Boolean) {
        val name = displayName(uri)
        setReport("Reading $name …")
        executor.execute {
            try {
                val local = copyToCache(uri, name)
                if (isDriver) {
                    val json = JSONObject(NativeBridge.validateDriver(local.absolutePath))
                    val ok = json.optBoolean("ok")
                    runOnUiThread {
                        setReport(
                            "Custom Vulkan driver: $name\n" +
                                (if (ok) "✓ " else "✗ ") + json.optString("detail") +
                                "\n\nDriver loading (Turnip/PanVK via libadrenotools-style " +
                                "injection) is Phase 3; validation is live now."
                        )
                    }
                } else {
                    val json = JSONObject(NativeBridge.inspectElf(local.absolutePath))
                    val text = formatBootReport(name, json)
                    saveToLibrary(name, json)
                    runOnUiThread {
                        setReport(text)
                        refreshLibrary()
                    }
                }
            } catch (e: Exception) {
                runOnUiThread { setReport("Failed to inspect $name: ${e.message}") }
            }
        }
    }

    private fun refreshDevice() {
        executor.execute {
            val text = try {
                val j = JSONObject(NativeBridge.deviceProbe())
                val ramGb = j.optLong("ram_bytes") / 1_000_000_000.0
                buildString {
                    append("Core: ").append(NativeBridge.nativeVersion()).append('\n')
                    append("Device: ").append(j.optString("device"))
                        .append("  SoC: ").append(j.optString("soc").ifEmpty { j.optString("hardware") })
                        .append('\n')
                    append("Android SDK ").append(j.optInt("android_sdk"))
                        .append("  •  ").append(j.optInt("cpu_cores")).append(" cores")
                        .append("  •  RAM %.1f GB".format(ramGb)).append('\n')
                    append("Vulkan loader: ").append(j.optString("vulkan")).append('\n')
                    append("AAudio: ").append(if (j.optBoolean("aaudio")) "available" else "missing")
                    if (ramGb in 0.1..11.0) {
                        append("\n⚠ Under 12 GB RAM: PS5 titles will be memory-constrained.")
                    }
                }
            } catch (e: Exception) {
                "Device probe failed: ${e.message}"
            }
            runOnUiThread { deviceView.text = text }
        }
    }

    private fun runHomebrew() {
        setReport("Executing homebrew x86-64 ELF through FEXCore…")
        Thread {
            val text = try {
                val json = JSONObject(NativeBridge.runHomebrew())
                buildString {
                    append("Homebrew execution: ")
                    append(if (json.optBoolean("ok")) "OK" else "FAILED")
                    append("\nexit code: ").append(json.optInt("exit_code"))
                    append("\nsyscalls: ").append(json.optLong("syscall_count"))
                    append(" (ENOSYS: ").append(json.optLong("enosys_count")).append(")")
                    val out = json.optString("stdout")
                    if (out.isNotEmpty()) append("\nstdout: ").append(out.trim())
                    val err = json.optString("error")
                    if (err.isNotEmpty()) append("\nerror: ").append(err)
                }
            } catch (e: Exception) {
                "Homebrew execution error: ${e.message}"
            }
            runOnUiThread { setReport(text) }
        }.start()
    }

    private fun showHleRegistry() {
        executor.execute {
            val text = try {
                val arr = JSONArray(NativeBridge.hleRegistry())
                buildString {
                    append("Guest library → host backend (maturity)\n\n")
                    for (i in 0 until arr.length()) {
                        val lib = arr.getJSONObject(i)
                        append("• ").append(lib.optString("name"))
                            .append(" [").append(lib.optString("status")).append("]\n")
                            .append("    ").append(lib.optString("host_backend")).append('\n')
                    }
                }
            } catch (e: Exception) {
                "HLE registry failed: ${e.message}"
            }
            runOnUiThread { setReport(text) }
        }
    }

    // ---- report formatting ---------------------------------------------

    private fun formatBootReport(name: String, json: JSONObject): String {
        val elf = json.optJSONObject("elf") ?: JSONObject()
        val boot = json.optJSONObject("boot") ?: JSONObject()
        val scan = json.optJSONObject("entry_scan")
        return buildString {
            append(name).append('\n')
            if (!elf.optBoolean("ok")) {
                append("✗ ").append(elf.optString("error")).append('\n')
                return@buildString
            }
            append("ELF64 ").append(if (elf.optBoolean("is_x86_64")) "x86-64" else "machine ${elf.optInt("machine")}")
                .append("  •  entry ").append(elf.optString("entry"))
                .append("  •  ").append(elf.optInt("segments")).append(" segments\n")
            append("Load span: ").append(mb(elf.optLong("load_span_bytes")))
                .append("  •  executable: ").append(mb(elf.optLong("executable_bytes"))).append('\n')
            val needed = elf.optJSONArray("needed_libraries")
            if (needed != null && needed.length() > 0) {
                append("Needs: ")
                append((0 until needed.length()).joinToString(", ") { needed.optString(it) })
                append('\n')
            }
            if (scan != null) {
                append("Entry scan: ").append(scan.optInt("instructions")).append(" insns, ")
                    .append(scan.optInt("calls")).append(" calls, ")
                    .append(scan.optInt("rip_relative")).append(" RIP-relative, ")
                    .append(scan.optInt("syscalls")).append(" syscalls\n")
            }
            append("\nBoot pipeline:\n")
            val stages = boot.optJSONArray("stages") ?: JSONArray()
            for (i in 0 until stages.length()) {
                val s = stages.getJSONObject(i)
                append(if (s.optBoolean("satisfied")) "✓ " else "✗ ")
                    .append(s.optString("name")).append("\n    ")
                    .append(s.optString("detail")).append('\n')
            }
            append("\nStops at: ").append(boot.optString("blocking_stage"))
        }
    }

    // ---- library persistence -------------------------------------------

    private fun saveToLibrary(name: String, report: JSONObject) {
        val prefs = getSharedPreferences(PREFS, MODE_PRIVATE)
        val arr = try {
            JSONArray(prefs.getString(KEY_LIBRARY, "[]"))
        } catch (e: Exception) {
            JSONArray()
        }
        val elf = report.optJSONObject("elf") ?: JSONObject()
        val boot = report.optJSONObject("boot") ?: JSONObject()
        // Replace any previous entry for the same file name.
        val kept = JSONArray()
        for (i in 0 until arr.length()) {
            val item = arr.optJSONObject(i) ?: continue
            if (item.optString("name") != name) kept.put(item)
        }
        kept.put(JSONObject().apply {
            put("name", name)
            put("ok", elf.optBoolean("ok"))
            put("size", elf.optLong("file_size"))
            put("stops_at", boot.optString("blocking_stage"))
            put("checked_ms", System.currentTimeMillis())
        })
        prefs.edit().putString(KEY_LIBRARY, kept.toString()).apply()
    }

    private fun refreshLibrary() {
        val prefs = getSharedPreferences(PREFS, MODE_PRIVATE)
        val arr = try {
            JSONArray(prefs.getString(KEY_LIBRARY, "[]"))
        } catch (e: Exception) {
            JSONArray()
        }
        libraryView.text = if (arr.length() == 0) {
            "No titles inspected yet."
        } else {
            buildString {
                for (i in 0 until arr.length()) {
                    val item = arr.optJSONObject(i) ?: continue
                    append(if (item.optBoolean("ok")) "✓ " else "✗ ")
                        .append(item.optString("name"))
                        .append("  (").append(mb(item.optLong("size"))).append(")\n")
                        .append("    stops at: ").append(item.optString("stops_at"))
                    if (i < arr.length() - 1) append('\n')
                }
            }
        }
    }

    // ---- file helpers ----------------------------------------------------

    private fun displayName(uri: Uri): String {
        contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)
            ?.use { cursor ->
                if (cursor.moveToFirst()) {
                    val idx = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME)
                    if (idx >= 0) cursor.getString(idx)?.let { return it }
                }
            }
        return uri.lastPathSegment ?: "picked-file"
    }

    private fun copyToCache(uri: Uri, name: String): File {
        val safe = name.replace(Regex("[^A-Za-z0-9._-]"), "_")
        val out = File(cacheDir, safe)
        contentResolver.openInputStream(uri)?.use { input ->
            out.outputStream().use { output -> input.copyTo(output, 1 shl 20) }
        } ?: throw IllegalStateException("cannot open picked file")
        return out
    }

    // ---- tiny view helpers ------------------------------------------------

    private fun dp(v: Int): Int = (v * resources.displayMetrics.density).toInt()
    private fun mb(bytes: Long): String = "%.1f MB".format(bytes / 1_000_000.0)
    private fun setReport(text: String) { reportView.text = text }

    private fun title(text: String) = TextView(this).apply {
        this.text = text
        textSize = 28f
        setTextColor(FG)
        typeface = Typeface.DEFAULT_BOLD
        setPadding(0, 0, 0, dp(4))
    }

    private fun section(text: String) = TextView(this).apply {
        this.text = text.uppercase()
        textSize = 13f
        setTextColor(ACCENT)
        typeface = Typeface.DEFAULT_BOLD
        setPadding(0, dp(20), 0, dp(8))
    }

    private fun body(text: String) = TextView(this).apply {
        this.text = text
        textSize = 14f
        setTextColor(MUTED)
        setPadding(0, dp(4), 0, dp(4))
    }

    private fun card(text: String) = TextView(this).apply {
        this.text = text
        textSize = 14f
        setTextColor(FG)
        typeface = Typeface.MONOSPACE
        setBackgroundColor(CARD)
        setPadding(dp(12), dp(12), dp(12), dp(12))
        layoutParams = LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT)
    }

    private fun button(text: String, onClick: () -> Unit) = Button(this).apply {
        this.text = text
        isAllCaps = false
        setOnClickListener { onClick() }
        layoutParams = LinearLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT
        ).apply { bottomMargin = dp(8) }
    }
}
