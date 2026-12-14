#include "stdlib_ai.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <memory>
#include <random>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace lailang {

namespace {

enum class ActType { RELU, TANH, SIGMOID, GELU };

ActType parse_act(const std::string& s) {
    if (s == "relu" || s == "RELU") return ActType::RELU;
    if (s == "sigmoid" || s == "SIGMOID") return ActType::SIGMOID;
    if (s == "gelu" || s == "GELU") return ActType::GELU;
    return ActType::TANH;
}

std::string act_to_str(ActType a) {
    switch (a) {
        case ActType::RELU: return "relu";
        case ActType::SIGMOID: return "sigmoid";
        case ActType::GELU: return "gelu";
        case ActType::TANH: default: return "tanh";
    }
}

inline double act_fn(double x, ActType a) {
    switch (a) {
        case ActType::RELU: return x > 0.0 ? x : 0.01 * x;
        case ActType::SIGMOID: return 1.0 / (1.0 + std::exp(-std::clamp(x, -30.0, 30.0)));
        case ActType::GELU: {
            double c = 0.7978845608028654 * (x + 0.044715 * x * x * x);
            return 0.5 * x * (1.0 + std::tanh(c));
        }
        case ActType::TANH: default: return std::tanh(x);
    }
}

inline double act_deriv(double z, double a_val, ActType a) {
    switch (a) {
        case ActType::RELU: return z > 0.0 ? 1.0 : 0.01;
        case ActType::SIGMOID: return a_val * (1.0 - a_val);
        case ActType::GELU: {
            double k = 0.7978845608028654;
            double inner = k * (z + 0.044715 * z * z * z);
            double t = std::tanh(inner);
            double sech2 = 1.0 - t * t;
            double d_inner = k * (1.0 + 3.0 * 0.044715 * z * z);
            return 0.5 * (1.0 + t) + 0.5 * z * sech2 * d_inner;
        }
        case ActType::TANH: default: return 1.0 - a_val * a_val;
    }
}

struct DenseLayer {
    size_t in_dim = 0;
    size_t out_dim = 0;
    std::vector<double> W, b, mW, vW, mb, vb;
    std::vector<double> last_in, last_z, last_a;
};

struct NeuralNet {
    std::vector<size_t> arch;
    ActType hidden_act = ActType::TANH;
    std::vector<DenseLayer> layers;
    size_t adam_step = 0;

    void init(const std::vector<size_t>& dims, ActType act) {
        arch = dims;
        hidden_act = act;
        layers.clear();
        adam_step = 0;
        std::mt19937_64 rng(42);
        for (size_t i = 0; i + 1 < dims.size(); ++i) {
            DenseLayer L;
            L.in_dim = dims[i];
            L.out_dim = dims[i + 1];
            double scale = (act == ActType::RELU || act == ActType::GELU)
                ? std::sqrt(2.0 / static_cast<double>(L.in_dim))
                : std::sqrt(1.0 / static_cast<double>(L.in_dim));
            std::normal_distribution<double> dist(0.0, scale);
            L.W.resize(L.out_dim * L.in_dim);
            for (auto& w : L.W) w = dist(rng);
            L.b.assign(L.out_dim, 0.0);
            L.mW.assign(L.W.size(), 0.0);
            L.vW.assign(L.W.size(), 0.0);
            L.mb.assign(L.out_dim, 0.0);
            L.vb.assign(L.out_dim, 0.0);
            layers.push_back(std::move(L));
        }
    }

    std::vector<double> forward(const std::vector<double>& x, bool cache) {
        std::vector<double> cur = x;
        for (size_t li = 0; li < layers.size(); ++li) {
            auto& L = layers[li];
            bool is_last = (li + 1 == layers.size());
            std::vector<double> z(L.out_dim, 0.0);
            std::vector<double> a(L.out_dim, 0.0);
            for (size_t o = 0; o < L.out_dim; ++o) {
                double sum = L.b[o];
                const double* row = &L.W[o * L.in_dim];
                for (size_t i = 0; i < L.in_dim; ++i) sum += row[i] * cur[i];
                z[o] = sum;
                a[o] = is_last ? sum : act_fn(sum, hidden_act);
            }
            if (cache) { L.last_in = cur; L.last_z = z; L.last_a = a; }
            cur = std::move(a);
        }
        return cur;
    }

    double train_epoch(const std::vector<std::vector<double>>& X,
                       const std::vector<std::vector<double>>& Y, double lr) {
        size_t n = X.size();
        if (n == 0 || layers.empty()) return 0.0;
        std::vector<std::vector<double>> gW(layers.size()), gb(layers.size());
        for (size_t li = 0; li < layers.size(); ++li) {
            gW[li].assign(layers[li].W.size(), 0.0);
            gb[li].assign(layers[li].b.size(), 0.0);
        }
        double total_loss = 0.0;
        size_t out_dim = layers.back().out_dim;
        for (size_t s = 0; s < n; ++s) {
            auto pred = forward(X[s], true);
            std::vector<double> delta(out_dim, 0.0);
            for (size_t o = 0; o < out_dim; ++o) {
                double diff = pred[o] - Y[s][o];
                total_loss += diff * diff;
                delta[o] = (2.0 * diff) / static_cast<double>(out_dim);
            }
            for (int li = static_cast<int>(layers.size()) - 1; li >= 0; --li) {
                auto& L = layers[static_cast<size_t>(li)];
                bool is_last = (static_cast<size_t>(li) + 1 == layers.size());
                std::vector<double> dz(L.out_dim, 0.0);
                for (size_t o = 0; o < L.out_dim; ++o) {
                    dz[o] = is_last ? delta[o] : delta[o] * act_deriv(L.last_z[o], L.last_a[o], hidden_act);
                    gb[static_cast<size_t>(li)][o] += dz[o];
                    double* gw_row = &gW[static_cast<size_t>(li)][o * L.in_dim];
                    for (size_t i = 0; i < L.in_dim; ++i) gw_row[i] += dz[o] * L.last_in[i];
                }
                if (li > 0) {
                    std::vector<double> next_delta(L.in_dim, 0.0);
                    for (size_t o = 0; o < L.out_dim; ++o) {
                        const double* w_row = &L.W[o * L.in_dim];
                        double d = dz[o];
                        for (size_t i = 0; i < L.in_dim; ++i) next_delta[i] += w_row[i] * d;
                    }
                    delta = std::move(next_delta);
                }
            }
        }
        adam_step++;
        const double b1 = 0.9, b2 = 0.999, eps = 1e-8;
        const double bc1 = 1.0 - std::pow(b1, static_cast<double>(adam_step));
        const double bc2 = 1.0 - std::pow(b2, static_cast<double>(adam_step));
        const double inv_n = 1.0 / static_cast<double>(n);
        for (size_t li = 0; li < layers.size(); ++li) {
            auto& L = layers[li];
            for (size_t k = 0; k < L.W.size(); ++k) {
                double g = std::clamp(gW[li][k] * inv_n, -5.0, 5.0);
                L.mW[k] = b1 * L.mW[k] + (1.0 - b1) * g;
                L.vW[k] = b2 * L.vW[k] + (1.0 - b2) * g * g;
                L.W[k] -= lr * (L.mW[k] / bc1) / (std::sqrt(L.vW[k] / bc2) + eps);
            }
            for (size_t o = 0; o < L.out_dim; ++o) {
                double g = std::clamp(gb[li][o] * inv_n, -5.0, 5.0);
                L.mb[o] = b1 * L.mb[o] + (1.0 - b1) * g;
                L.vb[o] = b2 * L.vb[o] + (1.0 - b2) * g * g;
                L.b[o] -= lr * (L.mb[o] / bc1) / (std::sqrt(L.vb[o] / bc2) + eps);
            }
        }
        return total_loss / static_cast<double>(n * out_dim);
    }
};

std::unordered_map<std::string, std::shared_ptr<NeuralNet>> g_ai_models;
size_t g_ai_model_seq = 0;

std::shared_ptr<NeuralNet> get_model(const Value& v, int line) {
    if (!v.is_string()) throw RuntimeError("ai_model ID khaso ykon nass", line);
    auto id = std::get<std::string>(v.data);
    auto it = g_ai_models.find(id);
    if (it == g_ai_models.end()) throw RuntimeError("Model ma kaynch: " + id, line);
    return it->second;
}

std::vector<double> to_vec(const Value& v, int line) {
    if (v.is_number()) return {std::get<double>(v.data)};
    if (!v.is_list()) throw RuntimeError("Khas lista d arqam", line);
    const auto& lst = *std::get<ListPtr>(v.data);
    std::vector<double> out;
    out.reserve(lst.size());
    for (const auto& el : lst) {
        if (!el.is_number()) throw RuntimeError("Kol 3onsor f lista khaso ykon raqm", line);
        out.push_back(std::get<double>(el.data));
    }
    return out;
}

std::vector<std::vector<double>> to_mat(const Value& v, int line) {
    if (!v.is_list()) throw RuntimeError("Khas lista d data (2D)", line);
    const auto& lst = *std::get<ListPtr>(v.data);
    std::vector<std::vector<double>> out;
    out.reserve(lst.size());
    for (const auto& row : lst) out.push_back(to_vec(row, line));
    return out;
}

} // namespace

void register_ai_stdlib(Environment& globals) {
    globals.set("ai_namodaj", std::make_shared<NativeFunc>(NativeFunc{
        "ai_namodaj", -1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (args.empty() || !args[0].is_list())
                throw RuntimeError("ai_namodaj([tabaqat], \"tanh\") khasha lista d tabaqat", line);
            const auto& dims_val = *std::get<ListPtr>(args[0].data);
            if (dims_val.size() < 2)
                throw RuntimeError("ai_namodaj khasha 3la l-aqal 2 tabaqat [input, output]", line);
            std::vector<size_t> dims;
            for (const auto& d : dims_val) {
                if (!d.is_number() || std::get<double>(d.data) < 1.0)
                    throw RuntimeError("Kol tabaqa khasha tkon raqm >= 1", line);
                dims.push_back(static_cast<size_t>(std::get<double>(d.data)));
            }
            ActType act = ActType::TANH;
            if (args.size() >= 2 && args[1].is_string()) act = parse_act(std::get<std::string>(args[1].data));
            auto net = std::make_shared<NeuralNet>();
            net->init(dims, act);
            std::string id = "ai_model_" + std::to_string(++g_ai_model_seq);
            g_ai_models[id] = net;
            return Value(id);
        }
    }));

    globals.set("ai_darreb", std::make_shared<NativeFunc>(NativeFunc{
        "ai_darreb", -1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (args.size() < 3)
                throw RuntimeError("ai_darreb(model, X, Y, epochs, lr) khasha 3+ arguments", line);
            auto net = get_model(args[0], line);
            auto X = to_mat(args[1], line);
            auto Y = to_mat(args[2], line);
            if (X.empty() || X.size() != Y.size())
                throw RuntimeError("Tol d X w Y khaso ykon motasawi w ma khawich", line);
            for (size_t i = 0; i < X.size(); ++i) {
                if (X[i].size() != net->arch.front()) throw RuntimeError("Hajm input X ma kaytafeqch", line);
                if (Y[i].size() != net->arch.back()) throw RuntimeError("Hajm output Y ma kaytafeqch", line);
            }
            int epochs = (args.size() >= 4 && args[3].is_number()) ? static_cast<int>(std::get<double>(args[3].data)) : 200;
            double lr = (args.size() >= 5 && args[4].is_number()) ? std::get<double>(args[4].data) : 0.01;
            if (epochs < 1) epochs = 1;
            auto t0 = std::chrono::steady_clock::now();
            double last_loss = 0.0;
            for (int e = 0; e < epochs; ++e) last_loss = net->train_epoch(X, Y, lr);
            auto t1 = std::chrono::steady_clock::now();
            double secs = std::chrono::duration<double>(t1 - t0).count();
            auto dict = std::make_shared<std::unordered_map<std::string, Value>>();
            (*dict)["loss"] = Value(last_loss);
            (*dict)["epochs"] = Value(static_cast<double>(epochs));
            (*dict)["time"] = Value(secs);
            return Value(dict);
        }
    }));

    globals.set("ai_tawaqqa3", std::make_shared<NativeFunc>(NativeFunc{
        "ai_tawaqqa3", 2,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            auto net = get_model(args[0], line);
            if (!args[1].is_list()) throw RuntimeError("ai_tawaqqa3 khasha lista", line);
            const auto& lst = *std::get<ListPtr>(args[1].data);
            if (lst.empty()) return Value(std::make_shared<std::vector<Value>>());
            if (lst[0].is_list()) {
                auto batch = to_mat(args[1], line);
                auto res = std::make_shared<std::vector<Value>>();
                for (const auto& sample : batch) {
                    if (sample.size() != net->arch.front()) throw RuntimeError("Hajm input ma kaytafeqch", line);
                    auto out = net->forward(sample, false);
                    auto row = std::make_shared<std::vector<Value>>();
                    for (double v : out) row->push_back(Value(v));
                    res->push_back(Value(row));
                }
                return Value(res);
            }
            auto sample = to_vec(args[1], line);
            if (sample.size() != net->arch.front()) throw RuntimeError("Hajm input ma kaytafeqch", line);
            auto out = net->forward(sample, false);
            auto res = std::make_shared<std::vector<Value>>();
            for (double v : out) res->push_back(Value(v));
            return Value(res);
        }
    }));

    globals.set("ai_hfed", std::make_shared<NativeFunc>(NativeFunc{
        "ai_hfed", 2,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            auto net = get_model(args[0], line);
            if (!args[1].is_string()) throw RuntimeError("ai_hfed khasha masar nass", line);
            std::string path = std::get<std::string>(args[1].data);
            std::ofstream ofs(path);
            if (!ofs) throw RuntimeError("Ma qderch ykteb f: " + path, line);
            ofs << "LAIMODEL1\n" << act_to_str(net->hidden_act) << "\n" << net->arch.size();
            for (size_t d : net->arch) ofs << " " << d;
            ofs << "\n";
            for (const auto& L : net->layers) {
                for (size_t i = 0; i < L.W.size(); ++i) { if (i) ofs << " "; ofs << L.W[i]; }
                ofs << "\n";
                for (size_t i = 0; i < L.b.size(); ++i) { if (i) ofs << " "; ofs << L.b[i]; }
                ofs << "\n";
            }
            return Value(true);
        }
    }));

    globals.set("ai_jib", std::make_shared<NativeFunc>(NativeFunc{
        "ai_jib", 1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_string()) throw RuntimeError("ai_jib khasha masar nass", line);
            std::string path = std::get<std::string>(args[0].data);
            std::ifstream ifs(path);
            if (!ifs) throw RuntimeError("Ma lqach l-model f: " + path, line);
            std::string magic, act_str;
            if (!std::getline(ifs, magic) || magic != "LAIMODEL1") throw RuntimeError("Format d model machi shiha", line);
            if (!std::getline(ifs, act_str)) throw RuntimeError("Naqsa activation f model", line);
            size_t n_dims = 0;
            ifs >> n_dims;
            if (n_dims < 2) throw RuntimeError("Arch ma shihach", line);
            std::vector<size_t> dims(n_dims);
            for (size_t i = 0; i < n_dims; ++i) ifs >> dims[i];
            auto net = std::make_shared<NeuralNet>();
            net->init(dims, parse_act(act_str));
            for (auto& L : net->layers) {
                for (size_t i = 0; i < L.W.size(); ++i) ifs >> L.W[i];
                for (size_t i = 0; i < L.b.size(); ++i) ifs >> L.b[i];
            }
            std::string id = "ai_model_" + std::to_string(++g_ai_model_seq);
            g_ai_models[id] = net;
            return Value(id);
        }
    }));

    globals.set("ai_diqqa", std::make_shared<NativeFunc>(NativeFunc{
        "ai_diqqa", 3,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            auto net = get_model(args[0], line);
            auto X = to_mat(args[1], line);
            auto Y = to_mat(args[2], line);
            if (X.empty() || X.size() != Y.size()) throw RuntimeError("ai_diqqa: X w Y khashom ykono bhal bhal", line);
            double total = 0.0;
            size_t count = 0;
            for (size_t s = 0; s < X.size(); ++s) {
                auto pred = net->forward(X[s], false);
                for (size_t o = 0; o < pred.size() && o < Y[s].size(); ++o) {
                    double d = pred[o] - Y[s][o];
                    total += d * d;
                    count++;
                }
            }
            return Value(count ? total / static_cast<double>(count) : 0.0);
        }
    }));
}

} // namespace lailang
