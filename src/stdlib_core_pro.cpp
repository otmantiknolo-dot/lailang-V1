#include "stdlib_core_pro.hpp"
#include <arpa/inet.h>
#include <array>
#include <condition_variable>
#include <cstdint>
#include <cmath>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#ifndef __EMSCRIPTEN__
#include <dlfcn.h>
#endif
#include <future>
#include <iomanip>
#include <memory>
#include <mutex>
#include <netdb.h>
#include <queue>
#include <regex>
#include <sstream>
#include <string>
#include <sys/select.h>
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
    // tcp_connect(host, port[, timeout_ms]) — timeout optional (default blocking)
    globals.set("tcp_connect", std::make_shared<NativeFunc>(NativeFunc{"tcp_connect", -1, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        if (a.size() < 2 || a.size() > 3 || !a[0].is_string() || !a[1].is_number())
            throw RuntimeError("tcp_connect(host, port[, timeout_ms])", l);
        std::string host = std::get<std::string>(a[0].data), port = std::to_string(static_cast<int>(std::get<double>(a[1].data)));
        int timeout_ms = (a.size() == 3 && a[2].is_number()) ? static_cast<int>(std::get<double>(a[2].data)) : 0;
        struct addrinfo hints{}, *res = nullptr; hints.ai_family = AF_UNSPEC; hints.ai_socktype = SOCK_STREAM;
        if (getaddrinfo(host.c_str(), port.c_str(), &hints, &res) != 0 || !res) throw RuntimeError("Ma ymknch ittisal b " + host, l);
        int fd = -1; bool ok = false;
        for (struct addrinfo* rp = res; rp && !ok; rp = rp->ai_next) {
            fd = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
            if (fd < 0) continue;
            if (timeout_ms > 0) {
                int flags = fcntl(fd, F_GETFL, 0);
                fcntl(fd, F_SETFL, flags | O_NONBLOCK);
                int rc = connect(fd, rp->ai_addr, rp->ai_addrlen);
                if (rc == 0) ok = true;
                else if (errno == EINPROGRESS) {
                    fd_set wf; FD_ZERO(&wf); FD_SET(fd, &wf);
                    struct timeval tv{timeout_ms / 1000, (timeout_ms % 1000) * 1000};
                    if (select(fd + 1, nullptr, &wf, nullptr, &tv) > 0) {
                        int err = 0; socklen_t elen = sizeof(err);
                        if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &elen) == 0 && err == 0) ok = true;
                    }
                }
                fcntl(fd, F_SETFL, flags);
            } else {
                ok = connect(fd, rp->ai_addr, rp->ai_addrlen) == 0;
            }
            if (!ok) { close(fd); fd = -1; }
        }
        freeaddrinfo(res);
        if (!ok) throw RuntimeError("Fchel TCP", l);
        std::lock_guard<std::mutex> lk(g_conc_mtx); std::string sid = "sock_" + std::to_string(g_next_conc_id++); g_sockets[sid] = fd; return Value(sid);
    }}));
    // tcp_listen(port) -> server socket id (binds 0.0.0.0, SO_REUSEADDR)
    globals.set("tcp_listen", std::make_shared<NativeFunc>(NativeFunc{"tcp_listen", 1, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        if (!a[0].is_number()) throw RuntimeError("tcp_listen(port) khasha raqm", l);
        int port = static_cast<int>(std::get<double>(a[0].data));
        int fd = socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0) throw RuntimeError("Fchel tcp_listen: socket", l);
        int one = 1; setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
        struct sockaddr_in addr{}; addr.sin_family = AF_INET; addr.sin_addr.s_addr = INADDR_ANY;
        addr.sin_port = htons(static_cast<uint16_t>(port));
        if (bind(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) < 0 || listen(fd, 16) < 0) {
            close(fd); throw RuntimeError("Fchel tcp_listen 3la port " + std::to_string(port), l);
        }
        std::lock_guard<std::mutex> lk(g_conc_mtx); std::string sid = "sock_" + std::to_string(g_next_conc_id++); g_sockets[sid] = fd; return Value(sid);
    }}));
    // tcp_accept(server_id[, timeout_ms]) -> client socket id, "" on timeout
    globals.set("tcp_accept", std::make_shared<NativeFunc>(NativeFunc{"tcp_accept", -1, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        if (a.empty() || a.size() > 2 || !a[0].is_string()) throw RuntimeError("tcp_accept(server_id[, timeout_ms])", l);
        int sfd = -1; { std::lock_guard<std::mutex> lk(g_conc_mtx); auto it = g_sockets.find(std::get<std::string>(a[0].data)); if (it == g_sockets.end()) throw RuntimeError("Socket ma kaynch", l); sfd = it->second; }
        int timeout_ms = (a.size() == 2 && a[1].is_number()) ? static_cast<int>(std::get<double>(a[1].data)) : 0;
        if (timeout_ms > 0) {
            fd_set rf; FD_ZERO(&rf); FD_SET(sfd, &rf);
            struct timeval tv{timeout_ms / 1000, (timeout_ms % 1000) * 1000};
            if (select(sfd + 1, &rf, nullptr, nullptr, &tv) <= 0) return Value(std::string(""));
        }
        int cfd = accept(sfd, nullptr, nullptr);
        if (cfd < 0) throw RuntimeError("Fchel tcp_accept", l);
        std::lock_guard<std::mutex> lk(g_conc_mtx); std::string sid = "sock_" + std::to_string(g_next_conc_id++); g_sockets[sid] = cfd; return Value(sid);
    }}));
    globals.set("tcp_send", std::make_shared<NativeFunc>(NativeFunc{"tcp_send", 2, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        int fd = -1; { std::lock_guard<std::mutex> lk(g_conc_mtx); auto it = g_sockets.find(std::get<std::string>(a[0].data)); if (it == g_sockets.end()) throw RuntimeError("Socket ma kaynch", l); fd = it->second; }
        const std::string& d = std::get<std::string>(a[1].data); return Value(static_cast<double>(send(fd, d.data(), d.size(), 0)));
    }}));
    // tcp_recv(id, max_bytes[, timeout_ms]) — "" on timeout/close
    globals.set("tcp_recv", std::make_shared<NativeFunc>(NativeFunc{"tcp_recv", -1, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        if (a.size() < 2 || a.size() > 3) throw RuntimeError("tcp_recv(id, max_bytes[, timeout_ms])", l);
        int fd = -1; { std::lock_guard<std::mutex> lk(g_conc_mtx); auto it = g_sockets.find(std::get<std::string>(a[0].data)); if (it == g_sockets.end()) throw RuntimeError("Socket ma kaynch", l); fd = it->second; }
        int timeout_ms = (a.size() == 3 && a[2].is_number()) ? static_cast<int>(std::get<double>(a[2].data)) : 0;
        if (timeout_ms > 0) {
            fd_set rf; FD_ZERO(&rf); FD_SET(fd, &rf);
            struct timeval tv{timeout_ms / 1000, (timeout_ms % 1000) * 1000};
            if (select(fd + 1, &rf, nullptr, nullptr, &tv) <= 0) return Value(std::string(""));
        }
        size_t mb = static_cast<size_t>(std::max(1.0, std::get<double>(a[1].data))); std::string buf(mb, '\0');
        ssize_t n = recv(fd, buf.data(), mb, 0); if (n <= 0) return Value(std::string("")); buf.resize(static_cast<size_t>(n)); return Value(buf);
    }}));
    globals.set("tcp_close", std::make_shared<NativeFunc>(NativeFunc{"tcp_close", 1, [](Interpreter&, const std::vector<Value>& a, int) -> Value {
        std::lock_guard<std::mutex> lk(g_conc_mtx); auto it = g_sockets.find(std::get<std::string>(a[0].data)); if (it != g_sockets.end()) { close(it->second); g_sockets.erase(it); } return Value(true);
    }}));

    // --- Systems, Binary, Antivirus & FFI (Lailang 9.0 Core) ---
    globals.set("bytes_qra", std::make_shared<NativeFunc>(NativeFunc{"bytes_qra", 1, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        if (!a[0].is_string()) throw RuntimeError("bytes_qra(path) khasha nas", l);
        std::ifstream f(std::get<std::string>(a[0].data), std::ios::binary);
        if (!f) throw RuntimeError("Ma ymknch nftah l-milaf: " + std::get<std::string>(a[0].data), l);
        std::ostringstream oss; oss << f.rdbuf(); return Value(oss.str());
    }}));
    globals.set("bytes_kteb", std::make_shared<NativeFunc>(NativeFunc{"bytes_kteb", 2, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        if (!a[0].is_string() || !a[1].is_string()) throw RuntimeError("bytes_kteb(path, data) khasha 2 nas", l);
        std::ofstream f(std::get<std::string>(a[0].data), std::ios::binary);
        if (!f) throw RuntimeError("Ma ymknch nkteb l-milaf: " + std::get<std::string>(a[0].data), l);
        const std::string& d = std::get<std::string>(a[1].data);
        f.write(d.data(), static_cast<std::streamsize>(d.size())); return Value(true);
    }}));
    globals.set("bytes_hex", std::make_shared<NativeFunc>(NativeFunc{"bytes_hex", 1, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        if (!a[0].is_string()) throw RuntimeError("bytes_hex(data) khasha nas", l);
        static constexpr char HEX[] = "0123456789abcdef";
        const std::string& d = std::get<std::string>(a[0].data);
        std::string out; out.reserve(d.size() * 2);
        for (unsigned char c : d) { out.push_back(HEX[c >> 4]); out.push_back(HEX[c & 0x0F]); }
        return Value(out);
    }}));
    globals.set("hex_bytes", std::make_shared<NativeFunc>(NativeFunc{"hex_bytes", 1, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        if (!a[0].is_string()) throw RuntimeError("hex_bytes(hex) khasha nas", l);
        const std::string& h = std::get<std::string>(a[0].data);
        if (h.size() % 2 != 0) throw RuntimeError("hex_bytes: tol khaso ykon zawji", l);
        auto hv = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return 10 + c - 'a';
            if (c >= 'A' && c <= 'F') return 10 + c - 'A';
            return -1;
        };
        std::string out; out.reserve(h.size() / 2);
        for (size_t i = 0; i < h.size(); i += 2) {
            int hi = hv(h[i]), lo = hv(h[i + 1]);
            if (hi < 0 || lo < 0) throw RuntimeError("hex_bytes: harf machi hex", l);
            out.push_back(static_cast<char>((hi << 4) | lo));
        }
        return Value(out);
    }}));
    globals.set("sha256_file", std::make_shared<NativeFunc>(NativeFunc{"sha256_file", 1, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        if (!a[0].is_string()) throw RuntimeError("sha256_file(path) khasha nas", l);
        std::ifstream f(std::get<std::string>(a[0].data), std::ios::binary);
        if (!f) throw RuntimeError("Ma ymknch nftah l-milaf: " + std::get<std::string>(a[0].data), l);
        std::ostringstream oss; oss << f.rdbuf();
        return Value(sha256_hex(oss.str()));
    }}));
    globals.set("bytes_search", std::make_shared<NativeFunc>(NativeFunc{"bytes_search", 2, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        if (!a[0].is_string() || !a[1].is_string()) throw RuntimeError("bytes_search(data, pattern) khasha 2 nas", l);
        const std::string& hay = std::get<std::string>(a[0].data);
        const std::string& pat = std::get<std::string>(a[1].data);
        auto res = std::make_shared<std::vector<Value>>();
        if (pat.empty()) return Value(res);
        size_t pos = 0;
        while ((pos = hay.find(pat, pos)) != std::string::npos) {
            res->emplace_back(static_cast<double>(pos));
            pos += 1;
        }
        return Value(res);
    }}));
    globals.set("entropy", std::make_shared<NativeFunc>(NativeFunc{"entropy", 1, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        if (!a[0].is_string()) throw RuntimeError("entropy(data) khasha nas", l);
        const std::string& d = std::get<std::string>(a[0].data);
        if (d.empty()) return Value(0.0);
        uint64_t freq[256] = {};
        for (unsigned char c : d) freq[c]++;
        double ent = 0.0, n = static_cast<double>(d.size());
        for (int i = 0; i < 256; ++i) {
            if (freq[i] > 0) { double p = static_cast<double>(freq[i]) / n; ent -= p * std::log2(p); }
        }
        return Value(ent);
    }}));
#ifndef __EMSCRIPTEN__
    static std::unordered_map<std::string, void*> g_ffi_libs;
    globals.set("ffi_load", std::make_shared<NativeFunc>(NativeFunc{"ffi_load", 1, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        if (!a[0].is_string()) throw RuntimeError("ffi_load(path.so) khasha nas", l);
        void* h = dlopen(std::get<std::string>(a[0].data).c_str(), RTLD_LAZY);
        if (!h) { const char* err = dlerror(); throw RuntimeError(std::string("FFI dlopen fchel: ") + (err ? err : "unknown"), l); }
        std::lock_guard<std::mutex> lk(g_conc_mtx);
        std::string id = "ffi_" + std::to_string(g_next_conc_id++);
        g_ffi_libs[id] = h;
        return Value(id);
    }}));
    globals.set("ffi_call_d", std::make_shared<NativeFunc>(NativeFunc{"ffi_call_d", 3, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        if (!a[0].is_string() || !a[1].is_string() || !a[2].is_list()) throw RuntimeError("ffi_call_d(lib, sym, [args])", l);
        void* h = nullptr;
        { std::lock_guard<std::mutex> lk(g_conc_mtx); auto it = g_ffi_libs.find(std::get<std::string>(a[0].data)); if (it == g_ffi_libs.end()) throw RuntimeError("FFI lib ma kaynach", l); h = it->second; }
        dlerror();
        void* sym = dlsym(h, std::get<std::string>(a[1].data).c_str());
        if (!sym) throw RuntimeError("FFI dlsym ma lqach: " + std::get<std::string>(a[1].data), l);
        const auto& args = *std::get<ListPtr>(a[2].data);
        auto num = [&](size_t i) -> double { return std::get<double>(args[i].data); };
        if (args.size() == 0) return Value(reinterpret_cast<double(*)()>(sym)());
        if (args.size() == 1) return Value(reinterpret_cast<double(*)(double)>(sym)(num(0)));
        if (args.size() == 2) return Value(reinterpret_cast<double(*)(double, double)>(sym)(num(0), num(1)));
        if (args.size() == 3) return Value(reinterpret_cast<double(*)(double, double, double)>(sym)(num(0), num(1), num(2)));
        throw RuntimeError("ffi_call_d: katd3am 0..3 double args", l);
    }}));
    globals.set("ffi_close", std::make_shared<NativeFunc>(NativeFunc{"ffi_close", 1, [](Interpreter&, const std::vector<Value>& a, int) -> Value {
        std::lock_guard<std::mutex> lk(g_conc_mtx);
        auto it = g_ffi_libs.find(std::get<std::string>(a[0].data));
        if (it != g_ffi_libs.end()) { dlclose(it->second); g_ffi_libs.erase(it); }
        return Value(true);
    }}));
#endif
}
}  // namespace lailang
