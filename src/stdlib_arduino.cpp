#include "stdlib_arduino.hpp"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>
#if defined(__unix__) || defined(__APPLE__)
#include <cerrno>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace lailang {

namespace {

std::string board_fqbn(const std::string& b) {
    static const std::unordered_map<std::string, std::string> kBoards = {
        {"uno", "arduino:avr:uno"},
        {"nano", "arduino:avr:nano"},
        {"mega", "arduino:avr:mega"},
        {"leonardo", "arduino:avr:leonardo"},
        {"esp32", "esp32:esp32:esp32"},
        {"esp8266", "esp8266:esp8266:nodemcuv2"},
    };
    auto it = kBoards.find(b);
    return it != kBoards.end() ? it->second : b;
}

std::string translate_expr(std::string s) {
    auto rep = [&](const char* pat, const char* to) {
        s = std::regex_replace(s, std::regex(pat), to);
    };
    rep("\"(khrej|KHREJ|output|OUTPUT)\"", "OUTPUT");
    rep("\"(dkhel|DKHEL|input|INPUT)\"", "INPUT");
    rep("\"(dkhel_pullup|INPUT_PULLUP)\"", "INPUT_PULLUP");
    rep("\"(ch3el|CH3EL|HIGH|high)\"", "HIGH");
    rep("\"(tfi|TFI|LOW|low)\"", "LOW");
    rep("\\bsah\\b", "true");
    rep("\\bghalat\\b", "false");
    rep("\\bw\\b", "&&");
    rep("\\baw\\b", "||");
    rep("\\bmachi\\b", "!");
    rep("\\bpin_mode\\s*\\(", "pinMode(");
    rep("\\bkteb_raqmi\\s*\\(", "digitalWrite(");
    rep("\\bqra_raqmi\\s*\\(", "digitalRead(");
    rep("\\bkteb_tanazuri\\s*\\(", "analogWrite(");
    rep("\\bqra_tanazuri\\s*\\(", "analogRead(");
    rep("\\btsenna_micro\\s*\\(", "delayMicroseconds(");
    rep("\\btsenna\\s*\\(", "delay(");
    rep("\\bserial_bda\\s*\\(", "Serial.begin(");
    rep("\\bwaqt\\s*\\(\\s*\\)", "millis()");
    rep("\\bmasafa\\s*\\(", "_lai_masafa(");
    rep("\\b(nas|str|texte)\\s*\\(", "String(");
    rep("\\bdht_harara\\s*\\(\\s*\\)", "_lai_dht.readTemperature()");
    rep("\\bdht_rotoba\\s*\\(\\s*\\)", "_lai_dht.readHumidity()");
    rep("\\blcd_msa7\\s*\\(\\s*\\)", "_lai_lcd.clear()");
    rep("\\blcd_mawd3\\s*\\(", "_lai_lcd.setCursor(");
    rep("\\blcd_kteb\\s*\\(", "_lai_lcd.print(");
    return s;
}

std::string transpile_arduino(const std::string& src) {
    std::vector<std::string> headers = {"#include <Arduino.h>"};
    std::vector<std::string> globals_extra, body;

    if (std::regex_search(src, std::regex("\\bservo_(rbet|zawiya)\\s*\\("))) {
        headers.push_back("#include <Servo.h>");
        std::smatch sm;
        std::string tmp = src;
        std::unordered_map<std::string, bool> seen;
        while (std::regex_search(tmp, sm, std::regex("\\bservo_rbet\\s*\\(\\s*([A-Za-z_]\\w*)\\s*,"))) {
            if (!seen[sm[1]]) { seen[sm[1]] = true; globals_extra.push_back("Servo " + sm[1].str() + ";"); }
            tmp = sm.suffix().str();
        }
    }
    if (std::regex_search(src, std::regex("\\bmasafa\\s*\\("))) {
        globals_extra.push_back(
            "long _lai_masafa(int trigPin, int echoPin) {\n"
            "  pinMode(trigPin, OUTPUT); pinMode(echoPin, INPUT);\n"
            "  digitalWrite(trigPin, LOW); delayMicroseconds(2);\n"
            "  digitalWrite(trigPin, HIGH); delayMicroseconds(10);\n"
            "  digitalWrite(trigPin, LOW);\n"
            "  long dur = pulseIn(echoPin, HIGH, 30000);\n"
            "  return dur * 0.034 / 2;\n}"
        );
    }
    std::smatch lm;
    if (std::regex_search(src, lm, std::regex("\\blcd_bda\\s*\\(\\s*([^,]+)\\s*,\\s*([^,]+)\\s*,\\s*([^)]+)\\s*\\)"))) {
        headers.push_back("#include <Wire.h>");
        headers.push_back("#include <LiquidCrystal_I2C.h>");
        globals_extra.push_back("LiquidCrystal_I2C _lai_lcd(" + lm[1].str() + ", " + lm[2].str() + ", " + lm[3].str() + ");");
    }
    std::smatch dm;
    if (std::regex_search(src, dm, std::regex("\\bdht_bda\\s*\\(\\s*([^,]+)\\s*,\\s*\"?(DHT11|DHT22)\"?\\s*\\)"))) {
        headers.push_back("#include <DHT.h>");
        globals_extra.push_back("DHT _lai_dht(" + dm[1].str() + ", " + dm[2].str() + ");");
    }

    std::istringstream iss(src);
    std::string raw;
    std::vector<int> ind_stack = {0};
    std::unordered_map<std::string, bool> declared;
    auto close_blocks = [&](int target) {
        while (ind_stack.size() > 1 && ind_stack.back() > target) {
            ind_stack.pop_back();
            body.push_back(std::string((ind_stack.size() - 1) * 2, ' ') + "}");
        }
    };

    while (std::getline(iss, raw)) {
        size_t first = raw.find_first_not_of(" \t\r");
        if (first == std::string::npos) continue;
        size_t last = raw.find_last_not_of(" \t\r");
        std::string st = raw.substr(first, last - first + 1);
        if (st[0] == '#') {
            body.push_back(std::string((ind_stack.size() - 1) * 2, ' ') + "//" + st.substr(1));
            continue;
        }
        int ind = static_cast<int>(first);
        close_blocks(ind);
        std::string pad((ind_stack.size() - 1) * 2, ' ');
        std::smatch m;
        if (std::regex_match(st, m, std::regex("^dalla\\s+([A-Za-z_]\\w*)\\s*\\((.*)\\)\\s*:$"))) {
            std::string fn = m[1].str();
            if (fn == "ibda") body.push_back("void setup() {");
            else if (fn == "dawr") body.push_back("void loop() {");
            else body.push_back("void " + fn + "() {");
            ind_stack.push_back(ind + 4);
        } else if (std::regex_match(st, m, std::regex("^servo_rbet\\s*\\(\\s*([A-Za-z_]\\w*)\\s*,\\s*(.+)\\s*\\)$"))) {
            body.push_back(pad + m[1].str() + ".attach(" + translate_expr(m[2].str()) + ");");
        } else if (std::regex_match(st, m, std::regex("^servo_zawiya\\s*\\(\\s*([A-Za-z_]\\w*)\\s*,\\s*(.+)\\s*\\)$"))) {
            body.push_back(pad + m[1].str() + ".write(" + translate_expr(m[2].str()) + ");");
        } else if (std::regex_search(st, std::regex("^lcd_bda\\s*\\("))) {
            body.push_back(pad + "_lai_lcd.init();");
            body.push_back(pad + "_lai_lcd.backlight();");
        } else if (std::regex_search(st, std::regex("^dht_bda\\s*\\("))) {
            body.push_back(pad + "_lai_dht.begin();");
        } else if (std::regex_match(st, m, std::regex("^ila\\s+(.+):$"))) {
            body.push_back(pad + "if (" + translate_expr(m[1].str()) + ") {");
            ind_stack.push_back(ind + 4);
        } else if (std::regex_match(st, m, std::regex("^wla_ila\\s+(.+):$"))) {
            body.push_back(pad + "else if (" + translate_expr(m[1].str()) + ") {");
            ind_stack.push_back(ind + 4);
        } else if (st == "wla:") {
            body.push_back(pad + "else {");
            ind_stack.push_back(ind + 4);
        } else if (std::regex_match(st, m, std::regex("^madam\\s+(.+):$"))) {
            body.push_back(pad + "while (" + translate_expr(m[1].str()) + ") {");
            ind_stack.push_back(ind + 4);
        } else if (std::regex_match(st, m, std::regex("^(?:tba3|ktb)\\s*\\((.*)\\)$"))) {
            body.push_back(pad + "Serial.println(" + translate_expr(m[1].str()) + ");");
        } else if (std::regex_match(st, m, std::regex("^([A-Za-z_]\\w*)\\s*=\\s*(.+)$"))) {
            std::string var = m[1].str(), val = translate_expr(m[2].str());
            if (!declared[var]) {
                declared[var] = true;
                std::string t = "int";
                if (!val.empty() && val.front() == '"') t = "String";
                else if (val.find("_lai_masafa(") != std::string::npos) t = "long";
                else if (val.find("readTemperature") != std::string::npos || val.find("readHumidity") != std::string::npos || val.find('.') != std::string::npos) t = "float";
                else if (val == "true" || val == "false") t = "bool";
                body.push_back(pad + t + " " + var + " = " + val + ";");
            } else body.push_back(pad + var + " = " + val + ";");
        } else body.push_back(pad + translate_expr(st) + ";");
    }
    close_blocks(0);

    std::ostringstream out;
    out << "// Generated by Lailang Arduino Module\n";
    for (const auto& h : headers) out << h << "\n";
    if (!globals_extra.empty()) { out << "\n"; for (const auto& g : globals_extra) out << g << "\n"; }
    out << "\n";
    for (const auto& b : body) out << b << "\n";
    return out.str();
}

std::string write_sketch(const std::string& lai_path) {
    namespace fs = std::filesystem;
    std::ifstream ifs(lai_path);
    if (!ifs) throw RuntimeError("Ma lqach l-milaf: " + lai_path, 0);
    std::ostringstream buf; buf << ifs.rdbuf();
    fs::path p(lai_path);
    fs::path sdir = p.parent_path() / p.stem();
    fs::create_directories(sdir);
    std::ofstream ofs(sdir / (p.stem().string() + ".ino"));
    ofs << transpile_arduino(buf.str());
    return sdir.string();
}


// Run a program with an argv array -- never through a shell, so board /
// port / path values containing quotes or ';' are inert single arguments.
// Child inherits stdout/stderr (same visibility as the old std::system).
// Returns true only on exit code 0.
bool run_argv(const std::vector<std::string>& argv) {
    if (argv.empty()) return false;
#if defined(__EMSCRIPTEN__)
    (void)argv;
    return false;
#elif defined(__unix__) || defined(__APPLE__)
    pid_t pid = fork();
    if (pid < 0) return false;
    if (pid == 0) {
        std::vector<char*> cargs;
        cargs.reserve(argv.size() + 1);
        for (const auto& a : argv) cargs.push_back(const_cast<char*>(a.c_str()));
        cargs.push_back(nullptr);
        execvp(cargs[0], cargs.data());
        _exit(127);
    }
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        // retry on EINTR; any other error means we cannot confirm success
        if (errno != EINTR) return false;
    }
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
#elif defined(_WIN32)
    // CreateProcess with each argument quoted per Windows rules.
    auto quote = [](const std::string& a) {
        if (!a.empty() && a.find_first_of(" \t\"") == std::string::npos) return a;
        std::string out = "\"";
        size_t bs = 0;
        for (char c : a) {
            if (c == '\\') { bs++; continue; }
            if (c == '"') out.append(bs * 2 + 1, '\\');
            else out.append(bs, '\\');
            bs = 0;
            out += c;
        }
        out.append(bs * 2, '\\');
        return out + "\"";
    };
    std::string cmdline;
    for (size_t i = 0; i < argv.size(); ++i) {
        if (i) cmdline += ' ';
        cmdline += quote(argv[i]);
    }
    STARTUPINFOA si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::vector<char> buf(cmdline.begin(), cmdline.end());
    buf.push_back('\0');
    if (!CreateProcessA(nullptr, buf.data(), nullptr, nullptr, TRUE, 0,
                        nullptr, nullptr, &si, &pi))
        return false;
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0;
#else
    (void)argv;
    return false;
#endif
}

}  // namespace

std::string arduino_transpile_source(const std::string& src) {
    return transpile_arduino(src);
}

void register_arduino_stdlib(Environment& globals) {
    globals.set("arduino_hawwel", std::make_shared<NativeFunc>(NativeFunc{
        "arduino_hawwel", 1, [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_string()) throw RuntimeError("arduino_hawwel(file.lai) khasha nass", line);
            return Value(write_sketch(std::get<std::string>(args[0].data)));
        }
    }));
    globals.set("arduino_ino", std::make_shared<NativeFunc>(NativeFunc{
        "arduino_ino", 1, [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_string()) throw RuntimeError("arduino_ino(code) khasha nass", line);
            return Value(transpile_arduino(std::get<std::string>(args[0].data)));
        }
    }));
    globals.set("arduino_bni", std::make_shared<NativeFunc>(NativeFunc{
        "arduino_bni", 2, [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_string() || !args[1].is_string()) throw RuntimeError("arduino_bni(file.lai, board) khasha 2 nass", line);
            std::string sdir = write_sketch(std::get<std::string>(args[0].data));
            std::string fqbn = board_fqbn(std::get<std::string>(args[1].data));
#ifdef __EMSCRIPTEN__
            (void)fqbn; (void)sdir; return Value(false);
#else
            return Value(run_argv({"arduino-cli", "compile", "--fqbn", fqbn, sdir}));
#endif
        }
    }));
    globals.set("arduino_ref3", std::make_shared<NativeFunc>(NativeFunc{
        "arduino_ref3", 3, [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_string() || !args[1].is_string() || !args[2].is_string()) throw RuntimeError("arduino_ref3(file.lai, board, port) khasha 3 nass", line);
            std::string sdir = write_sketch(std::get<std::string>(args[0].data));
            std::string fqbn = board_fqbn(std::get<std::string>(args[1].data));
            std::string port = std::get<std::string>(args[2].data);
#ifdef __EMSCRIPTEN__
            (void)fqbn; (void)port; (void)sdir; return Value(false);
#else
            return Value(run_argv({"arduino-cli", "compile", "--fqbn", fqbn, sdir}) &&
                         run_argv({"arduino-cli", "upload", "-p", port, "--fqbn", fqbn, sdir}));
#endif
        }
    }));
    globals.set("arduino_ports", std::make_shared<NativeFunc>(NativeFunc{
        "arduino_ports", 0, [](Interpreter&, const std::vector<Value>&, int) -> Value {
#ifdef __EMSCRIPTEN__
            return Value(false);
#else
            return Value(run_argv({"arduino-cli", "board", "list"}));
#endif
        }
    }));
}

}  // namespace lailang
