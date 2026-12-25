# Laidroid 5.0 — Lailang on Android

New Laidroid app built from scratch: a modern **glassmorphism** UI (frosted-glass translucent cards with light
borders and soft shadows over a colorful gradient backdrop, Instagram-style
gradient icons for every screen/feature/language/file type, pill bottom
navigation, adaptive launcher icon with the </> Lailang mark) with a real
on-device Lailang engine.

- Site: https://otmantiknolo-dot.github.io/lailang-V1/
- Web IDE: https://otmantiknolo-dot.github.io/lailang-V1/editor.html

## Features

- **Bottom navigation**: الرئيسية (Home) • المشاريع (Projects) • المحرر
  (Editor) • الأمثلة (Examples) • المزيد (More: Terminal, Lessons,
  Libraries, Snippets, Settings).
- **Theme follows the phone** (dark/light auto), switchable in settings.
- **UI languages**: Darija (Arabic script, default), العربية, Français, English.
- **VS Code-style projects**: open a large project folder (Storage Access
  Framework), file-tree explorer, tabs, find & replace, search in project,
  import files, create/rename/delete/share, auto-save, recent projects.
- **Editor**: line numbers, syntax highlighting per language, symbol
  shortcut bar for phone typing, font-size setting, share code, copyable output.
- **Terminal**: Linux shell in the app sandbox (Android is built on the
  Linux kernel) — `ls cd pwd cat mkdir echo uname ...` — plus Lailang
  commands routed to the native engine:
  `lailang file.lai`, `lailang --version`,
  `lailang arduino sketch.lai --board uno`. Command history + clear.
- **Lessons**: curriculum in order (الطباعة والمتغيرات → الشروط → الحلقات →
  القوائم → النصوص → الدوال) with try-it code.
- **Libraries**: the defensive security pack (`chabaka`, `toghrat`,
  `antivirus`, `himaya`, `ittisal_amin`, `fakkh`) bundled in assets and
  installed on first run, so `jib chabaka` works.

## Giant features

- **Command Palette** (⌘): fuzzy-search every action.
- **Templates gallery**: web app, guess-number game, bot, security scanner,
  poubelle intelligente (Arduino), XOR neural net.
- **Arduino Mode**: board picker (Uno/Nano/Mega/Leonardo/ESP32/ESP8266),
  convert current Lailang sketch to C on-device; Serial Monitor placeholder
  (needs USB OTG).
- **laipm Packages UI**: installed security-pack modules + hub catalog.
- **Lailang Assistant**: built-in help topics (tba3, variables, nas, dalla,
  server, Web IDE) wired to lessons.
- **Code outline** (dalla/klas/function list, tap to jump), **statistics &
  achievements** (lines, runs, badges), **export project as ZIP** (share),
  snippets library, autocomplete-ready keyword/builtin registry per language.

## Languages

| Language | Editing/highlighting | Running |
|---|---|---|
| Lailang | ✅ | ✅ on-device, real C++ engine via JNI |
| JavaScript | ✅ | ✅ WebView, console captured |
| HTML/CSS | ✅ | ✅ live preview WebView |
| Python, C/Arduino, C++, Rust, C# | ✅ registered + examples | ⏳ coming soon |

### Language-plugin architecture (ready for more languages)

All language support lives in one registry:
`app/src/main/java/com/lailang/laidroid/LangPlugins.kt`.

Adding a language = adding **one** `LangPlugin` entry to `LangPlugins.all`
(id, name, extensions, highlight keywords/builtins, line comment, runner
type, accent color, glyph, starter code, examples). The editor, file tree,
run button, new-file dialog and examples screen all read from the registry —
no other code changes needed. To make a "coming soon" language runnable,
implement its runner and change its `runner` type.

## Native engine

`app/src/main/cpp/CMakeLists.txt` compiles the real Lailang engine from
`../../src` (excluding `main.cpp` / `wasm_bridge.cpp`) for arm64-v8a and
armeabi-v7a. `bridge.cpp` exposes `runCode`, `transpileArduino`,
`version`, `stop`, `setLibsDir` to `com.lailang.laidroid.LailangEngine`.

## Build

Requirements: JDK 17, Android SDK platform 34, build-tools 34, NDK 26,
CMake 3.22, Gradle 8.7.

```bash
export JAVA_HOME=/path/to/jdk17
export ANDROID_HOME=/path/to/android-sdk
gradle assembleDebug
# APK: app/build/outputs/apk/debug/app-debug.apk
```

Zero external dependencies (no AndroidX): SAF via DocumentsContract,
custom file provider. If Gradle's daemon cannot run (sandbox blocks
localhost TCP), use the manual pipeline instead — same result:

```bash
./build-manual.sh   # cmake/NDK + aapt2 + kotlinc + d8 + zipalign + apksigner
```

Package `com.lailang.laidroid`, versionName 5.0, minSdk 24, targetSdk 34.
Debug builds are unsigned (installable for testing; sign for release).
