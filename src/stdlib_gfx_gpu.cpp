#include "stdlib_gfx_gpu.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
#include <iostream>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <termios.h>
#include <unistd.h>
#include <sys/select.h>
#include <sys/types.h>
#include <sys/wait.h>
#endif
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#endif

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
static struct termios g_orig_termios;
static bool g_term_raw = false;

static void restore_game_terminal() {
    if (g_term_raw) {
        tcsetattr(STDIN_FILENO, TCSANOW, &g_orig_termios);
        std::cout << "\033[?25h\033[0m" << std::flush;
        g_term_raw = false;
    }
}
#endif

namespace lailang {
namespace {
struct Canvas2D {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;
    void set_pixel(int x, int y, uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
        if (x < 0 || y < 0 || x >= width || y >= height) return;
        size_t idx = (static_cast<size_t>(y) * width + x) * 4;
        rgba[idx] = r; rgba[idx + 1] = g; rgba[idx + 2] = b; rgba[idx + 3] = a;
    }
};
struct Scene3D { Canvas2D canvas; std::vector<float> zbuffer; };
std::mutex g_gfx_mtx;
long long g_next_gfx_id = 1;
std::unordered_map<std::string, std::shared_ptr<Canvas2D>> g_canvases;
std::unordered_map<std::string, std::shared_ptr<Scene3D>> g_scenes;

uint32_t crc32_compute(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) { crc ^= data[i]; for (int b = 0; b < 8; ++b) crc = (crc >> 1) ^ (0xEDB88320u & (-(crc & 1u))); }
    return ~crc;
}
void write_be32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back((v >> 24) & 0xFF); out.push_back((v >> 16) & 0xFF); out.push_back((v >> 8) & 0xFF); out.push_back(v & 0xFF);
}
void append_png_chunk(std::vector<uint8_t>& out, const char type[4], const std::vector<uint8_t>& payload) {
    write_be32(out, static_cast<uint32_t>(payload.size()));
    size_t ts = out.size(); out.insert(out.end(), type, type + 4); out.insert(out.end(), payload.begin(), payload.end());
    write_be32(out, crc32_compute(&out[ts], 4 + payload.size()));
}
bool save_canvas_png(const Canvas2D& c, const std::string& path) {
    size_t rb = 1 + static_cast<size_t>(c.width) * 4;
    std::vector<uint8_t> raw(rb * c.height);
    for (int y = 0; y < c.height; ++y) { raw[y * rb] = 0; std::copy_n(&c.rgba[static_cast<size_t>(y) * c.width * 4], static_cast<size_t>(c.width) * 4, &raw[y * rb + 1]); }
    uint32_t s1 = 1, s2 = 0;
    for (uint8_t b : raw) { s1 = (s1 + b) % 65521u; s2 = (s2 + s1) % 65521u; }
    std::vector<uint8_t> zlib_data = {0x78, 0x01};
    size_t pos = 0;
    while (pos < raw.size()) {
        size_t ch = std::min<size_t>(65535, raw.size() - pos);
        zlib_data.push_back((pos + ch == raw.size()) ? 0x01 : 0x00);
        uint16_t l16 = static_cast<uint16_t>(ch), nl16 = static_cast<uint16_t>(~l16);
        zlib_data.push_back(l16 & 0xFF); zlib_data.push_back((l16 >> 8) & 0xFF);
        zlib_data.push_back(nl16 & 0xFF); zlib_data.push_back((nl16 >> 8) & 0xFF);
        zlib_data.insert(zlib_data.end(), raw.begin() + pos, raw.begin() + pos + ch);
        pos += ch;
    }
    write_be32(zlib_data, (s2 << 16) | s1);
    std::vector<uint8_t> png = {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A}, ihdr;
    write_be32(ihdr, c.width); write_be32(ihdr, c.height);
    ihdr.insert(ihdr.end(), {8, 6, 0, 0, 0});
    append_png_chunk(png, "IHDR", ihdr); append_png_chunk(png, "IDAT", zlib_data); append_png_chunk(png, "IEND", {});
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
    return out.good();
}
uint8_t clamp_u8(double v) { return v < 0.0 ? 0 : (v > 255.0 ? 255 : static_cast<uint8_t>(v)); }
std::shared_ptr<Canvas2D> get_canvas(const Value& v, int line) {
    std::lock_guard<std::mutex> lk(g_gfx_mtx);
    auto it = g_canvases.find(std::get<std::string>(v.data));
    if (it == g_canvases.end()) throw RuntimeError("Canvas ma kaynch", line);
    return it->second;
}
std::shared_ptr<Scene3D> get_scene(const Value& v, int line) {
    std::lock_guard<std::mutex> lk(g_gfx_mtx);
    auto it = g_scenes.find(std::get<std::string>(v.data));
    if (it == g_scenes.end()) throw RuntimeError("3D Scene ma kaynach", line);
    return it->second;
}
struct Vec3 { float x, y, z; };
Vec3 rotate_xyz(Vec3 p, float rx, float ry, float rz) {
    float cx = std::cos(rx), sx = std::sin(rx), cy = std::cos(ry), sy = std::sin(ry), cz = std::cos(rz), sz = std::sin(rz);
    float y1 = p.y * cx - p.z * sx, z1 = p.y * sx + p.z * cx; p.y = y1; p.z = z1;
    float x2 = p.x * cy + p.z * sy, z2 = -p.x * sy + p.z * cy; p.x = x2; p.z = z2;
    float x3 = p.x * cz - p.y * sz, y3 = p.x * sz + p.y * cz; p.x = x3; p.y = y3;
    return p;
}
void draw_triangle_3d(Scene3D& sc, Vec3 v0, Vec3 v1, Vec3 v2, uint8_t br, uint8_t bg, uint8_t bb) {
    Vec3 e1{v1.x-v0.x, v1.y-v0.y, v1.z-v0.z}, e2{v2.x-v0.x, v2.y-v0.y, v2.z-v0.z};
    Vec3 n{e1.y*e2.z-e1.z*e2.y, e1.z*e2.x-e1.x*e2.z, e1.x*e2.y-e1.y*e2.x};
    float nl = std::sqrt(n.x*n.x + n.y*n.y + n.z*n.z); if (nl < 1e-6f) return;
    n.x/=nl; n.y/=nl; n.z/=nl;
    float lum = std::max(0.25f, std::min(1.0f, 0.35f + 0.65f * std::abs(n.x*0.3f + n.y*-0.5f + n.z*-0.8f)));
    uint8_t cr = static_cast<uint8_t>(br*lum), cg = static_cast<uint8_t>(bg*lum), cb = static_cast<uint8_t>(bb*lum);
    auto proj = [&](Vec3 p) -> Vec3 {
        float fov = static_cast<float>(std::min(sc.canvas.width, sc.canvas.height)) * 0.9f, z = std::max(0.2f, p.z);
        return Vec3{sc.canvas.width*0.5f + (p.x/z)*fov, sc.canvas.height*0.5f - (p.y/z)*fov, z};
    };
    Vec3 p0 = proj(v0), p1 = proj(v1), p2 = proj(v2);
    int minx = std::max(0, static_cast<int>(std::floor(std::min({p0.x, p1.x, p2.x}))));
    int maxx = std::min(sc.canvas.width - 1, static_cast<int>(std::ceil(std::max({p0.x, p1.x, p2.x}))));
    int miny = std::max(0, static_cast<int>(std::floor(std::min({p0.y, p1.y, p2.y}))));
    int maxy = std::min(sc.canvas.height - 1, static_cast<int>(std::ceil(std::max({p0.y, p1.y, p2.y}))));
    float area = (p1.x-p0.x)*(p2.y-p0.y) - (p1.y-p0.y)*(p2.x-p0.x);
    if (std::abs(area) < 1e-4f) return;
    for (int y = miny; y <= maxy; ++y) {
        for (int x = minx; x <= maxx; ++x) {
            float px = x + 0.5f, py = y + 0.5f;
            float w0 = ((p1.x-px)*(p2.y-py) - (p1.y-py)*(p2.x-px)) / area;
            float w1 = ((p2.x-px)*(p0.y-py) - (p2.y-py)*(p0.x-px)) / area;
            float w2 = 1.0f - w0 - w1;
            if (w0 >= 0.0f && w1 >= 0.0f && w2 >= 0.0f) {
                float z = w0*p0.z + w1*p1.z + w2*p2.z;
                size_t zi = static_cast<size_t>(y)*sc.canvas.width + x;
                if (z < sc.zbuffer[zi]) { sc.zbuffer[zi] = z; sc.canvas.set_pixel(x, y, cr, cg, cb); }
            }
        }
    }
}
}  // namespace

void register_gfx_gpu_stdlib(Environment& globals) {
    globals.set("rasem_jadid", std::make_shared<NativeFunc>(NativeFunc{"rasem_jadid", 2, [](Interpreter&, const std::vector<Value>& a, int) -> Value {
        int w = std::clamp(static_cast<int>(std::get<double>(a[0].data)), 1, 4096), h = std::clamp(static_cast<int>(std::get<double>(a[1].data)), 1, 4096);
        auto c = std::make_shared<Canvas2D>(); c->width = w; c->height = h; c->rgba.assign(static_cast<size_t>(w)*h*4, 255);
        std::lock_guard<std::mutex> lk(g_gfx_mtx); std::string id = "canvas_" + std::to_string(g_next_gfx_id++); g_canvases[id] = c; return Value(id);
    }}));
    globals.set("rasem_khalfiya", std::make_shared<NativeFunc>(NativeFunc{"rasem_khalfiya", 4, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        auto c = get_canvas(a[0], l); uint8_t r=clamp_u8(std::get<double>(a[1].data)), g=clamp_u8(std::get<double>(a[2].data)), b=clamp_u8(std::get<double>(a[3].data));
        for (size_t i=0; i<c->rgba.size(); i+=4) { c->rgba[i]=r; c->rgba[i+1]=g; c->rgba[i+2]=b; c->rgba[i+3]=255; } return Value(true);
    }}));
    globals.set("rasem_nqa", std::make_shared<NativeFunc>(NativeFunc{"rasem_nqa", 6, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        auto c = get_canvas(a[0], l); c->set_pixel(static_cast<int>(std::get<double>(a[1].data)), static_cast<int>(std::get<double>(a[2].data)),
            clamp_u8(std::get<double>(a[3].data)), clamp_u8(std::get<double>(a[4].data)), clamp_u8(std::get<double>(a[5].data))); return Value(true);
    }}));
    globals.set("rasem_khat", std::make_shared<NativeFunc>(NativeFunc{"rasem_khat", 8, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        auto c = get_canvas(a[0], l); int x0=std::get<double>(a[1].data), y0=std::get<double>(a[2].data), x1=std::get<double>(a[3].data), y1=std::get<double>(a[4].data);
        uint8_t r=clamp_u8(std::get<double>(a[5].data)), g=clamp_u8(std::get<double>(a[6].data)), b=clamp_u8(std::get<double>(a[7].data));
        int dx=std::abs(x1-x0), sx=x0<x1?1:-1, dy=-std::abs(y1-y0), sy=y0<y1?1:-1, err=dx+dy;
        while (true) { c->set_pixel(x0,y0,r,g,b); if (x0==x1 && y0==y1) break; int e2=2*err; if (e2>=dy){err+=dy;x0+=sx;} if (e2<=dx){err+=dx;y0+=sy;} } return Value(true);
    }}));
    globals.set("rasem_moraba3", std::make_shared<NativeFunc>(NativeFunc{"rasem_moraba3", 8, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        auto c = get_canvas(a[0], l); int x=std::get<double>(a[1].data), y=std::get<double>(a[2].data), w=std::get<double>(a[3].data), h=std::get<double>(a[4].data);
        uint8_t r=clamp_u8(std::get<double>(a[5].data)), g=clamp_u8(std::get<double>(a[6].data)), b=clamp_u8(std::get<double>(a[7].data));
        for (int py=y; py<y+h; ++py) for (int px=x; px<x+w; ++px) c->set_pixel(px,py,r,g,b); return Value(true);
    }}));
    globals.set("rasem_dayra", std::make_shared<NativeFunc>(NativeFunc{"rasem_dayra", 7, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        auto c = get_canvas(a[0], l); int cx=std::get<double>(a[1].data), cy=std::get<double>(a[2].data), rad=std::get<double>(a[3].data);
        uint8_t r=clamp_u8(std::get<double>(a[4].data)), g=clamp_u8(std::get<double>(a[5].data)), b=clamp_u8(std::get<double>(a[6].data));
        for (int dy=-rad; dy<=rad; ++dy) for (int dx=-rad; dx<=rad; ++dx) if (dx*dx+dy*dy<=rad*rad) c->set_pixel(cx+dx,cy+dy,r,g,b); return Value(true);
    }}));
    globals.set("rasem_hfed_png", std::make_shared<NativeFunc>(NativeFunc{"rasem_hfed_png", 2, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        return Value(save_canvas_png(*get_canvas(a[0], l), std::get<std::string>(a[1].data)));
    }}));
    globals.set("d3_scene", std::make_shared<NativeFunc>(NativeFunc{"d3_scene", 2, [](Interpreter&, const std::vector<Value>& a, int) -> Value {
        int w = std::clamp(static_cast<int>(std::get<double>(a[0].data)), 1, 2048), h = std::clamp(static_cast<int>(std::get<double>(a[1].data)), 1, 2048);
        auto sc = std::make_shared<Scene3D>(); sc->canvas.width = w; sc->canvas.height = h; sc->canvas.rgba.resize(static_cast<size_t>(w)*h*4);
        for (size_t i=0; i<sc->canvas.rgba.size(); i+=4) { sc->canvas.rgba[i]=15; sc->canvas.rgba[i+1]=23; sc->canvas.rgba[i+2]=42; sc->canvas.rgba[i+3]=255; }
        sc->zbuffer.assign(static_cast<size_t>(w)*h, std::numeric_limits<float>::infinity());
        std::lock_guard<std::mutex> lk(g_gfx_mtx); std::string id = "scene3d_" + std::to_string(g_next_gfx_id++); g_scenes[id] = sc; return Value(id);
    }}));
    globals.set("d3_cube", std::make_shared<NativeFunc>(NativeFunc{"d3_cube", 11, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        auto sc = get_scene(a[0], l);
        float cx=std::get<double>(a[1].data), cy=std::get<double>(a[2].data), cz=std::get<double>(a[3].data), hs=std::get<double>(a[4].data)*0.5f;
        float rx=std::get<double>(a[5].data), ry=std::get<double>(a[6].data), rz=std::get<double>(a[7].data);
        uint8_t r=clamp_u8(std::get<double>(a[8].data)), g=clamp_u8(std::get<double>(a[9].data)), b=clamp_u8(std::get<double>(a[10].data));
        Vec3 pts[8]={{-hs,-hs,-hs},{hs,-hs,-hs},{hs,hs,-hs},{-hs,hs,-hs},{-hs,-hs,hs},{hs,-hs,hs},{hs,hs,hs},{-hs,hs,hs}};
        for (auto& p : pts) { p = rotate_xyz(p, rx, ry, rz); p.x+=cx; p.y+=cy; p.z+=cz; }
        const int tris[12][3]={{0,1,2},{0,2,3},{4,6,5},{4,7,6},{0,4,5},{0,5,1},{3,2,6},{3,6,7},{0,3,7},{0,7,4},{1,5,6},{1,6,2}};
        for (const auto& t : tris) draw_triangle_3d(*sc, pts[t[0]], pts[t[1]], pts[t[2]], r, g, b);
        return Value(true);
    }}));
    globals.set("d3_sphere", std::make_shared<NativeFunc>(NativeFunc{"d3_sphere", 8, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        auto sc = get_scene(a[0], l);
        float cx=std::get<double>(a[1].data), cy=std::get<double>(a[2].data), cz=std::get<double>(a[3].data), rad=std::get<double>(a[4].data);
        uint8_t r=clamp_u8(std::get<double>(a[5].data)), g=clamp_u8(std::get<double>(a[6].data)), b=clamp_u8(std::get<double>(a[7].data));
        for (int i=0; i<12; ++i) {
            float la0=3.14159265f*(-0.5f+i/12.0f), la1=3.14159265f*(-0.5f+(i+1)/12.0f);
            for (int j=0; j<18; ++j) {
                float lo0=2.0f*3.14159265f*(j/18.0f), lo1=2.0f*3.14159265f*((j+1)/18.0f);
                auto sp=[&](float la, float lo){ return Vec3{cx+rad*std::cos(la)*std::cos(lo), cy+rad*std::sin(la), cz+rad*std::cos(la)*std::sin(lo)}; };
                Vec3 v0=sp(la0,lo0), v1=sp(la0,lo1), v2=sp(la1,lo1), v3=sp(la1,lo0);
                draw_triangle_3d(*sc, v0, v1, v2, r, g, b); draw_triangle_3d(*sc, v0, v2, v3, r, g, b);
            }
        }
        return Value(true);
    }}));
    globals.set("d3_render", std::make_shared<NativeFunc>(NativeFunc{"d3_render", 2, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        return Value(save_canvas_png(get_scene(a[0], l)->canvas, std::get<std::string>(a[1].data)));
    }}));
    globals.set("gpu_info", std::make_shared<NativeFunc>(NativeFunc{"gpu_info", 0, [](Interpreter&, const std::vector<Value>&, int) -> Value {
        auto d = std::make_shared<std::unordered_map<std::string, Value>>();
        unsigned int th = std::thread::hardware_concurrency(); if (th == 0) th = 4;
        (*d)["threads"] = Value(static_cast<double>(th));
        (*d)["backend"] = Value(std::string("C++20 Multi-Core Parallel Compute"));
#ifdef _WIN32
        (*d)["os"] = Value(std::string("windows"));
#else
        (*d)["os"] = Value(std::string("linux"));
#endif
        return Value(d);
    }}));
    globals.set("gpu_matmul", std::make_shared<NativeFunc>(NativeFunc{"gpu_matmul", 2, [](Interpreter&, const std::vector<Value>& a, int) -> Value {
        const auto& A = *std::get<ListPtr>(a[0].data); const auto& B = *std::get<ListPtr>(a[1].data);
        if (A.empty() || B.empty()) return Value(std::make_shared<std::vector<Value>>());
        size_t rA = A.size(), cA = std::get<ListPtr>(A[0].data)->size(), cB = std::get<ListPtr>(B[0].data)->size();
        std::vector<double> fA(rA*cA), fB(cA*cB), fC(rA*cB, 0.0);
        for (size_t i=0; i<rA; ++i) { const auto& r=*std::get<ListPtr>(A[i].data); for (size_t k=0; k<cA; ++k) fA[i*cA+k]=std::get<double>(r[k].data); }
        for (size_t k=0; k<cA; ++k) { const auto& r=*std::get<ListPtr>(B[k].data); for (size_t j=0; j<cB; ++j) fB[k*cB+j]=std::get<double>(r[j].data); }
        unsigned int nt = std::min<unsigned int>(std::max(1u, std::thread::hardware_concurrency()), static_cast<unsigned int>(rA));
        std::vector<std::thread> ws;
        for (unsigned int t=0; t<nt; ++t) {
            size_t rs=(rA*t)/nt, re=(rA*(t+1))/nt;
            ws.emplace_back([&, rs, re](){ for (size_t i=rs; i<re; ++i) for (size_t k=0; k<cA; ++k) { double aik=fA[i*cA+k]; for (size_t j=0; j<cB; ++j) fC[i*cB+j]+=aik*fB[k*cB+j]; } });
        }
        for (auto& w : ws) w.join();
        auto C = std::make_shared<std::vector<Value>>(); C->reserve(rA);
        for (size_t i=0; i<rA; ++i) { auto r=std::make_shared<std::vector<Value>>(); r->reserve(cB); for (size_t j=0; j<cB; ++j) r->emplace_back(fC[i*cB+j]); C->emplace_back(r); }
        return Value(C);
    }}));
    globals.set("win_show", std::make_shared<NativeFunc>(NativeFunc{"win_show", 2, [](Interpreter&, const std::vector<Value>& a, int line) -> Value {
        if (!a[1].is_string()) throw RuntimeError("win_show(canvas, png_path) khasha nas l png_path", line);
        std::string p = std::get<std::string>(a[1].data);
        std::error_code ec;
        if (!std::filesystem::is_regular_file(p, ec)) return Value(false);
#if defined(_WIN32)
        // Path is a separate ShellExecute parameter, never shell-parsed.
        HINSTANCE rc = ShellExecuteA(nullptr, "open", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return Value(reinterpret_cast<INT_PTR>(rc) > 32);
#elif defined(__EMSCRIPTEN__)
        return Value(true);
#else
        const char* disp = std::getenv("DISPLAY");
        if (!disp || !*disp) return Value(true);
        // fork/execvp argv, double-forked so we neither block nor leave a
        // zombie; a path with quotes/';' is one inert argument.
        pid_t pid = fork();
        if (pid < 0) return Value(false);
        if (pid == 0) {
            if (fork() != 0) _exit(0);
            setsid();
            int devnull = open("/dev/null", O_WRONLY);
            if (devnull >= 0) {
                dup2(devnull, STDOUT_FILENO);
                dup2(devnull, STDERR_FILENO);
                if (devnull > STDERR_FILENO) close(devnull);
            }
#if defined(__APPLE__)
            execlp("open", "open", p.c_str(), static_cast<char*>(nullptr));
#else
            execlp("xdg-open", "xdg-open", p.c_str(), static_cast<char*>(nullptr));
#endif
            _exit(127);
        }
        int status = 0;
        while (waitpid(pid, &status, 0) < 0) {
            if (errno != EINTR) break;
        }
        return Value(true);
#endif
    }}));

    // ================= 4. LAIGAME REAL-TIME ENGINE =================
    globals.set("game_init", std::make_shared<NativeFunc>(NativeFunc{
        "game_init", 0,
        [](Interpreter&, const std::vector<Value>&, int) -> Value {
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
            if (!g_term_raw && isatty(STDIN_FILENO)) {
                tcgetattr(STDIN_FILENO, &g_orig_termios);
                struct termios raw = g_orig_termios;
                raw.c_lflag &= ~(ICANON | ECHO);
                raw.c_cc[VMIN] = 0;
                raw.c_cc[VTIME] = 0;
                tcsetattr(STDIN_FILENO, TCSANOW, &raw);
                g_term_raw = true;
                std::atexit(restore_game_terminal);
            }
#endif
            std::cout << "\033[?25l\033[2J\033[H" << std::flush;
            return Value(true);
        }
    }));

    globals.set("game_quit", std::make_shared<NativeFunc>(NativeFunc{
        "game_quit", 0,
        [](Interpreter&, const std::vector<Value>&, int) -> Value {
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
            restore_game_terminal();
#endif
            std::cout << "\033[?25h\033[0m\n" << std::flush;
            return Value(true);
        }
    }));

    globals.set("game_key", std::make_shared<NativeFunc>(NativeFunc{
        "game_key", 0,
        [](Interpreter&, const std::vector<Value>&, int) -> Value {
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
            fd_set fds;
            FD_ZERO(&fds);
            FD_SET(STDIN_FILENO, &fds);
            struct timeval tv{0, 0};
            if (select(STDIN_FILENO + 1, &fds, nullptr, nullptr, &tv) > 0) {
                char buf[8] = {0};
                ssize_t n = read(STDIN_FILENO, buf, sizeof(buf) - 1);
                if (n > 0) {
                    if (buf[0] == '\033') {
                        if (n >= 3 && buf[1] == '[') {
                            if (buf[2] == 'A') return Value(std::string("UP"));
                            if (buf[2] == 'B') return Value(std::string("DOWN"));
                            if (buf[2] == 'C') return Value(std::string("RIGHT"));
                            if (buf[2] == 'D') return Value(std::string("LEFT"));
                        }
                        return Value(std::string("ESC"));
                    }
                    if (buf[0] == ' ') return Value(std::string("SPACE"));
                    return Value(std::string(1, buf[0]));
                }
            }
#endif
            return Value(std::string(""));
        }
    }));

    globals.set("game_render_ansi", std::make_shared<NativeFunc>(NativeFunc{
        "game_render_ansi", -1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (args.empty() || args.size() > 2) {
                throw RuntimeError("game_render_ansi(canvas[, hud_text])", line);
            }
            auto c = get_canvas(args[0], line);
            std::string hud = (args.size() == 2 && args[1].is_string()) ? std::get<std::string>(args[1].data) : "";
            std::string frame;
            frame.reserve(static_cast<size_t>(c->width) * c->height * 16 + 256);
            frame += "\033[H";
            if (!hud.empty()) {
                frame += "\033[1;36m" + hud + "\033[0m\033[K\n";
            }
            for (int y = 0; y < c->height; y += 2) {
                for (int x = 0; x < c->width; ++x) {
                    size_t i1 = (static_cast<size_t>(y) * c->width + x) * 4;
                    uint8_t r1 = c->rgba[i1], g1 = c->rgba[i1 + 1], b1 = c->rgba[i1 + 2];
                    uint8_t r2 = r1, g2 = g1, b2 = b1;
                    if (y + 1 < c->height) {
                        size_t i2 = (static_cast<size_t>(y + 1) * c->width + x) * 4;
                        r2 = c->rgba[i2]; g2 = c->rgba[i2 + 1]; b2 = c->rgba[i2 + 2];
                    }
                    char seq[48];
                    int len = std::snprintf(seq, sizeof(seq), "\033[38;2;%u;%u;%um\033[48;2;%u;%u;%um\xE2\x96\x80",
                                            r1, g1, b1, r2, g2, b2);
                    frame.append(seq, static_cast<size_t>(len));
                }
                frame += "\033[0m\n";
            }
            std::cout << frame << std::flush;
            return Value(true);
        }
    }));
}
}  // namespace lailang
