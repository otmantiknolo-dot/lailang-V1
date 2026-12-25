#include "interpreter.hpp"
#include "laic_codec.hpp"
#include "stdlib_arduino.hpp"
#include "lexer.hpp"
#include "parser.hpp"
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <vector>

namespace {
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
void run_repl() {
    std::cout << "Lailang 8.0.0 (Apex Production Edition) — Kteb 'khroj' bach tkhroj.\n";
    lailang::Interpreter interp; std::string line;
    while (true) {
        std::cout << "lai> "; if (!std::getline(std::cin, line)) break;
        if (line == "khroj" || line == "exit") break; if (line.empty()) continue;
        try { run_source(line + "\n", interp, "."); }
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

int cmd_build(const std::string& input_file, const std::string& output_bin) {
    std::ifstream in(input_file); if (!in) { std::cerr << "[Khata] Ma ymknch nftah: " << input_file << "\n"; return 1; }
    std::ostringstream ss; ss << in.rdbuf(); std::string src = ss.str();
    std::string rdir = find_runtime_src_dir();
    if (rdir.empty()) { std::cerr << "[Khata] Ma lqitch runtime src/\n"; return 1; }
    std::string tmp_cpp = "/tmp/lailang_aot_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".cpp";
    std::ofstream out(tmp_cpp);
    out << "#include \"interpreter.hpp\"\n#include \"lexer.hpp\"\n#include \"parser.hpp\"\n#include <iostream>\n#include <string>\nint main() {\n    static const unsigned char kCode[] = {";
    for (size_t i = 0; i < src.size(); ++i) { if (i > 0) out << ","; out << static_cast<unsigned int>(static_cast<unsigned char>(src[i])); }
    out << "};\n    std::string source(reinterpret_cast<const char*>(kCode), " << src.size() << ");\n    lailang::Interpreter interp;\n    try { lailang::Lexer l(source); auto t=l.tokenize(); lailang::Parser p(std::move(t)); auto s=p.parse(); interp.execute(s, \".\"); } catch (const std::exception& e) { std::cerr << \"[Khata] \" << e.what() << \"\\n\"; return 1; }\n    return 0;\n}\n";
    out.close();
    std::string cmd = "g++ -std=c++20 -O3 -march=native -pthread -I\"" + rdir + "\" \"" + tmp_cpp + "\" \"" + rdir + "/lexer.cpp\" \"" + rdir + "/parser.cpp\" \"" + rdir + "/interpreter.cpp\" \"" + rdir + "/stdlib_web.cpp\" \"" + rdir + "/sqlaing.cpp\" \"" + rdir + "/stdlib_gfx_gpu.cpp\" \"" + rdir + "/stdlib_core_pro.cpp\" \"" + rdir + "/vm.cpp\" -ldl -o \"" + output_bin + "\"";
    std::cout << "[Lailang Build] Compiling " << input_file << " -> " << output_bin << " ...\n";
    int rc = std::system(cmd.c_str()); std::filesystem::remove(tmp_cpp);
    if (rc == 0) std::cout << "\033[32m[Najah]\033[0m Binary jahiz: ./" << output_bin << "\n";
    return rc == 0 ? 0 : 1;
}
// lailang arduino sketch.lai [-o sketch.ino] [--board uno]
// Converts a Lailang Arduino sketch directly to Arduino C/C++ (.ino).
// Without -o the generated C code is printed to stdout.
int cmd_arduino(int argc, char* argv[]) {
    if (argc < 3) { std::cerr << "Isti3mal: lailang arduino <sketch.lai> [-o sketch.ino] [--board uno|nano|mega|leonardo|esp32|esp8266]\n"; return 1; }
    std::string input_file = argv[2], output_file, board = "uno";
    for (int i = 3; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "-o" && i + 1 < argc) output_file = argv[++i];
        else if (a == "--board" && i + 1 < argc) board = argv[++i];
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
}  // namespace

int main(int argc, char* argv[]) {
    if (argc < 2) { run_repl(); return 0; }
    std::string arg1 = argv[1];
    if (arg1 == "--version" || arg1 == "-v") { std::cout << "Lailang 8.0.0 (Apex Production Edition: Build + Tawazi + Bytecode VM + 3D/GPU/SQL)\n"; return 0; }
    if (arg1 == "--help" || arg1 == "-h") { std::cout << "Isti3mal:\n  lailang <file.lai>\n  lailang build <file.lai> [-o out]\n  lailang pack <file.lai> [-o out.laic]\n  lailang test <file.lai>\n  lailang arduino <sketch.lai> [-o sketch.ino] [--board uno]\n"; return 0; }
    if (arg1 == "arduino") return cmd_arduino(argc, argv);
    if (arg1 == "build") { if (argc < 3) return 1; std::string out_f = (argc >= 5 && std::string(argv[3]) == "-o") ? argv[4] : std::filesystem::path(argv[2]).stem().string(); return cmd_build(argv[2], out_f); }
    if (arg1 == "pack") {
        if (argc < 3) { std::cerr << "Isti3mal: lailang pack <file.lai> [-o out.laic]\n"; return 1; }
        std::string in_f = argv[2];
        std::string out_f = (std::filesystem::path(in_f).parent_path() / (std::filesystem::path(in_f).stem().string() + ".laic")).string();
        if (argc >= 5 && std::string(argv[3]) == "-o") out_f = argv[4];
        return cmd_pack(in_f, out_f);
    }
    if (arg1 == "test") { if (argc < 3) return 1; return cmd_test(argv[2]); }
    std::filesystem::path fp(argv[1]); std::ifstream file(fp);
    if (!file) { std::cerr << "[Khata] Ma ymknch nftah l-milaf: " << fp << "\n"; return 1; }
    std::ostringstream ss; ss << file.rdbuf(); std::string source = ss.str();
    lailang::Interpreter interp;
    try { run_source(source, interp, fp.has_parent_path() ? fp.parent_path().string() : "."); }
    catch (const lailang::RuntimeError& e) { print_diagnostic(argv[1], source, e.what(), e.line, e.trace); return 1; }
    catch (const std::exception& e) { std::cerr << "[Khata] " << e.what() << "\n"; return 1; }
    return 0;
}
