#include "interpreter.hpp"
#include "laic_codec.hpp"
#include "stdlib_arduino.hpp"
#include "stdlib_web.hpp"
#include "vm.hpp"
#include "lexer.hpp"
#include "parser.hpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <cerrno>
#include <cstring>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {

// Run a command from an argv vector WITHOUT a shell, so paths containing
// spaces or shell metacharacters are passed through verbatim.
// Returns the child's exit code, or 1 if it could not be started / was
// killed by a signal.
int run_command_argv(const std::vector<std::string>& argv) {
    if (argv.empty()) return 1;
#if defined(_WIN32)
    // Windows has no execvp; CreateProcess takes one command-line string,
    // so quote each argument following the CommandLineToArgvW rules.
    auto quote = [](const std::string& arg) {
        if (!arg.empty() && arg.find_first_of(" \t\"") == std::string::npos) return arg;
        std::string out = "\"";
        size_t backslashes = 0;
        for (char c : arg) {
            if (c == '\\') { backslashes++; continue; }
            if (c == '"') out.append(backslashes * 2 + 1, '\\');
            else out.append(backslashes, '\\');
            backslashes = 0;
            out += c;
        }
        out.append(backslashes * 2, '\\');
        out += '"';
        return out;
    };
    std::string cmdline;
    for (size_t i = 0; i < argv.size(); ++i) {
        if (i > 0) cmdline += ' ';
        cmdline += quote(argv[i]);
    }
    STARTUPINFOA si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::vector<char> buf(cmdline.begin(), cmdline.end());
    buf.push_back('\0');
    if (!CreateProcessA(nullptr, buf.data(), nullptr, nullptr, FALSE, 0,
                        nullptr, nullptr, &si, &pi)) {
        std::cerr << "[Khata] Ma qdernach nchaghlo: " << argv[0]
                  << " (error " << GetLastError() << ")\n";
        return 1;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return static_cast<int>(code);
#else
    pid_t pid = fork();
    if (pid < 0) {
        std::cerr << "[Khata] fork fchal: " << std::strerror(errno) << "\n";
        return 1;
    }
    if (pid == 0) {
        std::vector<char*> cargv;
        cargv.reserve(argv.size() + 1);
        for (const auto& a : argv) cargv.push_back(const_cast<char*>(a.c_str()));
        cargv.push_back(nullptr);
        execvp(cargv[0], cargv.data());
        std::fprintf(stderr, "[Khata] Ma qdernach nchaghlo %s: %s\n",
                     argv[0].c_str(), std::strerror(errno));
        _exit(127);
    }
    int status = 0;
    pid_t w;
    do { w = waitpid(pid, &status, 0); } while (w < 0 && errno == EINTR);
    if (w < 0) {
        std::cerr << "[Khata] waitpid fchal: " << std::strerror(errno) << "\n";
        return 1;
    }
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status))
        std::cerr << "[Khata] " << argv[0] << " twaqqaf b signal "
                  << WTERMSIG(status) << "\n";
    return 1;
#endif
}

struct CliOptions {
    bool use_vm = true;        // VM default; --no-vm = interpreter
    bool allow_shell = false;  // --allow-shell (enables amri())
    std::vector<std::string> positional;
};

// Flags may appear anywhere: before/after the file or the subcommand,
// e.g. `lailang --vm --allow-shell file.lai`, `lailang file.lai --vm`,
// `lailang build --allow-shell file.lai`. --vm/--no-vm: last one wins.
CliOptions parse_cli(int argc, char* argv[]) {
    CliOptions opts;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--vm") opts.use_vm = true;
        else if (a == "--no-vm") opts.use_vm = false;
        else if (a == "--allow-shell") opts.allow_shell = true;
        else opts.positional.push_back(a);
    }
    return opts;
}

void print_diagnostic(const std::string& file_name, const std::string& source, const std::string& msg, int line, const std::vector<std::string>& trace = {}) {
    std::cerr << "\n\033[31m[Khata]\033[0m " << msg << "\n";
    if (line > 0) {
        std::cerr << "  --> " << file_name << ":" << line << "\n";
        std::istringstream iss(source); std::string cur; int idx = 1;
        while (std::getline(iss, cur)) {
            if (idx == line) { std::cerr << "   " << line << " | " << cur << "\n     | ^^^\n"; break; }
            idx++;
        }
    }
    if (!trace.empty()) {
        std::cerr << "  \033[33mStack Trace:\033[0m\n";
        for (const auto& frame : trace) std::cerr << "    at " << frame << "\n";
    }
}

void run_source(const std::string& source, lailang::Interpreter& interp, const std::string& base_dir) {
    lailang::Lexer lexer(source); auto tokens = lexer.tokenize();
    lailang::Parser parser(std::move(tokens)); auto stmts = parser.parse();
    interp.execute(stmts, base_dir);
}

// Compile the whole program to bytecode and run it on the VM (default).
// A construct the VM cannot compile falls back to the tree-walk
// interpreter with a clear note on stderr; it never crashes or mis-runs.
void run_source_vm(const std::string& source, lailang::Interpreter& interp,
                   const std::string& base_dir = ".") {
    lailang::Lexer lexer(source); auto tokens = lexer.tokenize();
    lailang::Parser parser(std::move(tokens)); auto stmts = parser.parse();
    std::string reason; int err_line = 0;
    auto chunk = lailang::compile_program_to_bytecode(stmts, &reason, &err_line);
    if (!chunk) {
        std::cerr << "[VM] Had l-barnamaj fih haja ma mde3omach f VM (" << reason
                  << (err_line > 0 ? ", satr " + std::to_string(err_line) : "")
                  << "); ghadi ykhdem b l-mofassir.\n";
        interp.execute(stmts, base_dir);
        return;
    }
    interp.set_current_dir(base_dir);
    // stmts must stay alive while running: chunks reference AST nodes.
    lailang::run_bytecode_vm(interp, *chunk, {}, interp.globals(), 0);
}

void run_repl(bool use_vm) {
    std::cout << "Lailang 8.0.0 (Apex Production Edition) — Kteb 'khroj' bach tkhroj.\n";
    lailang::Interpreter interp; interp.set_use_vm(use_vm); std::string line;
    while (true) {
        std::cout << "lai> "; if (!std::getline(std::cin, line)) break;
        if (line == "khroj" || line == "exit") break;
        if (line.empty()) continue;
        try {
            if (use_vm) run_source_vm(line + "\n", interp);
            else run_source(line + "\n", interp, ".");
        }
        catch (const lailang::RuntimeError& e) { print_diagnostic("<repl>", line, e.what(), e.line, e.trace); }
        catch (const std::exception& e) { std::cerr << "[Khata] " << e.what() << "\n"; }
    }
}
std::string find_runtime_src_dir() {
    std::vector<std::string> cands = {"./src", "/usr/local/share/lailang/src"};
    if (const char* h = std::getenv("HOME")) cands.push_back(std::string(h) + "/.lailang/src");
    for (const auto& d : cands) if (std::filesystem::exists(d + "/interpreter.cpp")) return d;
    return "";
}
int cmd_pack(const std::string& input_file, const std::string& output_file) {
    std::ifstream in(input_file);
    if (!in) { std::cerr << "[Khata] Ma ymknch nftah l-milaf: " << input_file << "\n"; return 1; }
    std::ostringstream ss; ss << in.rdbuf();
    std::string packed = lailang::laic_encode(ss.str());
    std::ofstream out(output_file, std::ios::binary);
    if (!out) { std::cerr << "[Khata] Ma ymknch nkteb l-milaf: " << output_file << "\n"; return 1; }
    out.write(packed.data(), static_cast<std::streamsize>(packed.size()));
    std::cout << "[Lailang 8.0 Pack] T-chaffar l-milaf -> " << output_file << " (" << packed.size() << " bytes)\n";
    return 0;
}

int cmd_build(const std::string& input_file, const std::string& output_bin, bool allow_shell) {
    std::ifstream in(input_file); if (!in) { std::cerr << "[Khata] Ma ymknch nftah: " << input_file << "\n"; return 1; }
    std::ostringstream ss; ss << in.rdbuf(); std::string src = ss.str();
    if (lailang::laic_is_packed(src)) src = lailang::laic_decode(src);
    std::string rdir = find_runtime_src_dir();
    if (rdir.empty()) { std::cerr << "[Khata] Ma lqitch runtime src/\n"; return 1; }
    std::filesystem::path tmp_cpp = std::filesystem::temp_directory_path() /
        ("lailang_aot_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".cpp");
    {
        std::ofstream out(tmp_cpp);
        if (!out) { std::cerr << "[Khata] Ma ymknch nkteb milaf mo2aqat\n"; return 1; }
        out << "#include \"interpreter.hpp\"\n#include \"lexer.hpp\"\n#include \"parser.hpp\"\n"
               "#include \"stdlib_web.hpp\"\n#include <iostream>\n#include <string>\nint main() {\n"
            << "    lailang::lailang_set_allow_shell(" << (allow_shell ? "true" : "false") << ");\n"
            << "    static const unsigned char kCode[] = {";
        for (size_t i = 0; i < src.size(); ++i) { if (i > 0) out << ","; out << static_cast<unsigned int>(static_cast<unsigned char>(src[i])); }
        out << "};\n    std::string source(reinterpret_cast<const char*>(kCode), " << src.size() << ");\n    lailang::Interpreter interp;\n    try { lailang::Lexer l(source); auto t=l.tokenize(); lailang::Parser p(std::move(t)); auto s=p.parse(); interp.execute(s, \".\"); } catch (const std::exception& e) { std::cerr << \"[Khata] \" << e.what() << \"\\n\"; return 1; }\n    return 0;\n}\n";
    }
    // Every runtime .cpp except the CLI itself and the WASM bridge,
    // so the link does not silently miss a stdlib translation unit.
    std::vector<std::string> runtime_srcs;
    std::error_code ec;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(rdir, ec)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".cpp") continue;
        std::string name = entry.path().filename().string();
        if (name == "main.cpp" || name == "wasm_bridge.cpp") continue;
        runtime_srcs.push_back(entry.path().string());
    }
    if (runtime_srcs.empty()) { std::cerr << "[Khata] Ma lqitch runtime src/\n"; return 1; }

    std::vector<std::string> cmd = {"g++", "-std=c++20", "-O3",
#if !defined(_WIN32)
        "-march=native",
#endif
        "-pthread", "-I" + rdir, tmp_cpp.string()};
    cmd.insert(cmd.end(), runtime_srcs.begin(), runtime_srcs.end());
#if !defined(_WIN32)
    cmd.push_back("-ldl");
#endif
    cmd.push_back("-o");
    cmd.push_back(output_bin);
    std::cout << "[Lailang Build] Compiling " << input_file << " -> " << output_bin << " ...\n";
    int rc = run_command_argv(cmd);
    std::filesystem::remove(tmp_cpp, ec);
    if (rc == 0) std::cout << "\033[32m[Najah]\033[0m Binary jahiz: ./" << output_bin << "\n";
    else std::cerr << "[Khata] Build fchal (g++ rja3 b " << rc << ")\n";
    return rc == 0 ? 0 : 1;
}
// lailang arduino sketch.lai [-o sketch.ino] [--board uno]
// Converts a Lailang Arduino sketch directly to Arduino C/C++ (.ino).
// Without -o the generated C code is printed to stdout.
int cmd_arduino(const std::vector<std::string>& args) {
    if (args.size() < 2) { std::cerr << "Isti3mal: lailang arduino <sketch.lai> [-o sketch.ino] [--board uno|nano|mega|leonardo|esp32|esp8266]\n"; return 1; }
    std::string input_file = args[1], output_file, board = "uno";
    for (size_t i = 2; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (a == "-o" && i + 1 < args.size()) output_file = args[++i];
        else if (a == "--board" && i + 1 < args.size()) board = args[++i];
        else { std::cerr << "[Khata] Ikhtiyar ma m3rofch: " << a << "\n"; return 1; }
    }
    std::ifstream in(input_file);
    if (!in) { std::cerr << "[Khata] Ma ymknch nftah l-milaf: " << input_file << "\n"; return 1; }
    std::ostringstream ss; ss << in.rdbuf();
    std::string ino = "// Board: " + board + " | Generated by Lailang (lailang arduino)\n"
                    + lailang::arduino_transpile_source(ss.str());
    if (output_file.empty()) { std::cout << ino; return 0; }
    std::ofstream out(output_file);
    if (!out) { std::cerr << "[Khata] Ma ymknch nkteb l-milaf: " << output_file << "\n"; return 1; }
    out << ino;
    std::cout << "\033[32m[Najah]\033[0m Arduino sketch jahiz: " << output_file << " (board: " << board << ")\n";
    return 0;
}
int cmd_test(const std::string& test_file) {
    std::filesystem::path p(test_file); std::ifstream in(p);
    if (!in) { std::cerr << "[Khata] Ma ymknch nftah: " << test_file << "\n"; return 1; }
    std::ostringstream ss; ss << in.rdbuf(); std::string source = ss.str();
    if (lailang::laic_is_packed(source)) source = lailang::laic_decode(source);
    lailang::Interpreter interp;
    try { run_source(source, interp, p.has_parent_path() ? p.parent_path().string() : "."); }
    catch (const lailang::RuntimeError& e) { print_diagnostic(test_file, source, e.what(), e.line, e.trace); return 1; }
    catch (const std::exception& e) { std::cerr << "[Khata] " << e.what() << "\n"; return 1; }
    int passed = 0, failed = 0;
    for (const auto& [name, val] : interp.globals()->entries()) {
        if (name.rfind("test_", 0) == 0 && std::holds_alternative<std::shared_ptr<lailang::LailangFunc>>(val.data)) {
            auto t0 = std::chrono::steady_clock::now();
            try { interp.call_value(val, {}, 0); auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count(); std::cout << "  \033[32m[PASS]\033[0m " << name << " (" << ms << "ms)\n"; passed++; }
            catch (const lailang::RuntimeError& e) { std::cout << "  \033[31m[FAIL]\033[0m " << name << " — " << e.what() << " (line " << e.line << ")\n"; failed++; }
            catch (const std::exception& e) { std::cout << "  \033[31m[FAIL]\033[0m " << name << " — " << e.what() << "\n"; failed++; }
        }
    }
    std::cout << "\nNatija: " << passed << " passed, " << failed << " failed.\n";
    return failed > 0 ? 1 : 0;
}

void print_help() {
    std::cout <<
        "Isti3mal:\n"
        "  lailang [--vm|--no-vm] [--allow-shell] <file.lai>\n"
        "  lailang build [--allow-shell] <file.lai> [-o out]\n"
        "  lailang pack <file.lai> [-o out.laic]\n"
        "  lailang test [--allow-shell] <file.lai>\n"
        "  lailang arduino <sketch.lai> [-o sketch.ino] [--board uno]\n"
        "  lailang            (REPL; --vm kaykhdem hta hna)\n"
        "\nIkhtiyarat (ymkn ykono f ay blasa, qbel aw b3d l-milaf):\n"
        "  --vm           Chaghel l-barnamaj kamel 3la l-Bytecode VM (howa l-default,\n"
        "                 asra3 f l-halaqat, w kayde3em jib/import dyal maktabat).\n"
        "                 Ila sta3mel haja ma mde3omach, kayrja3 l-mofassir b tanbih.\n"
        "  --no-vm        Sta3mel l-mofassir (tree-walk) blast l-VM.\n"
        "  --allow-shell  Smeh l amri(cmd) bach ychaghel awamir shell. Bla had l-flag,\n"
        "                 amri() mhabssa (blocked) w kat3ti khata. M3a 'build', l-binary\n"
        "                 li ghadi ytsayeb ghadi ykon fih amri msmouha hta howa.\n";
}
}  // namespace

int main(int argc, char* argv[]) {
    CliOptions opts = parse_cli(argc, argv);
    // amri() stays blocked unless the user explicitly passed --allow-shell.
    lailang::lailang_set_allow_shell(opts.allow_shell);

    if (opts.positional.empty()) { run_repl(opts.use_vm); return 0; }
    const std::string& arg1 = opts.positional[0];
    if (arg1 == "--version" || arg1 == "-v") { std::cout << "Lailang 8.0.0 (Apex Production Edition: Build + Tawazi + Bytecode VM + 3D/GPU/SQL)\n"; return 0; }
    if (arg1 == "--help" || arg1 == "-h") { print_help(); return 0; }
    if (arg1 == "arduino" || arg1 == "build" || arg1 == "pack" || arg1 == "test") {
        if (arg1 == "arduino") return cmd_arduino(opts.positional);
        if (arg1 == "build") {
            if (opts.positional.size() < 2) { std::cerr << "Isti3mal: lailang build [--allow-shell] <file.lai> [-o out]\n"; return 1; }
            std::string out_f = (opts.positional.size() >= 4 && opts.positional[2] == "-o")
                ? opts.positional[3]
                : std::filesystem::path(opts.positional[1]).stem().string();
            return cmd_build(opts.positional[1], out_f, opts.allow_shell);
        }
        if (arg1 == "pack") {
            if (opts.positional.size() < 2) { std::cerr << "Isti3mal: lailang pack <file.lai> [-o out.laic]\n"; return 1; }
            std::string in_f = opts.positional[1];
            std::string out_f = (std::filesystem::path(in_f).parent_path() / (std::filesystem::path(in_f).stem().string() + ".laic")).string();
            if (opts.positional.size() >= 4 && opts.positional[2] == "-o") out_f = opts.positional[3];
            return cmd_pack(in_f, out_f);
        }
        // test
        if (opts.positional.size() < 2) { std::cerr << "Isti3mal: lailang test <file.lai>\n"; return 1; }
        return cmd_test(opts.positional[1]);
    }
    std::filesystem::path fp(arg1); std::ifstream file(fp, std::ios::binary);
    if (!file) { std::cerr << "[Khata] Ma ymknch nftah l-milaf: " << fp << "\n"; return 1; }
    std::ostringstream ss; ss << file.rdbuf(); std::string source = ss.str();
    if (lailang::laic_is_packed(source)) {
        try { source = lailang::laic_decode(source); }
        catch (const std::exception& e) { std::cerr << "[Khata] " << e.what() << "\n"; return 1; }
    }
    lailang::Interpreter interp;
    interp.set_use_vm(opts.use_vm);
    try {
        std::string base_dir = fp.has_parent_path() ? fp.parent_path().string() : ".";
        if (opts.use_vm) run_source_vm(source, interp, base_dir);
        else run_source(source, interp, base_dir);
    }
    catch (const lailang::RuntimeError& e) { print_diagnostic(arg1, source, e.what(), e.line, e.trace); return 1; }
    catch (const std::exception& e) { std::cerr << "[Khata] " << e.what() << "\n"; return 1; }
    return 0;
}
