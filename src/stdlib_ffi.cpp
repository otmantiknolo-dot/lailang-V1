#include "stdlib_ffi.hpp"
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#if defined(__unix__) || defined(__APPLE__)
#include <dlfcn.h>
#endif

namespace lailang {

namespace {

std::mutex g_ffi_mu;
uint64_t g_next_ffi = 1;
std::map<std::string, void*> g_ffi_libs;

void* get_ffi_handle(const Value& v, int line) {
    if (!v.is_string()) throw RuntimeError("ffi: handle khasso ykon nas (e.g. 'LIB1')", line);
    const auto& id = std::get<std::string>(v.data);
    std::lock_guard<std::mutex> lk(g_ffi_mu);
    auto it = g_ffi_libs.find(id);
    if (it == g_ffi_libs.end() || !it->second) {
        throw RuntimeError("ffi: handle ma kaynch wla msdoud: " + id, line);
    }
    return it->second;
}

#if defined(__unix__) || defined(__APPLE__)
void* load_sym(void* handle, const std::string& sym, int line) {
    dlerror();
    void* fn = dlsym(handle, sym.c_str());
    const char* err = dlerror();
    if (err || !fn) {
        throw RuntimeError("ffi: ma lqinach symbol '" + sym + "'" + (err ? std::string(": ") + err : ""), line);
    }
    return fn;
}
#endif

}  // namespace

void register_ffi_stdlib(Environment& globals) {
    // ffi_open(path.so) -> "LIB1"
    globals.set("ffi_open", std::make_shared<NativeFunc>(NativeFunc{
        "ffi_open", 1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
#if defined(__unix__) || defined(__APPLE__)
            if (!args[0].is_string()) throw RuntimeError("ffi_open(path) khasha masar .so", line);
            const auto& path = std::get<std::string>(args[0].data);
            void* h = dlopen(path.c_str(), RTLD_LAZY);
            if (!h) {
                const char* err = dlerror();
                throw RuntimeError(std::string("ffi_open fchel: ") + (err ? err : path), line);
            }
            std::lock_guard<std::mutex> lk(g_ffi_mu);
            std::string id = "LIB" + std::to_string(g_next_ffi++);
            g_ffi_libs[id] = h;
            return Value(id);
#else
            throw RuntimeError("ffi_open ma md3omch f had l-platform", line);
#endif
        }
    }));

    // ffi_close(handle) -> true
    globals.set("ffi_close", std::make_shared<NativeFunc>(NativeFunc{
        "ffi_close", 1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
#if defined(__unix__) || defined(__APPLE__)
            if (!args[0].is_string()) throw RuntimeError("ffi_close(handle) khasha handle", line);
            const auto& id = std::get<std::string>(args[0].data);
            std::lock_guard<std::mutex> lk(g_ffi_mu);
            auto it = g_ffi_libs.find(id);
            if (it == g_ffi_libs.end()) return Value(false);
            if (it->second) dlclose(it->second);
            g_ffi_libs.erase(it);
            return Value(true);
#else
            return Value(false);
#endif
        }
    }));

    // ffi_call_d(handle, symbol, [double args 0..4]) -> double
    globals.set("ffi_call_d", std::make_shared<NativeFunc>(NativeFunc{
        "ffi_call_d", -1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
#if defined(__unix__) || defined(__APPLE__)
            if (args.size() < 2 || args.size() > 3 || !args[1].is_string()) {
                throw RuntimeError("ffi_call_d(handle, symbol, [args])", line);
            }
            void* h = get_ffi_handle(args[0], line);
            void* sym = load_sym(h, std::get<std::string>(args[1].data), line);
            std::vector<double> dargs;
            if (args.size() == 3) {
                if (!args[2].is_list()) throw RuntimeError("ffi_call_d: args khasha lista", line);
                for (const auto& v : *std::get<ListPtr>(args[2].data)) {
                    if (!v.is_number()) throw RuntimeError("ffi_call_d: arg khasso raqm", line);
                    dargs.push_back(std::get<double>(v.data));
                }
            }
            double res = 0.0;
            switch (dargs.size()) {
                case 0: res = reinterpret_cast<double(*)()>(sym)(); break;
                case 1: res = reinterpret_cast<double(*)(double)>(sym)(dargs[0]); break;
                case 2: res = reinterpret_cast<double(*)(double,double)>(sym)(dargs[0], dargs[1]); break;
                case 3: res = reinterpret_cast<double(*)(double,double,double)>(sym)(dargs[0], dargs[1], dargs[2]); break;
                case 4: res = reinterpret_cast<double(*)(double,double,double,double)>(sym)(dargs[0], dargs[1], dargs[2], dargs[3]); break;
                default: throw RuntimeError("ffi_call_d: hta l 4 arguments", line);
            }
            return Value(res);
#else
            throw RuntimeError("ffi_call_d ma md3omch f had l-platform", line);
#endif
        }
    }));

    // ffi_call_i(handle, symbol, [int args 0..4]) -> number
    globals.set("ffi_call_i", std::make_shared<NativeFunc>(NativeFunc{
        "ffi_call_i", -1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
#if defined(__unix__) || defined(__APPLE__)
            if (args.size() < 2 || args.size() > 3 || !args[1].is_string()) {
                throw RuntimeError("ffi_call_i(handle, symbol, [args])", line);
            }
            void* h = get_ffi_handle(args[0], line);
            void* sym = load_sym(h, std::get<std::string>(args[1].data), line);
            std::vector<int64_t> iargs;
            if (args.size() == 3) {
                if (!args[2].is_list()) throw RuntimeError("ffi_call_i: args khasha lista", line);
                for (const auto& v : *std::get<ListPtr>(args[2].data)) {
                    if (!v.is_number()) throw RuntimeError("ffi_call_i: arg khasso raqm", line);
                    iargs.push_back(static_cast<int64_t>(std::get<double>(v.data)));
                }
            }
            int64_t res = 0;
            switch (iargs.size()) {
                case 0: res = reinterpret_cast<int64_t(*)()>(sym)(); break;
                case 1: res = reinterpret_cast<int64_t(*)(int64_t)>(sym)(iargs[0]); break;
                case 2: res = reinterpret_cast<int64_t(*)(int64_t,int64_t)>(sym)(iargs[0], iargs[1]); break;
                case 3: res = reinterpret_cast<int64_t(*)(int64_t,int64_t,int64_t)>(sym)(iargs[0], iargs[1], iargs[2]); break;
                case 4: res = reinterpret_cast<int64_t(*)(int64_t,int64_t,int64_t,int64_t)>(sym)(iargs[0], iargs[1], iargs[2], iargs[3]); break;
                default: throw RuntimeError("ffi_call_i: hta l 4 arguments", line);
            }
            return Value(static_cast<double>(res));
#else
            throw RuntimeError("ffi_call_i ma md3omch f had l-platform", line);
#endif
        }
    }));
}

}  // namespace lailang