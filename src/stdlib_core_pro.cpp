#include "stdlib_core_pro.hpp"
#include <arpa/inet.h>
#include <array>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <future>
#include <iomanip>
#include <memory>
#include <mutex>
#include <netdb.h>
#include <queue>
#include <regex>
#include <sstream>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <unordered_map>
#include <vector>

namespace lailang {
namespace {

std::string sha256_hex(const std::string& input) {
    static constexpr uint32_t K[64] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
    };
    auto rotr = [](uint32_t x, uint32_t n) { return (x >> n) | (x << (32 - n)); };
    uint32_t h[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    std::vector<uint8_t> msg(input.begin(), input.end());
    uint64_t bit_len = static_cast<uint64_t>(msg.size()) * 8ULL;
    msg.push_back(0x80);
    while ((msg.size() % 64) != 56) msg.push_back(0x00);
    for (int i = 7; i >= 0; --i) msg.push_back(static_cast<uint8_t>((bit_len >> (i * 8)) & 0xFF));
    for (size_t chunk = 0; chunk < msg.size(); chunk += 64) {
        uint32_t w[64];
        for (int i = 0; i < 16; ++i)
            w[i] = (uint32_t(msg[chunk+i*4])<<24)|(uint32_t(msg[chunk+i*4+1])<<16)|(uint32_t(msg[chunk+i*4+2])<<8)|uint32_t(msg[chunk+i*4+3]);
        for (int i = 16; i < 64; ++i)
            w[i] = w[i-16] + (rotr(w[i-15],7)^rotr(w[i-15],18)^(w[i-15]>>3)) + w[i-7] + (rotr(w[i-2],17)^rotr(w[i-2],19)^(w[i-2]>>10));
        uint32_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
        for (int i = 0; i < 64; ++i) {
            uint32_t t1 = hh + (rotr(e,6)^rotr(e,11)^rotr(e,25)) + ((e&f)^((~e)&g)) + K[i] + w[i];
            uint32_t t2 = (rotr(a,2)^rotr(a,13)^rotr(a,22)) + ((a&b)^(a&c)^(b&c));
            hh=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
        }
        h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d; h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
    }
    std::ostringstream oss;
    for (int i = 0; i < 8; ++i) oss << std::hex << std::setw(8) << std::setfill('0') << h[i];
    return oss.str();
}

std::string base64_encode(const std::string& in) {
    static constexpr char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out; int val = 0, valb = -6;
    for (unsigned char c : in) { val = (val << 8) + c; valb += 8; while (valb >= 0) { out.push_back(B64[(val >> valb) & 0x3F]); valb -= 6; } }
    if (valb > -6) out.push_back(B64[((val << 8) >> (valb + 8)) & 0x3F]);
    while (out.size() % 4) out.push_back('=');
    return out;
}

std::string base64_decode(const std::string& in) {
    static constexpr int T[256] = {
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,62,-1,-1,-1,63,52,53,54,55,56,57,58,59,60,61,-1,-1,-1,-1,-1,-1,
        -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,-1,-1,-1,-1,-1,
        -1,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,41,42,43,44,45,46,47,48,49,50,51,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1
    };
    std::string out; int val = 0, valb = -8;
    for (unsigned char c : in) { if (T[c] == -1) break; val = (val << 6) + T[c]; valb += 6; if (valb >= 0) { out.push_back(char((val >> valb) & 0xFF)); valb -= 8; } }
    return out;
}

struct Channel { std::mutex mtx; std::condition_variable cv; std::queue<Value> q; };
std::mutex g_conc_mtx;
long long g_next_conc_id = 1;
std::unordered_map<std::string, std::shared_future<Value>> g_tasks;
std::unordered_map<std::string, std::shared_ptr<Channel>> g_channels;
std::unordered_map<std::string, int> g_sockets;
}  // namespace

void register_core_pro_stdlib(Environment& globals) {
    globals.set("ta2akkod", std::make_shared<NativeFunc>(NativeFunc{"ta2akkod", -1, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        if (a.empty() || a.size() > 2) throw RuntimeError("ta2akkod(shart[, risala])", l);
        if (!a[0].is_truthy()) throw RuntimeError(a.size() == 2 ? a[1].to_string() : "Ta2akkod fchel", l);
        return Value(true);
    }}));
    globals.set("sha256", std::make_shared<NativeFunc>(NativeFunc{"sha256", 1, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        if (!a[0].is_string()) throw RuntimeError("sha256(nas) khasha nas", l);
        return Value(sha256_hex(std::get<std::string>(a[0].data)));
    }}));
    globals.set("b64_encode", std::make_shared<NativeFunc>(NativeFunc{"b64_encode", 1, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        if (!a[0].is_string()) throw RuntimeError("b64_encode(nas) khasha nas", l);
        return Value(base64_encode(std::get<std::string>(a[0].data)));
    }}));
    globals.set("b64_decode", std::make_shared<NativeFunc>(NativeFunc{"b64_decode", 1, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        if (!a[0].is_string()) throw RuntimeError("b64_decode(nas) khasha nas", l);
        return Value(base64_decode(std::get<std::string>(a[0].data)));
    }}));
    globals.set("regex_match", std::make_shared<NativeFunc>(NativeFunc{"regex_match", 2, [](Interpreter&, const std::vector<Value>& a, int) -> Value {
        return Value(std::regex_match(std::get<std::string>(a[1].data), std::regex(std::get<std::string>(a[0].data))));
    }}));
    globals.set("regex_find", std::make_shared<NativeFunc>(NativeFunc{"regex_find", 2, [](Interpreter&, const std::vector<Value>& a, int) -> Value {
        std::regex re(std::get<std::string>(a[0].data)); const std::string& txt = std::get<std::string>(a[1].data);
        auto list = std::make_shared<std::vector<Value>>();
        for (std::sregex_iterator it(txt.begin(), txt.end(), re), end; it != end; ++it) list->emplace_back(it->str());
        return Value(list);
    }}));
    globals.set("regex_replace", std::make_shared<NativeFunc>(NativeFunc{"regex_replace", 3, [](Interpreter&, const std::vector<Value>& a, int) -> Value {
        return Value(std::regex_replace(std::get<std::string>(a[1].data), std::regex(std::get<std::string>(a[0].data)), std::get<std::string>(a[2].data)));
    }}));
    globals.set("tawazi", std::make_shared<NativeFunc>(NativeFunc{"tawazi", -1, [&globals](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        Value fn = a[0]; std::vector<Value> fn_args = (a.size() == 2 && a[1].is_list()) ? *std::get<ListPtr>(a[1].data) : std::vector<Value>{};
        auto snap = globals.entries();
        auto fut = std::async(std::launch::async, [fn, fn_args, snap, l]() -> Value {
            Interpreter w; for (const auto& [k, v] : snap) w.set_global(k, v);
            return w.call_value(fn, fn_args, l);
        }).share();
        std::lock_guard<std::mutex> lk(g_conc_mtx); std::string tid = "task_" + std::to_string(g_next_conc_id++); g_tasks[tid] = fut; return Value(tid);
    }}));
    globals.set("intidar", std::make_shared<NativeFunc>(NativeFunc{"intidar", 1, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        std::shared_future<Value> fut;
        { std::lock_guard<std::mutex> lk(g_conc_mtx); auto it = g_tasks.find(std::get<std::string>(a[0].data)); if (it == g_tasks.end()) throw RuntimeError("Task ma kaynach", l); fut = it->second; }
        return fut.get();
    }}));
    globals.set("qanat_jadid", std::make_shared<NativeFunc>(NativeFunc{"qanat_jadid", 0, [](Interpreter&, const std::vector<Value>&, int) -> Value {
        std::lock_guard<std::mutex> lk(g_conc_mtx); std::string cid = "chan_" + std::to_string(g_next_conc_id++); g_channels[cid] = std::make_shared<Channel>(); return Value(cid);
    }}));
    globals.set("qanat_rsel", std::make_shared<NativeFunc>(NativeFunc{"qanat_rsel", 2, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        std::shared_ptr<Channel> ch; { std::lock_guard<std::mutex> lk(g_conc_mtx); auto it = g_channels.find(std::get<std::string>(a[0].data)); if (it == g_channels.end()) throw RuntimeError("Qanat ma kaynach", l); ch = it->second; }
        { std::lock_guard<std::mutex> clk(ch->mtx); ch->q.push(a[1]); } ch->cv.notify_one(); return Value(true);
    }}));
    globals.set("qanat_jib", std::make_shared<NativeFunc>(NativeFunc{"qanat_jib", 1, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        std::shared_ptr<Channel> ch; { std::lock_guard<std::mutex> lk(g_conc_mtx); auto it = g_channels.find(std::get<std::string>(a[0].data)); if (it == g_channels.end()) throw RuntimeError("Qanat ma kaynach", l); ch = it->second; }
        std::unique_lock<std::mutex> clk(ch->mtx); ch->cv.wait(clk, [&]() { return !ch->q.empty(); }); Value v = std::move(ch->q.front()); ch->q.pop(); return v;
    }}));
    globals.set("tcp_connect", std::make_shared<NativeFunc>(NativeFunc{"tcp_connect", 2, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        std::string host = std::get<std::string>(a[0].data), port = std::to_string(static_cast<int>(std::get<double>(a[1].data)));
        struct addrinfo hints{}, *res = nullptr; hints.ai_family = AF_UNSPEC; hints.ai_socktype = SOCK_STREAM;
        if (getaddrinfo(host.c_str(), port.c_str(), &hints, &res) != 0 || !res) throw RuntimeError("Ma ymknch ittisal b " + host, l);
        int fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
        if (fd < 0 || connect(fd, res->ai_addr, res->ai_addrlen) < 0) { if (fd >= 0) close(fd); freeaddrinfo(res); throw RuntimeError("Fchel TCP", l); }
        freeaddrinfo(res); std::lock_guard<std::mutex> lk(g_conc_mtx); std::string sid = "sock_" + std::to_string(g_next_conc_id++); g_sockets[sid] = fd; return Value(sid);
    }}));
    globals.set("tcp_send", std::make_shared<NativeFunc>(NativeFunc{"tcp_send", 2, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        int fd = -1; { std::lock_guard<std::mutex> lk(g_conc_mtx); auto it = g_sockets.find(std::get<std::string>(a[0].data)); if (it == g_sockets.end()) throw RuntimeError("Socket ma kaynch", l); fd = it->second; }
        const std::string& d = std::get<std::string>(a[1].data); return Value(static_cast<double>(send(fd, d.data(), d.size(), 0)));
    }}));
    globals.set("tcp_recv", std::make_shared<NativeFunc>(NativeFunc{"tcp_recv", 2, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        int fd = -1; { std::lock_guard<std::mutex> lk(g_conc_mtx); auto it = g_sockets.find(std::get<std::string>(a[0].data)); if (it == g_sockets.end()) throw RuntimeError("Socket ma kaynch", l); fd = it->second; }
        size_t mb = static_cast<size_t>(std::max(1.0, std::get<double>(a[1].data))); std::string buf(mb, '\0');
        ssize_t n = recv(fd, buf.data(), mb, 0); if (n <= 0) return Value(std::string("")); buf.resize(static_cast<size_t>(n)); return Value(buf);
    }}));
    globals.set("tcp_close", std::make_shared<NativeFunc>(NativeFunc{"tcp_close", 1, [](Interpreter&, const std::vector<Value>& a, int) -> Value {
        std::lock_guard<std::mutex> lk(g_conc_mtx); auto it = g_sockets.find(std::get<std::string>(a[0].data)); if (it != g_sockets.end()) { close(it->second); g_sockets.erase(it); } return Value(true);
    }}));
}
}  // namespace lailang
