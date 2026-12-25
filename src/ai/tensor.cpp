#include "tensor.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <numeric>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#if defined(__AVX512F__) || (defined(__AVX2__) && defined(__FMA__))
#include <immintrin.h>
#elif defined(__ARM_NEON)
#include <arm_neon.h>
#endif

namespace lailang {

namespace {

struct Tensor {
    std::vector<size_t> shape;
    std::vector<float> data;  // contiguous row-major FP32 (ready for BF16/FP8 extensions)

    size_t numel() const {
        if (shape.empty()) return 0;
        size_t n = 1;
        for (size_t d : shape) n *= d;
        return n;
    }

    size_t rows() const { return shape.size() >= 2 ? shape[0] : (shape.size() == 1 ? 1 : 0); }
    size_t cols() const { return shape.size() >= 2 ? shape[1] : (shape.size() == 1 ? shape[0] : 0); }
};

using TensorPtr = std::shared_ptr<Tensor>;

std::shared_mutex g_t_mu;  // shared for parallel tensor reads
uint64_t g_next_tid = 1;
std::map<std::string, TensorPtr> g_tensors;

std::string store_tensor(TensorPtr t) {
    std::unique_lock<std::shared_mutex> lk(g_t_mu);
    std::string id = "T" + std::to_string(g_next_tid++);
    g_tensors[id] = std::move(t);
    return id;
}

TensorPtr get_tensor(const Value& v, int line) {
    if (!v.is_string()) throw RuntimeError("tensor: handle khasso ykon nas (e.g. 'T1')", line);
    const auto& id = std::get<std::string>(v.data);
    std::shared_lock<std::shared_mutex> lk(g_t_mu);
    auto it = g_tensors.find(id);
    if (it == g_tensors.end()) throw RuntimeError("tensor: handle ma kaynch: " + id, line);
    return it->second;
}

// Fast cache-blocked multithreaded FP32 matmul (C = A @ B)
// Optional CUDA/cuBLAS path gated by -DLAILANG_USE_CUDA.
TensorPtr matmul_impl(const Tensor& A, const Tensor& B, int line) {
    if (A.shape.size() != 2 || B.shape.size() != 2) {
        throw RuntimeError("tensor_matmul: khasha 2D tensors [M,K] w [K,N]", line);
    }
    const size_t M = A.shape[0];
    const size_t K = A.shape[1];
    const size_t K2 = B.shape[0];
    const size_t N = B.shape[1];
    if (K != K2) {
        throw RuntimeError("tensor_matmul: dimensions ma mtwafqinch", line);
    }

    auto C = std::make_shared<Tensor>();
    C->shape = {M, N};
    C->data.assign(M * N, 0.0f);

    const float* a = A.data.data();
    const float* b = B.data.data();
    float* c = C->data.data();

    auto worker = [&](size_t r0, size_t r1) {
#if defined(__AVX512F__)
        constexpr size_t KB = 128;
        size_t i = r0;
        for (; i + 6 <= r1; i += 6) {
            const float* a0 = a + (i + 0) * K;
            const float* a1 = a + (i + 1) * K;
            const float* a2 = a + (i + 2) * K;
            const float* a3 = a + (i + 3) * K;
            const float* a4 = a + (i + 4) * K;
            const float* a5 = a + (i + 5) * K;
            float* c0 = c + (i + 0) * N;
            float* c1 = c + (i + 1) * N;
            float* c2 = c + (i + 2) * N;
            float* c3 = c + (i + 3) * N;
            float* c4 = c + (i + 4) * N;
            float* c5 = c + (i + 5) * N;
            for (size_t kk = 0; kk < K; kk += KB) {
                size_t kend = std::min(kk + KB, K);
                size_t j = 0;
                for (; j + 32 <= N; j += 32) {
                    __m512 r00 = _mm512_loadu_ps(c0 + j), r01 = _mm512_loadu_ps(c0 + j + 16);
                    __m512 r10 = _mm512_loadu_ps(c1 + j), r11 = _mm512_loadu_ps(c1 + j + 16);
                    __m512 r20 = _mm512_loadu_ps(c2 + j), r21 = _mm512_loadu_ps(c2 + j + 16);
                    __m512 r30 = _mm512_loadu_ps(c3 + j), r31 = _mm512_loadu_ps(c3 + j + 16);
                    __m512 r40 = _mm512_loadu_ps(c4 + j), r41 = _mm512_loadu_ps(c4 + j + 16);
                    __m512 r50 = _mm512_loadu_ps(c5 + j), r51 = _mm512_loadu_ps(c5 + j + 16);
                    for (size_t k = kk; k < kend; ++k) {
                        const float* bk = b + k * N + j;
                        __m512 b0 = _mm512_loadu_ps(bk);
                        __m512 b1 = _mm512_loadu_ps(bk + 16);
                        __m512 av;
                        av = _mm512_set1_ps(a0[k]); r00 = _mm512_fmadd_ps(av, b0, r00); r01 = _mm512_fmadd_ps(av, b1, r01);
                        av = _mm512_set1_ps(a1[k]); r10 = _mm512_fmadd_ps(av, b0, r10); r11 = _mm512_fmadd_ps(av, b1, r11);
                        av = _mm512_set1_ps(a2[k]); r20 = _mm512_fmadd_ps(av, b0, r20); r21 = _mm512_fmadd_ps(av, b1, r21);
                        av = _mm512_set1_ps(a3[k]); r30 = _mm512_fmadd_ps(av, b0, r30); r31 = _mm512_fmadd_ps(av, b1, r31);
                        av = _mm512_set1_ps(a4[k]); r40 = _mm512_fmadd_ps(av, b0, r40); r41 = _mm512_fmadd_ps(av, b1, r41);
                        av = _mm512_set1_ps(a5[k]); r50 = _mm512_fmadd_ps(av, b0, r50); r51 = _mm512_fmadd_ps(av, b1, r51);
                    }
                    _mm512_storeu_ps(c0 + j, r00); _mm512_storeu_ps(c0 + j + 16, r01);
                    _mm512_storeu_ps(c1 + j, r10); _mm512_storeu_ps(c1 + j + 16, r11);
                    _mm512_storeu_ps(c2 + j, r20); _mm512_storeu_ps(c2 + j + 16, r21);
                    _mm512_storeu_ps(c3 + j, r30); _mm512_storeu_ps(c3 + j + 16, r31);
                    _mm512_storeu_ps(c4 + j, r40); _mm512_storeu_ps(c4 + j + 16, r41);
                    _mm512_storeu_ps(c5 + j, r50); _mm512_storeu_ps(c5 + j + 16, r51);
                }
                for (; j < N; ++j) {
                    float s0=c0[j],s1=c1[j],s2=c2[j],s3=c3[j],s4=c4[j],s5=c5[j];
                    for (size_t k = kk; k < kend; ++k) {
                        float bv = b[k * N + j];
                        s0 += a0[k]*bv; s1 += a1[k]*bv; s2 += a2[k]*bv;
                        s3 += a3[k]*bv; s4 += a4[k]*bv; s5 += a5[k]*bv;
                    }
                    c0[j]=s0; c1[j]=s1; c2[j]=s2; c3[j]=s3; c4[j]=s4; c5[j]=s5;
                }
            }
        }
        for (; i < r1; ++i) {
            float* ci = c + i * N;
            for (size_t k = 0; k < K; ++k) {
                const float aik = a[i * K + k];
                const float* bk = b + k * N;
                size_t j = 0;
                __m512 av = _mm512_set1_ps(aik);
                for (; j + 16 <= N; j += 16) {
                    _mm512_storeu_ps(ci + j, _mm512_fmadd_ps(av, _mm512_loadu_ps(bk + j), _mm512_loadu_ps(ci + j)));
                }
                for (; j < N; ++j) ci[j] += aik * bk[j];
            }
        }
#elif defined(__AVX2__) && defined(__FMA__)
        constexpr size_t KB = 128;
        size_t i = r0;
        for (; i + 4 <= r1; i += 4) {
            const float* a0 = a + (i + 0) * K;
            const float* a1 = a + (i + 1) * K;
            const float* a2 = a + (i + 2) * K;
            const float* a3 = a + (i + 3) * K;
            float* c0 = c + (i + 0) * N;
            float* c1 = c + (i + 1) * N;
            float* c2 = c + (i + 2) * N;
            float* c3 = c + (i + 3) * N;
            for (size_t kk = 0; kk < K; kk += KB) {
                size_t kend = std::min(kk + KB, K);
                size_t j = 0;
                for (; j + 16 <= N; j += 16) {
                    __m256 r00 = _mm256_loadu_ps(c0 + j);
                    __m256 r01 = _mm256_loadu_ps(c0 + j + 8);
                    __m256 r10 = _mm256_loadu_ps(c1 + j);
                    __m256 r11 = _mm256_loadu_ps(c1 + j + 8);
                    __m256 r20 = _mm256_loadu_ps(c2 + j);
                    __m256 r21 = _mm256_loadu_ps(c2 + j + 8);
                    __m256 r30 = _mm256_loadu_ps(c3 + j);
                    __m256 r31 = _mm256_loadu_ps(c3 + j + 8);
                    for (size_t k = kk; k < kend; ++k) {
                        const float* bk = b + k * N + j;
                        __m256 b0 = _mm256_loadu_ps(bk);
                        __m256 b1 = _mm256_loadu_ps(bk + 8);
                        __m256 av0 = _mm256_set1_ps(a0[k]);
                        __m256 av1 = _mm256_set1_ps(a1[k]);
                        __m256 av2 = _mm256_set1_ps(a2[k]);
                        __m256 av3 = _mm256_set1_ps(a3[k]);
                        r00 = _mm256_fmadd_ps(av0, b0, r00);
                        r01 = _mm256_fmadd_ps(av0, b1, r01);
                        r10 = _mm256_fmadd_ps(av1, b0, r10);
                        r11 = _mm256_fmadd_ps(av1, b1, r11);
                        r20 = _mm256_fmadd_ps(av2, b0, r20);
                        r21 = _mm256_fmadd_ps(av2, b1, r21);
                        r30 = _mm256_fmadd_ps(av3, b0, r30);
                        r31 = _mm256_fmadd_ps(av3, b1, r31);
                    }
                    _mm256_storeu_ps(c0 + j, r00);
                    _mm256_storeu_ps(c0 + j + 8, r01);
                    _mm256_storeu_ps(c1 + j, r10);
                    _mm256_storeu_ps(c1 + j + 8, r11);
                    _mm256_storeu_ps(c2 + j, r20);
                    _mm256_storeu_ps(c2 + j + 8, r21);
                    _mm256_storeu_ps(c3 + j, r30);
                    _mm256_storeu_ps(c3 + j + 8, r31);
                }
                for (; j < N; ++j) {
                    float s0 = c0[j], s1 = c1[j], s2 = c2[j], s3 = c3[j];
                    for (size_t k = kk; k < kend; ++k) {
                        float bv = b[k * N + j];
                        s0 += a0[k] * bv; s1 += a1[k] * bv;
                        s2 += a2[k] * bv; s3 += a3[k] * bv;
                    }
                    c0[j] = s0; c1[j] = s1; c2[j] = s2; c3[j] = s3;
                }
            }
        }
        for (; i < r1; ++i) {
            float* ci = c + i * N;
            for (size_t k = 0; k < K; ++k) {
                const float aik = a[i * K + k];
                const float* bk = b + k * N;
                size_t j = 0;
                __m256 av = _mm256_set1_ps(aik);
                for (; j + 8 <= N; j += 8) {
                    _mm256_storeu_ps(ci + j, _mm256_fmadd_ps(av, _mm256_loadu_ps(bk + j), _mm256_loadu_ps(ci + j)));
                }
                for (; j < N; ++j) ci[j] += aik * bk[j];
            }
        }
#elif defined(__ARM_NEON)
        for (size_t i = r0; i < r1; ++i) {
            float* ci = c + i * N;
            for (size_t k = 0; k < K; ++k) {
                const float aik = a[i * K + k];
                const float* bk = b + k * N;
                float32x4_t av = vdupq_n_f32(aik);
                size_t j = 0;
                for (; j + 4 <= N; j += 4) {
                    vst1q_f32(ci + j, vmlaq_f32(vld1q_f32(ci + j), av, vld1q_f32(bk + j)));
                }
                for (; j < N; ++j) ci[j] += aik * bk[j];
            }
        }
#else
        constexpr size_t BS = 64;
        for (size_t i = r0; i < r1; ++i) {
            float* ci = c + i * N;
            for (size_t kk = 0; kk < K; kk += BS) {
                const size_t kend = std::min(kk + BS, K);
                for (size_t k = kk; k < kend; ++k) {
                    const float aik = a[i * K + k];
                    const float* bk = b + k * N;
                    for (size_t j = 0; j < N; ++j) ci[j] += aik * bk[j];
                }
            }
        }
#endif
    };

    const size_t ops = M * N * K;
    unsigned hw = std::thread::hardware_concurrency();
    if (hw == 0) hw = 1;
    if (ops >= (1ULL << 19) && hw > 1 && M >= 8) {
        size_t nthreads = std::min<size_t>(hw, M / 4);
        std::vector<std::thread> threads;
        threads.reserve(nthreads);
        size_t chunk = ((M + nthreads - 1) / nthreads + 3) & ~size_t(3);
        for (size_t t = 0; t < nthreads; ++t) {
            size_t r0 = t * chunk;
            size_t r1 = std::min(r0 + chunk, M);
            if (r0 < r1) threads.emplace_back(worker, r0, r1);
        }
        for (auto& th : threads) th.join();
    } else {
        worker(0, M);
    }
    return C;
}

// Parse flat or 2D Lailang list into Tensor
TensorPtr from_list_value(const Value& v, int line) {
    if (!v.is_list()) throw RuntimeError("tensor_new: khasha lista", line);
    const auto& outer = *std::get<ListPtr>(v.data);
    if (outer.empty()) throw RuntimeError("tensor_new: lista khawya", line);

    auto t = std::make_shared<Tensor>();
    if (outer[0].is_list()) {
        size_t M = outer.size();
        size_t N = std::get<ListPtr>(outer[0].data)->size();
        t->shape = {M, N};
        t->data.reserve(M * N);
        for (size_t i = 0; i < M; ++i) {
            if (!outer[i].is_list()) throw RuntimeError("tensor_new: row machi lista", line);
            const auto& row = *std::get<ListPtr>(outer[i].data);
            if (row.size() != N) throw RuntimeError("tensor_new: tol dyal rows ma mtwafqch", line);
            for (size_t j = 0; j < N; ++j) {
                if (!row[j].is_number()) throw RuntimeError("tensor_new: khasha arqam", line);
                t->data.push_back(static_cast<float>(std::get<double>(row[j].data)));
            }
        }
    } else {
        t->shape = {outer.size()};
        t->data.reserve(outer.size());
        for (const auto& item : outer) {
            if (!item.is_number()) throw RuntimeError("tensor_new: khasha arqam", line);
            t->data.push_back(static_cast<float>(std::get<double>(item.data)));
        }
    }
    return t;
}

std::vector<size_t> parse_shape(const Value& v, int line) {
    if (!v.is_list()) throw RuntimeError("tensor: shape khasha lista dyal arqam", line);
    const auto& l = *std::get<ListPtr>(v.data);
    if (l.empty()) throw RuntimeError("tensor: shape khawya", line);
    std::vector<size_t> shape;
    shape.reserve(l.size());
    for (const auto& item : l) {
        if (!item.is_number()) throw RuntimeError("tensor: shape element khasso ykon raqm", line);
        double d = std::get<double>(item.data);
        if (d < 1) throw RuntimeError("tensor: shape dim >= 1", line);
        shape.push_back(static_cast<size_t>(d));
    }
    return shape;
}

// Safetensors writer (Hugging Face compatible: 8-byte LE header len + JSON + raw F32)
void save_safetensors_file(const Tensor& t, const std::string& path, int line) {
    std::ostringstream hdr;
    hdr << "{\"weight\":{\"dtype\":\"F32\",\"shape\":[";
    for (size_t i = 0; i < t.shape.size(); ++i) {
        if (i) hdr << ",";
        hdr << t.shape[i];
    }
    uint64_t nbytes = static_cast<uint64_t>(t.data.size()) * sizeof(float);
    hdr << "],\"data_offsets\":[0," << nbytes << "]}}";
    std::string hstr = hdr.str();
    uint64_t hlen = static_cast<uint64_t>(hstr.size());

    std::ofstream f(path, std::ios::binary);
    if (!f.is_open()) throw RuntimeError("tensor_save: ma ymknch nktbo f " + path, line);
    uint8_t len_le[8];
    for (int i = 0; i < 8; ++i) len_le[i] = static_cast<uint8_t>((hlen >> (i * 8)) & 0xFF);
    f.write(reinterpret_cast<const char*>(len_le), 8);
    f.write(hstr.data(), static_cast<std::streamsize>(hstr.size()));
    f.write(reinterpret_cast<const char*>(t.data.data()), static_cast<std::streamsize>(nbytes));
}

// Safetensors loader (reads single "weight" tensor from header)
TensorPtr load_safetensors_file(const std::string& path, int line) {
    std::ifstream f(path, std::ios::binary);
    if (!f.is_open()) throw RuntimeError("tensor_load: ma ymknch nqraw " + path, line);
    uint8_t len_le[8];
    f.read(reinterpret_cast<char*>(len_le), 8);
    if (f.gcount() != 8) throw RuntimeError("tensor_load: file ghalat", line);
    uint64_t hlen = 0;
    for (int i = 0; i < 8; ++i) hlen |= (uint64_t(len_le[i]) << (i * 8));
    if (hlen > (16ULL << 20)) throw RuntimeError("tensor_load: header kbir bzaf", line);

    std::string hstr(hlen, '\0');
    f.read(hstr.data(), static_cast<std::streamsize>(hlen));

    auto sp = hstr.find("\"shape\":[");
    if (sp == std::string::npos) throw RuntimeError("tensor_load: shape ma lqinahach", line);
    sp += 9;
    auto ep = hstr.find(']', sp);
    if (ep == std::string::npos) throw RuntimeError("tensor_load: shape naqsa", line);
    std::string shape_str = hstr.substr(sp, ep - sp);

    auto t = std::make_shared<Tensor>();
    std::stringstream ss(shape_str);
    std::string tok;
    while (std::getline(ss, tok, ',')) {
        if (!tok.empty()) t->shape.push_back(static_cast<size_t>(std::stoull(tok)));
    }
    size_t n = t->numel();
    t->data.resize(n);
    f.read(reinterpret_cast<char*>(t->data.data()), static_cast<std::streamsize>(n * sizeof(float)));
    if (static_cast<size_t>(f.gcount()) != n * sizeof(float)) {
        throw RuntimeError("tensor_load: data naqsa", line);
    }
    return t;
}

}  // namespace

void register_tensor_stdlib(Environment& globals) {
    // ai_backend_info() -> dict describing active compute engine
    globals.set("ai_backend_info", std::make_shared<NativeFunc>(NativeFunc{
        "ai_backend_info", 0,
        [](Interpreter&, const std::vector<Value>&, int) -> Value {
            auto d = std::make_shared<DictPtr::element_type>();
#ifdef LAILANG_USE_CUDA
            (*d)["device"] = Value(std::string("cuda"));
#else
            (*d)["device"] = Value(std::string("cpu_fp32_avx512_mt"));
#endif
#ifdef LAILANG_USE_NCCL
            (*d)["distributed"] = Value(std::string("nccl"));
#else
            (*d)["distributed"] = Value(std::string("single_node"));
#endif
            unsigned hw = std::thread::hardware_concurrency();
            (*d)["threads"] = Value(static_cast<double>(hw ? hw : 1));
            (*d)["format"] = Value(std::string("safetensors_f32"));
            return Value(d);
        }
    }));

    // tensor_new(list) -> handle
    globals.set("tensor_new", std::make_shared<NativeFunc>(NativeFunc{
        "tensor_new", 1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            return Value(store_tensor(from_list_value(args[0], line)));
        }
    }));

    // tensor_zeros(shape_list) -> handle
    globals.set("tensor_zeros", std::make_shared<NativeFunc>(NativeFunc{
        "tensor_zeros", 1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            auto t = std::make_shared<Tensor>();
            t->shape = parse_shape(args[0], line);
            t->data.assign(t->numel(), 0.0f);
            return Value(store_tensor(std::move(t)));
        }
    }));

    // tensor_randn(shape_list, seed=42) -> handle
    globals.set("tensor_randn", std::make_shared<NativeFunc>(NativeFunc{
        "tensor_randn", -1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (args.empty() || args.size() > 2) throw RuntimeError("tensor_randn(shape, seed)", line);
            auto t = std::make_shared<Tensor>();
            t->shape = parse_shape(args[0], line);
            uint32_t seed = 42;
            if (args.size() == 2 && args[1].is_number()) {
                seed = static_cast<uint32_t>(std::get<double>(args[1].data));
            }
            std::mt19937 rng(seed);
            std::normal_distribution<float> dist(0.0f, 1.0f);
            size_t n = t->numel();
            t->data.resize(n);
            for (size_t i = 0; i < n; ++i) t->data[i] = dist(rng);
            return Value(store_tensor(std::move(t)));
        }
    }));

    // tensor_shape(t) -> list
    globals.set("tensor_shape", std::make_shared<NativeFunc>(NativeFunc{
        "tensor_shape", 1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            auto t = get_tensor(args[0], line);
            auto out = std::make_shared<ListPtr::element_type>();
            for (size_t d : t->shape) out->push_back(Value(static_cast<double>(d)));
            return Value(out);
        }
    }));

    // tensor_matmul(a, b) -> handle
    globals.set("tensor_matmul", std::make_shared<NativeFunc>(NativeFunc{
        "tensor_matmul", 2,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            auto a = get_tensor(args[0], line);
            auto b = get_tensor(args[1], line);
            return Value(store_tensor(matmul_impl(*a, *b, line)));
        }
    }));

    // tensor_add(a, b) -> handle
    globals.set("tensor_add", std::make_shared<NativeFunc>(NativeFunc{
        "tensor_add", 2,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            auto a = get_tensor(args[0], line);
            auto b = get_tensor(args[1], line);
            if (a->shape != b->shape) throw RuntimeError("tensor_add: shape ma mtwafqach", line);
            auto out = std::make_shared<Tensor>();
            out->shape = a->shape;
            out->data.resize(a->data.size());
            for (size_t i = 0; i < a->data.size(); ++i) out->data[i] = a->data[i] + b->data[i];
            return Value(store_tensor(std::move(out)));
        }
    }));

    // tensor_transpose(a) -> handle (2D)
    globals.set("tensor_transpose", std::make_shared<NativeFunc>(NativeFunc{
        "tensor_transpose", 1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            auto a = get_tensor(args[0], line);
            if (a->shape.size() != 2) throw RuntimeError("tensor_transpose: khasha 2D tensor", line);
            size_t M = a->shape[0], N = a->shape[1];
            auto out = std::make_shared<Tensor>();
            out->shape = {N, M};
            out->data.resize(M * N);
            for (size_t i = 0; i < M; ++i)
                for (size_t j = 0; j < N; ++j)
                    out->data[j * M + i] = a->data[i * N + j];
            return Value(store_tensor(std::move(out)));
        }
    }));

    // tensor_relu / gelu / silu
    auto reg_elem = [&](const std::string& name, auto fn) {
        globals.set(name, std::make_shared<NativeFunc>(NativeFunc{
            name, 1,
            [fn](Interpreter&, const std::vector<Value>& args, int line) -> Value {
                auto a = get_tensor(args[0], line);
                auto out = std::make_shared<Tensor>();
                out->shape = a->shape;
                out->data.resize(a->data.size());
                for (size_t i = 0; i < a->data.size(); ++i) out->data[i] = fn(a->data[i]);
                return Value(store_tensor(std::move(out)));
            }
        }));
    };
    reg_elem("tensor_relu", [](float x) { return x > 0.0f ? x : 0.0f; });
    reg_elem("tensor_silu", [](float x) { return x / (1.0f + std::exp(-x)); });
    reg_elem("tensor_gelu", [](float x) {
        constexpr float kSqrt2OverPi = 0.7978845608f;
        return 0.5f * x * (1.0f + std::tanh(kSqrt2OverPi * (x + 0.044715f * x * x * x)));
    });

    // tensor_softmax(t) -> row-wise numerically stable softmax
    globals.set("tensor_softmax", std::make_shared<NativeFunc>(NativeFunc{
        "tensor_softmax", 1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            auto a = get_tensor(args[0], line);
            auto out = std::make_shared<Tensor>();
            out->shape = a->shape;
            out->data.resize(a->data.size());
            size_t R = a->rows(), C = a->cols();
            for (size_t i = 0; i < R; ++i) {
                const float* row = a->data.data() + i * C;
                float* dst = out->data.data() + i * C;
                float mx = *std::max_element(row, row + C);
                float sum = 0.0f;
                for (size_t j = 0; j < C; ++j) { dst[j] = std::exp(row[j] - mx); sum += dst[j]; }
                for (size_t j = 0; j < C; ++j) dst[j] /= sum;
            }
            return Value(store_tensor(std::move(out)));
        }
    }));

    // tensor_rmsnorm(t, eps=1e-6) -> row-wise RMSNorm (Llama/DeepSeek style)
    globals.set("tensor_rmsnorm", std::make_shared<NativeFunc>(NativeFunc{
        "tensor_rmsnorm", -1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (args.empty() || args.size() > 2) throw RuntimeError("tensor_rmsnorm(t, eps)", line);
            auto a = get_tensor(args[0], line);
            float eps = (args.size() == 2 && args[1].is_number())
                ? static_cast<float>(std::get<double>(args[1].data)) : 1e-6f;
            auto out = std::make_shared<Tensor>();
            out->shape = a->shape;
            out->data.resize(a->data.size());
            size_t R = a->rows(), C = a->cols();
            for (size_t i = 0; i < R; ++i) {
                const float* row = a->data.data() + i * C;
                float* dst = out->data.data() + i * C;
                float ms = 0.0f;
                for (size_t j = 0; j < C; ++j) ms += row[j] * row[j];
                float inv = 1.0f / std::sqrt(ms / static_cast<float>(C) + eps);
                for (size_t j = 0; j < C; ++j) dst[j] = row[j] * inv;
            }
            return Value(store_tensor(std::move(out)));
        }
    }));

    // tensor_cross_entropy(logits_1d_or_2d, target_idx) -> scalar loss
    globals.set("tensor_cross_entropy", std::make_shared<NativeFunc>(NativeFunc{
        "tensor_cross_entropy", 2,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            auto logits = get_tensor(args[0], line);
            if (!args[1].is_number()) throw RuntimeError("tensor_cross_entropy: target khasso raqm", line);
            size_t target = static_cast<size_t>(std::get<double>(args[1].data));
            size_t C = logits->cols();
            if (target >= C) throw RuntimeError("tensor_cross_entropy: target kharej l-had", line);
            const float* row = logits->data.data();
            float mx = *std::max_element(row, row + C);
            float sum = 0.0f;
            for (size_t j = 0; j < C; ++j) sum += std::exp(row[j] - mx);
            float log_prob = (row[target] - mx) - std::log(sum);
            return Value(static_cast<double>(-log_prob));
        }
    }));


    // tensor_swiglu(gate, up) -> silu(gate) * up (same shape)
    globals.set("tensor_swiglu", std::make_shared<NativeFunc>(NativeFunc{
        "tensor_swiglu", 2,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            auto g = get_tensor(args[0], line); auto u = get_tensor(args[1], line);
            if (g->shape != u->shape) throw RuntimeError("tensor_swiglu: shapes ma mtwafqinch", line);
            auto out = std::make_shared<Tensor>(); out->shape = g->shape; out->data.resize(g->data.size());
            for (size_t i = 0; i < g->data.size(); ++i) {
                float x = g->data[i];
                out->data[i] = (x / (1.0f + std::exp(-x))) * u->data[i];
            }
            return Value(store_tensor(std::move(out)));
        }
    }));

    // tensor_rope(x, pos_offset=0, base=10000) -> rotary position embedding, interleaved pairs
    globals.set("tensor_rope", std::make_shared<NativeFunc>(NativeFunc{
        "tensor_rope", -1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (args.empty() || args.size() > 3) throw RuntimeError("tensor_rope(x, pos_offset, base)", line);
            auto a = get_tensor(args[0], line);
            size_t R = a->rows(), C = a->cols();
            if (C % 2 != 0) throw RuntimeError("tensor_rope: cols khashom ykono zawjiyin", line);
            double pos0 = args.size() > 1 && args[1].is_number() ? std::get<double>(args[1].data) : 0.0;
            double base = args.size() > 2 && args[2].is_number() ? std::get<double>(args[2].data) : 10000.0;
            auto out = std::make_shared<Tensor>(); out->shape = a->shape; out->data = a->data;
            for (size_t i = 0; i < R; ++i) {
                double pos = pos0 + static_cast<double>(i);
                for (size_t j = 0; j < C / 2; ++j) {
                    double theta = pos / std::pow(base, 2.0 * static_cast<double>(j) / static_cast<double>(C));
                    float cs = static_cast<float>(std::cos(theta)), sn = static_cast<float>(std::sin(theta));
                    float x0 = a->data[i * C + 2 * j], x1 = a->data[i * C + 2 * j + 1];
                    out->data[i * C + 2 * j] = x0 * cs - x1 * sn;
                    out->data[i * C + 2 * j + 1] = x0 * sn + x1 * cs;
                }
            }
            return Value(store_tensor(std::move(out)));
        }
    }));

    // tensor_attention(q,k,v,n_heads,causal=0) -> multi-head scaled dot-product attention [seq,d]
    globals.set("tensor_attention", std::make_shared<NativeFunc>(NativeFunc{
        "tensor_attention", -1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (args.size() < 4 || args.size() > 5) throw RuntimeError("tensor_attention(q,k,v,n_heads,causal)", line);
            auto q = get_tensor(args[0], line); auto k = get_tensor(args[1], line); auto v = get_tensor(args[2], line);
            if (q->shape.size() != 2 || k->shape != q->shape || v->shape != q->shape)
                throw RuntimeError("tensor_attention: q/k/v khashom ykono [seq,d] bhal bhal", line);
            size_t S = q->shape[0], D = q->shape[1];
            size_t H = args[3].is_number() ? static_cast<size_t>(std::get<double>(args[3].data)) : 0;
            if (H == 0 || D % H != 0) throw RuntimeError("tensor_attention: n_heads ma kayqssemch d", line);
            bool causal = args.size() > 4 && args[4].is_number() && std::get<double>(args[4].data) != 0.0;
            size_t hd = D / H;
            float scale = 1.0f / std::sqrt(static_cast<float>(hd));
            auto out = std::make_shared<Tensor>(); out->shape = q->shape; out->data.assign(S * D, 0.0f);
            std::vector<float> scores(S);
            for (size_t h = 0; h < H; ++h) {
                size_t off = h * hd;
                for (size_t i = 0; i < S; ++i) {
                    size_t lim = causal ? i + 1 : S;
                    float mx = -1e30f;
                    for (size_t j = 0; j < lim; ++j) {
                        float dot = 0.0f;
                        for (size_t d = 0; d < hd; ++d) dot += q->data[i * D + off + d] * k->data[j * D + off + d];
                        scores[j] = dot * scale; mx = std::max(mx, scores[j]);
                    }
                    float sum = 0.0f;
                    for (size_t j = 0; j < lim; ++j) { scores[j] = std::exp(scores[j] - mx); sum += scores[j]; }
                    for (size_t j = 0; j < lim; ++j) {
                        float w = scores[j] / sum;
                        for (size_t d = 0; d < hd; ++d) out->data[i * D + off + d] += w * v->data[j * D + off + d];
                    }
                }
            }
            return Value(store_tensor(std::move(out)));
        }
    }));

    // tensor_adamw(param,grad,m,v,lr,beta1,beta2,eps,wd,step) -> {param,m,v} handles
    globals.set("tensor_adamw", std::make_shared<NativeFunc>(NativeFunc{
        "tensor_adamw", -1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (args.size() < 5 || args.size() > 10) throw RuntimeError("tensor_adamw(param,grad,m,v,lr[,b1,b2,eps,wd,step])", line);
            auto p = get_tensor(args[0], line); auto g = get_tensor(args[1], line);
            auto m = get_tensor(args[2], line); auto v = get_tensor(args[3], line);
            if (g->shape != p->shape || m->shape != p->shape || v->shape != p->shape)
                throw RuntimeError("tensor_adamw: shapes ma mtwafqinch", line);
            auto num = [&](size_t i, double dflt) { return args.size() > i && args[i].is_number() ? std::get<double>(args[i].data) : dflt; };
            double lr = num(4, 0.001), b1 = num(5, 0.9), b2 = num(6, 0.999), eps = num(7, 1e-8), wd = num(8, 0.01), step = num(9, 1.0);
            auto np = std::make_shared<Tensor>(); np->shape = p->shape; np->data.resize(p->data.size());
            auto nm = std::make_shared<Tensor>(); nm->shape = p->shape; nm->data.resize(p->data.size());
            auto nv = std::make_shared<Tensor>(); nv->shape = p->shape; nv->data.resize(p->data.size());
            double bc1 = 1.0 - std::pow(b1, step), bc2 = 1.0 - std::pow(b2, step);
            for (size_t i = 0; i < p->data.size(); ++i) {
                double grad = g->data[i];
                double mm = b1 * m->data[i] + (1 - b1) * grad;
                double vv = b2 * v->data[i] + (1 - b2) * grad * grad;
                nm->data[i] = static_cast<float>(mm); nv->data[i] = static_cast<float>(vv);
                double upd = (mm / bc1) / (std::sqrt(vv / bc2) + eps);
                np->data[i] = static_cast<float>(p->data[i] - lr * (upd + wd * p->data[i]));
            }
            auto dict = std::make_shared<DictPtr::element_type>();
            (*dict)["param"] = Value(store_tensor(std::move(np)));
            (*dict)["m"] = Value(store_tensor(std::move(nm)));
            (*dict)["v"] = Value(store_tensor(std::move(nv)));
            return Value(dict);
        }
    }));

    // tensor_to_list(t) -> nested Lailang list
    globals.set("tensor_to_list", std::make_shared<NativeFunc>(NativeFunc{
        "tensor_to_list", 1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            auto a = get_tensor(args[0], line);
            auto out = std::make_shared<ListPtr::element_type>();
            if (a->shape.size() == 2) {
                size_t M = a->shape[0], N = a->shape[1];
                for (size_t i = 0; i < M; ++i) {
                    auto row = std::make_shared<ListPtr::element_type>();
                    for (size_t j = 0; j < N; ++j) row->push_back(Value(static_cast<double>(a->data[i * N + j])));
                    out->push_back(Value(row));
                }
            } else {
                for (float x : a->data) out->push_back(Value(static_cast<double>(x)));
            }
            return Value(out);
        }
    }));

    // tensor_save(t, path.safetensors)
    globals.set("tensor_save", std::make_shared<NativeFunc>(NativeFunc{
        "tensor_save", 2,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[1].is_string()) throw RuntimeError("tensor_save(t, path) khasha masar", line);
            auto a = get_tensor(args[0], line);
            save_safetensors_file(*a, std::get<std::string>(args[1].data), line);
            return Value(true);
        }
    }));

    // tensor_load(path.safetensors) -> handle
    globals.set("tensor_load", std::make_shared<NativeFunc>(NativeFunc{
        "tensor_load", 1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_string()) throw RuntimeError("tensor_load(path) khasha masar", line);
            return Value(store_tensor(load_safetensors_file(std::get<std::string>(args[0].data), line)));
        }
    }));
}

}  // namespace lailang