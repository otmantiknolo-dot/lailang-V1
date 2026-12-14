#include "stdlib_web.hpp"
#include <arpa/inet.h>
#include <chrono>
#include <csignal>
#include <cctype>
#include <ctime>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <netdb.h>
#include <netinet/in.h>
#include <random>
#include <sstream>
#include <sys/socket.h>
#include <sys/time.h>
#include <thread>
#include <unistd.h>

namespace lailang {

namespace {

std::string url_decode(const std::string& in) {
    std::string out;
    for (size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '+') out += ' ';
        else if (in[i] == '%' && i + 2 < in.size()) {
            int val = 0;
            std::istringstream iss(in.substr(i + 1, 2));
            if (iss >> std::hex >> val) {
                out += static_cast<char>(val);
                i += 2;
            } else out += in[i];
        } else out += in[i];
    }
    return out;
}


std::string json_escape(const std::string& s) {
    std::string out = "\"";
    for (char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: out += c; break;
        }
    }
    out += "\"";
    return out;
}

std::string to_json(const Value& v) {
    if (v.is_none()) return "null";
    if (v.is_bool()) return std::get<bool>(v.data) ? "true" : "false";
    if (v.is_number()) return v.to_string();
    if (v.is_string()) return json_escape(std::get<std::string>(v.data));
    if (v.is_list()) {
        std::string out = "[";
        const auto& vec = *std::get<ListPtr>(v.data);
        for (size_t i = 0; i < vec.size(); ++i) {
            if (i > 0) out += ",";
            out += to_json(vec[i]);
        }
        return out + "]";
    }
    if (v.is_dict()) {
        std::string out = "{";
        bool first = true;
        for (const auto& [k, val] : *std::get<DictPtr>(v.data)) {
            if (!first) out += ",";
            first = false;
            out += json_escape(k) + ":" + to_json(val);
        }
        return out + "}";
    }
    return json_escape(v.to_string());
}

struct JsonParser {
    const std::string& s;
    size_t i = 0;
    int line;

    void skip_ws() {
        while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) i++;
    }

    Value parse_val() {
        skip_ws();
        if (i >= s.size()) throw RuntimeError("JSON naqes", line);
        char c = s[i];
        if (c == '"') return Value(parse_str());
        if (c == '{') return parse_obj();
        if (c == '[') return parse_arr();
        if (c == 't' && s.compare(i, 4, "true") == 0) { i += 4; return Value(true); }
        if (c == 'f' && s.compare(i, 5, "false") == 0) { i += 5; return Value(false); }
        if (c == 'n' && s.compare(i, 4, "null") == 0) { i += 4; return Value(); }
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
            size_t start = i;
            if (s[i] == '-') i++;
            while (i < s.size() && (std::isdigit(static_cast<unsigned char>(s[i])) || s[i] == '.')) i++;
            return Value(std::stod(s.substr(start, i - start)));
        }
        throw RuntimeError("JSON ghir sahih", line);
    }

    std::string parse_str() {
        i++;
        std::string out;
        while (i < s.size() && s[i] != '"') {
            if (s[i] == '\\' && i + 1 < s.size()) {
                i++;
                char e = s[i++];
                if (e == 'n') out += '\n';
                else if (e == 't') out += '\t';
                else out += e;
            } else {
                out += s[i++];
            }
        }
        if (i >= s.size()) throw RuntimeError("JSON string ma msdodach", line);
        i++;
        return out;
    }

    Value parse_arr() {
        i++;
        auto list = std::make_shared<std::vector<Value>>();
        skip_ws();
        if (i < s.size() && s[i] == ']') { i++; return Value(list); }
        while (i < s.size()) {
            list->push_back(parse_val());
            skip_ws();
            if (i < s.size() && s[i] == ',') { i++; continue; }
            if (i < s.size() && s[i] == ']') { i++; break; }
            throw RuntimeError("Khas ',' aw ']' f JSON array", line);
        }
        return Value(list);
    }

    Value parse_obj() {
        i++;
        auto dict = std::make_shared<std::unordered_map<std::string, Value>>();
        skip_ws();
        if (i < s.size() && s[i] == '}') { i++; return Value(dict); }
        while (i < s.size()) {
            skip_ws();
            if (i >= s.size() || s[i] != '"') throw RuntimeError("Khas key string f JSON object", line);
            std::string k = parse_str();
            skip_ws();
            if (i >= s.size() || s[i] != ':') throw RuntimeError("Khas ':' f JSON object", line);
            i++;
            (*dict)[k] = parse_val();
            skip_ws();
            if (i < s.size() && s[i] == ',') { i++; continue; }
            if (i < s.size() && s[i] == '}') { i++; break; }
            throw RuntimeError("Khas ',' aw '}' f JSON object", line);
        }
        return Value(dict);
    }
};


Value do_http_request(const std::string& method, const std::string& url,
                      const std::string& req_body, const std::string& ctype, int line) {
    if (url.rfind("https://", 0) == 0) {
        auto shell_escape = [](const std::string& s) {
            std::string out = "'";
            for (char c : s) {
                if (c == '\'') out += "'\\''";
                else out += c;
            }
            out += "'";
            return out;
        };
        std::string cmd = "curl -sS -w '\n%{http_code}' -X " + method;
        if (!req_body.empty() || method == "POST") {
            cmd += " -H " + shell_escape("Content-Type: " + ctype) + " --data-raw " + shell_escape(req_body);
        }
        cmd += " " + shell_escape(url) + " 2>&1";
        FILE* pipe = popen(cmd.c_str(), "r");
        if (!pipe) throw RuntimeError("Ma qdernach nchaghlo curl l https://", line);
        std::string full;
        std::array<char, 4096> buf{};
        while (fgets(buf.data(), static_cast<int>(buf.size()), pipe) != nullptr) {
            full += buf.data();
        }
        int rc = pclose(pipe);
        int status = (rc == 0) ? 200 : 0;
        std::string body = full;
        auto nl = full.rfind('\n');
        if (nl != std::string::npos) {
            std::string code_str = full.substr(nl + 1);
            if (!code_str.empty() && std::isdigit(static_cast<unsigned char>(code_str[0]))) {
                status = std::atoi(code_str.c_str());
                body = full.substr(0, nl);
            }
        }
        auto out = std::make_shared<std::unordered_map<std::string, Value>>();
        (*out)["status"] = Value(static_cast<double>(status));
        (*out)["body"] = Value(body);
        return Value(out);
    }
    if (url.rfind("http://", 0) != 0) {
        throw RuntimeError("URL khaso ybda b http:// aw https://", line);
    }
    std::string rest = url.substr(7);
    std::string host_port = rest;
    std::string path = "/";
    auto slash = rest.find('/');
    if (slash != std::string::npos) {
        host_port = rest.substr(0, slash);
        path = rest.substr(slash);
    }
    std::string host = host_port;
    std::string port = "80";
    auto colon = host_port.find(':');
    if (colon != std::string::npos) {
        host = host_port.substr(0, colon);
        port = host_port.substr(colon + 1);
    }

    struct addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host.c_str(), port.c_str(), &hints, &res) != 0 || !res) {
        throw RuntimeError("Ma qdernach nlqaw host: " + host, line);
    }
    int fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (fd < 0) {
        freeaddrinfo(res);
        throw RuntimeError("Ma qdernach nhel socket l: " + host, line);
    }
    if (connect(fd, res->ai_addr, res->ai_addrlen) < 0) {
        close(fd);
        freeaddrinfo(res);
        throw RuntimeError("Ma qdernach ntaslo b: " + host_port, line);
    }
    freeaddrinfo(res);

    std::ostringstream req;
    req << method << " " << path << " HTTP/1.1\r\n"
        << "Host: " << host_port << "\r\n"
        << "User-Agent: Lailang/3.0\r\n"
        << "Connection: close\r\n";
    if (!req_body.empty() || method == "POST") {
        req << "Content-Type: " << ctype << "\r\n"
            << "Content-Length: " << req_body.size() << "\r\n";
    }
    req << "\r\n" << req_body;
    std::string rstr = req.str();
    send(fd, rstr.data(), rstr.size(), 0);

    std::string raw;
    char buf[4096];
    ssize_t n;
    while ((n = recv(fd, buf, sizeof(buf), 0)) > 0) {
        raw.append(buf, static_cast<size_t>(n));
    }
    close(fd);

    int status = 0;
    auto sp1 = raw.find(' ');
    if (sp1 != std::string::npos) {
        status = std::atoi(raw.c_str() + sp1 + 1);
    }
    std::string resp_body;
    auto hdr_end = raw.find("\r\n\r\n");
    if (hdr_end != std::string::npos) {
        resp_body = raw.substr(hdr_end + 4);
    }
    auto out = std::make_shared<std::unordered_map<std::string, Value>>();
    (*out)["status"] = Value(static_cast<double>(status));
    (*out)["body"] = Value(resp_body);
    return Value(out);
}

}  // namespace

void register_web_builtins(Environment& globals, Interpreter& /*interp*/) {
    globals.set("qra_milaf", std::make_shared<NativeFunc>(NativeFunc{
        "qra_milaf", 1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_string()) throw RuntimeError("qra_milaf() khasoha smiyat l-milaf", line);
            std::ifstream f(std::get<std::string>(args[0].data), std::ios::binary);
            if (!f) throw RuntimeError("Ma ymknch nqra l-milaf: " + std::get<std::string>(args[0].data), line);
            std::ostringstream ss;
            ss << f.rdbuf();
            return Value(ss.str());
        }
    }));

    globals.set("ktb_milaf", std::make_shared<NativeFunc>(NativeFunc{
        "ktb_milaf", 2,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_string()) throw RuntimeError("ktb_milaf() khasoha smiyat l-milaf", line);
            std::ofstream f(std::get<std::string>(args[0].data), std::ios::binary);
            if (!f) throw RuntimeError("Ma ymknch nktb f l-milaf: " + std::get<std::string>(args[0].data), line);
            f << args[1].to_string();
            return Value(true);
        }
    }));

    globals.set("json_l_nas", std::make_shared<NativeFunc>(NativeFunc{
        "json_l_nas", 1,
        [](Interpreter&, const std::vector<Value>& args, int) -> Value {
            return Value(to_json(args[0]));
        }
    }));

    globals.set("nas_l_json", std::make_shared<NativeFunc>(NativeFunc{
        "nas_l_json", 1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_string()) throw RuntimeError("nas_l_json() khasoha nas JSON", line);
            const auto& s = std::get<std::string>(args[0].data);
            JsonParser p{s, 0, line};
            return p.parse_val();
        }
    }));

    globals.set("qalab", std::make_shared<NativeFunc>(NativeFunc{
        "qalab", 2,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_string() || !args[1].is_dict()) {
                throw RuntimeError("qalab() khasoha (html_str, daftar)", line);
            }
            std::string out = std::get<std::string>(args[0].data);
            for (const auto& [k, v] : *std::get<DictPtr>(args[1].data)) {
                std::string token = "{{ " + k + " }}";
                std::string token_tight = "{{" + k + "}}";
                std::string rep = v.to_string();
                size_t p = 0;
                while ((p = out.find(token, p)) != std::string::npos) { out.replace(p, token.size(), rep); p += rep.size(); }
                p = 0;
                while ((p = out.find(token_tight, p)) != std::string::npos) { out.replace(p, token_tight.size(), rep); p += rep.size(); }
            }
            return Value(out);
        }
    }));

    globals.set("http_server", std::make_shared<NativeFunc>(NativeFunc{
        "http_server", 2,
        [](Interpreter& interp, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_number()) throw RuntimeError("http_server() khaso port raqm", line);
            int port = static_cast<int>(std::get<double>(args[0].data));
            Value handler = args[1];

            std::signal(SIGPIPE, SIG_IGN);
            int server_fd = socket(AF_INET, SOCK_STREAM, 0);
            if (server_fd < 0) throw RuntimeError("Fchel incha2 socket", line);

            int opt = 1;
            setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            addr.sin_addr.s_addr = INADDR_ANY;
            addr.sin_port = htons(static_cast<uint16_t>(port));

            if (bind(server_fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
                close(server_fd);
                throw RuntimeError("Fchel bind 3la port " + std::to_string(port), line);
            }
            if (listen(server_fd, 128) < 0) {
                close(server_fd);
                throw RuntimeError("Fchel listen", line);
            }

            std::cout << "[Lailang 6.0 HTTP] Multi-threaded server khdam 3la http://localhost:" << port << " (Ctrl+C bach thbas)\n";
            std::mutex interp_mtx;

            while (true) {
                int client_fd = accept(server_fd, nullptr, nullptr);
                if (client_fd < 0) continue;

                std::thread([&interp, &interp_mtx, handler, client_fd, line]() {
                    struct timeval tv{5, 0};
                    setsockopt(client_fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

                    std::string raw;
                    char buf[8192];
                    size_t hdr_end = std::string::npos;
                    while (raw.size() < 16 * 1024 * 1024) {
                        ssize_t n = recv(client_fd, buf, sizeof(buf), 0);
                        if (n <= 0) break;
                        raw.append(buf, static_cast<size_t>(n));
                        hdr_end = raw.find("\r\n\r\n");
                        if (hdr_end != std::string::npos) break;
                    }
                    if (hdr_end == std::string::npos) { close(client_fd); return; }

                    std::string headers_part = raw.substr(0, hdr_end);
                    size_t content_length = 0;
                    {
                        std::string low_hdr = headers_part;
                        for (char& ch : low_hdr) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                        auto cl_pos = low_hdr.find("content-length:");
                        if (cl_pos != std::string::npos) {
                            content_length = static_cast<size_t>(std::strtoull(low_hdr.c_str() + cl_pos + 15, nullptr, 10));
                        }
                    }
                    if (content_length > 16 * 1024 * 1024) content_length = 16 * 1024 * 1024;
                    while (raw.size() - (hdr_end + 4) < content_length) {
                        ssize_t n = recv(client_fd, buf, sizeof(buf), 0);
                        if (n <= 0) break;
                        raw.append(buf, static_cast<size_t>(n));
                    }

                    std::istringstream req_stream(headers_part);
                    std::string method = "GET", full_path = "/";
                    req_stream >> method >> full_path;

                    std::string path = full_path;
                    auto query_dict = std::make_shared<std::unordered_map<std::string, Value>>();
                    auto qpos = full_path.find('?');
                    if (qpos != std::string::npos) {
                        path = full_path.substr(0, qpos);
                        std::istringstream qs(full_path.substr(qpos + 1));
                        std::string pair;
                        while (std::getline(qs, pair, '&')) {
                            auto eq = pair.find('=');
                            if (eq != std::string::npos) {
                                (*query_dict)[url_decode(pair.substr(0, eq))] = Value(url_decode(pair.substr(eq + 1)));
                            }
                        }
                    }

                    std::string body = raw.substr(hdr_end + 4);
                    if (content_length > 0 && body.size() > content_length) {
                        body.resize(content_length);
                    }

                    auto req_dict = std::make_shared<std::unordered_map<std::string, Value>>();
                    (*req_dict)["method"] = Value(method);
                    (*req_dict)["path"] = Value(path);
                    (*req_dict)["query"] = Value(query_dict);
                    (*req_dict)["body"] = Value(body);

                    auto form_dict = std::make_shared<std::unordered_map<std::string, Value>>();
                    auto files_dict = std::make_shared<std::unordered_map<std::string, Value>>();

                    auto bpos = headers_part.find("boundary=");
                    if (bpos != std::string::npos) {
                        auto bend = headers_part.find("\r\n", bpos);
                        std::string boundary = "--" + headers_part.substr(bpos + 9, bend == std::string::npos ? std::string::npos : bend - (bpos + 9));
                        if (!boundary.empty() && boundary.back() == ';') boundary.pop_back();
                        size_t pos = 0;
                        while ((pos = body.find(boundary, pos)) != std::string::npos) {
                            pos += boundary.size();
                            if (pos + 2 <= body.size() && body.substr(pos, 2) == "--") break;
                            if (pos + 2 <= body.size() && body.substr(pos, 2) == "\r\n") pos += 2;
                            auto part_hdr_end = body.find("\r\n\r\n", pos);
                            if (part_hdr_end == std::string::npos) break;
                            std::string phdr = body.substr(pos, part_hdr_end - pos);
                            size_t next_b = body.find("\r\n" + boundary, part_hdr_end + 4);
                            if (next_b == std::string::npos) break;
                            std::string pdata = body.substr(part_hdr_end + 4, next_b - (part_hdr_end + 4));

                            auto npos = phdr.find("name=\"");
                            if (npos != std::string::npos) {
                                npos += 6;
                                auto nend = phdr.find('"', npos);
                                std::string fname_field = phdr.substr(npos, nend - npos);
                                auto fpos = phdr.find("filename=\"");
                                if (fpos != std::string::npos) {
                                    fpos += 10;
                                    auto fend = phdr.find('"', fpos);
                                    std::string orig_fn = phdr.substr(fpos, fend - fpos);
                                    auto fobj = std::make_shared<std::unordered_map<std::string, Value>>();
                                    (*fobj)["filename"] = Value(orig_fn);
                                    (*fobj)["data"] = Value(pdata);
                                    (*files_dict)[fname_field] = Value(fobj);
                                } else {
                                    (*form_dict)[fname_field] = Value(pdata);
                                }
                            }
                            pos = next_b + 2;
                        }
                    } else if (!body.empty() && body.find('=') != std::string::npos && body.find('{') != 0) {
                        std::istringstream fs(body);
                        std::string fpair;
                        while (std::getline(fs, fpair, '&')) {
                            auto eq = fpair.find('=');
                            if (eq != std::string::npos) {
                                (*form_dict)[url_decode(fpair.substr(0, eq))] = Value(url_decode(fpair.substr(eq + 1)));
                            }
                        }
                    }
                    (*req_dict)["form"] = Value(form_dict);
                    (*req_dict)["files"] = Value(files_dict);

                    auto cookie_dict = std::make_shared<std::unordered_map<std::string, Value>>();
                    auto cpos = headers_part.find("Cookie: ");
                    if (cpos != std::string::npos) {
                        auto cend = headers_part.find("\r\n", cpos);
                        std::string cline = headers_part.substr(cpos + 8, cend == std::string::npos ? std::string::npos : cend - (cpos + 8));
                        std::istringstream cs(cline);
                        std::string cpair;
                        while (std::getline(cs, cpair, ';')) {
                            auto eq = cpair.find('=');
                            if (eq != std::string::npos) {
                                std::string k = cpair.substr(0, eq);
                                while (!k.empty() && k[0] == ' ') k.erase(k.begin());
                                (*cookie_dict)[k] = Value(cpair.substr(eq + 1));
                            }
                        }
                    }
                    (*req_dict)["cookies"] = Value(cookie_dict);

                    int status = 200;
                    std::string ctype = "text/plain; charset=utf-8";
                    std::string resp_body;

                    try {
                        Value res;
                        {
                            std::lock_guard<std::mutex> lock(interp_mtx);
                            res = interp.invoke_callback(handler, {Value(req_dict)}, line);
                        }
                        if (res.is_dict()) {
                            const auto& mp = *std::get<DictPtr>(res.data);
                            if (mp.count("status") && mp.at("status").is_number()) {
                                status = static_cast<int>(std::get<double>(mp.at("status").data));
                            }
                            if (mp.count("type") && mp.at("type").is_string()) {
                                ctype = std::get<std::string>(mp.at("type").data);
                            }
                            if (mp.count("body")) {
                                resp_body = mp.at("body").to_string();
                            }
                            if (mp.count("cookie") && mp.at("cookie").is_string()) {
                                ctype += "\r\nSet-Cookie: " + std::get<std::string>(mp.at("cookie").data);
                            }
                            if (mp.count("redirect") && mp.at("redirect").is_string()) {
                                status = 302;
                                ctype += "\r\nLocation: " + std::get<std::string>(mp.at("redirect").data);
                            }
                        } else {
                            resp_body = res.to_string();
                        }
                    } catch (const std::exception& e) {
                        status = 500;
                        resp_body = std::string("Khata f Server: ") + e.what();
                    }

                    std::ostringstream http;
                    http << "HTTP/1.1 " << status << " OK\r\n"
                         << "Access-Control-Allow-Origin: *\r\n"
                         << "Content-Type: " << ctype << "\r\n"
                         << "Content-Length: " << resp_body.size() << "\r\n"
                         << "Connection: close\r\n\r\n"
                         << resp_body;
                    std::string out = http.str();
                    send(client_fd, out.data(), out.size(), 0);
                    close(client_fd);
                }).detach();
            }
            close(server_fd);
            return Value();
        }
    }));

    // waqt() -> unix timestamp in seconds
    globals.set("waqt", std::make_shared<NativeFunc>(NativeFunc{
        "waqt", 0,
        [](Interpreter&, const std::vector<Value>&, int) -> Value {
            auto now = std::chrono::system_clock::now();
            double sec = std::chrono::duration<double>(now.time_since_epoch()).count();
            return Value(sec);
        }
    }));

    // tarikh([fmt]) -> formatted local date/time
    globals.set("tarikh", std::make_shared<NativeFunc>(NativeFunc{
        "tarikh", -1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            std::string fmt = "%Y-%m-%d %H:%M:%S";
            if (args.size() == 1) {
                if (!args[0].is_string()) throw RuntimeError("tarikh() argument khaso ykon nas", line);
                fmt = std::get<std::string>(args[0].data);
            } else if (args.size() > 1) {
                throw RuntimeError("tarikh() katakhod 0 aw 1 argument", line);
            }
            std::time_t t = std::time(nullptr);
            std::tm tm_now{};
            localtime_r(&t, &tm_now);
            char buf[128];
            if (std::strftime(buf, sizeof(buf), fmt.c_str(), &tm_now) == 0) {
                return Value(std::string(""));
            }
            return Value(std::string(buf));
        }
    }));

    // n3as(seconds) -> sleep
    globals.set("n3as", std::make_shared<NativeFunc>(NativeFunc{
        "n3as", 1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_number()) throw RuntimeError("n3as(sec) khasha raqm", line);
            double sec = std::get<double>(args[0].data);
            if (sec > 0) {
                std::this_thread::sleep_for(std::chrono::duration<double>(sec));
            }
            return Value();
        }
    }));

    // achwa2i(min, max) -> random integer in [min, max]
    globals.set("achwa2i", std::make_shared<NativeFunc>(NativeFunc{
        "achwa2i", 2,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_number() || !args[1].is_number()) {
                throw RuntimeError("achwa2i(min, max) khasha 2 arqam", line);
            }
            long long lo = static_cast<long long>(std::get<double>(args[0].data));
            long long hi = static_cast<long long>(std::get<double>(args[1].data));
            if (lo > hi) std::swap(lo, hi);
            static thread_local std::mt19937_64 rng(std::random_device{}());
            std::uniform_int_distribution<long long> dist(lo, hi);
            return Value(static_cast<double>(dist(rng)));
        }
    }));

    // http_get(url)
    globals.set("http_get", std::make_shared<NativeFunc>(NativeFunc{
        "http_get", 1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_string()) throw RuntimeError("http_get(url) khasha nas", line);
            return do_http_request("GET", std::get<std::string>(args[0].data), "", "", line);
        }
    }));

    // http_post(url, body[, content_type])
    globals.set("http_post", std::make_shared<NativeFunc>(NativeFunc{
        "http_post", -1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if ((args.size() != 2 && args.size() != 3) || !args[0].is_string() || !args[1].is_string()) {
                throw RuntimeError("http_post(url, body[, content_type]) khasha nosus", line);
            }
            std::string ctype = args.size() == 3 && args[2].is_string()
                                    ? std::get<std::string>(args[2].data)
                                    : "application/json";
            return do_http_request("POST", std::get<std::string>(args[0].data),
                                   std::get<std::string>(args[1].data), ctype, line);
        }
    }));

    globals.set("amri", std::make_shared<NativeFunc>(NativeFunc{
        "amri", 1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_string()) throw RuntimeError("amri(cmd) khasha nas", line);
            std::string cmd = std::get<std::string>(args[0].data) + " 2>&1";
            FILE* pipe = popen(cmd.c_str(), "r");
            if (!pipe) throw RuntimeError("Ma qdernach nchaghlo amr: " + cmd, line);
            std::string out_str;
            std::array<char, 4096> buf{};
            while (fgets(buf.data(), static_cast<int>(buf.size()), pipe) != nullptr) {
                out_str += buf.data();
            }
            int rc = pclose(pipe);
            auto res = std::make_shared<std::unordered_map<std::string, Value>>();
            (*res)["code"] = Value(static_cast<double>(WIFEXITED(rc) ? WEXITSTATUS(rc) : rc));
            (*res)["out"] = Value(out_str);
            return Value(res);
        }
    }));

    globals.set("jib_env", std::make_shared<NativeFunc>(NativeFunc{
        "jib_env", -1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (args.empty() || args.size() > 2 || !args[0].is_string()) {
                throw RuntimeError("jib_env(key[, default]) khasha 1 aw 2 arguments", line);
            }
            const char* val = std::getenv(std::get<std::string>(args[0].data).c_str());
            if (val) return Value(std::string(val));
            if (args.size() == 2) return args[1];
            return Value(std::string(""));
        }
    }));

    globals.set("list_milafat", std::make_shared<NativeFunc>(NativeFunc{
        "list_milafat", 1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_string()) throw RuntimeError("list_milafat(path) khasha nas", line);
            auto lst = std::make_shared<std::vector<Value>>();
            namespace fs = std::filesystem;
            std::error_code ec;
            for (const auto& entry : fs::directory_iterator(std::get<std::string>(args[0].data), ec)) {
                lst->emplace_back(entry.path().filename().string());
            }
            return Value(lst);
        }
    }));

    globals.set("khlaq_dossier", std::make_shared<NativeFunc>(NativeFunc{
        "khlaq_dossier", 1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_string()) throw RuntimeError("khlaq_dossier(path) khasha nas", line);
            std::error_code ec;
            bool ok = std::filesystem::create_directories(std::get<std::string>(args[0].data), ec);
            return Value(ok || std::filesystem::exists(std::get<std::string>(args[0].data)));
        }
    }));

    globals.set("kayn_milaf", std::make_shared<NativeFunc>(NativeFunc{
        "kayn_milaf", 1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_string()) throw RuntimeError("kayn_milaf(path) khasha nas", line);
            std::error_code ec;
            return Value(std::filesystem::exists(std::get<std::string>(args[0].data), ec));
        }
    }));


    // AI Native C++ Math & Tensor Kernels
    globals.set("ai_exp", std::make_shared<NativeFunc>(NativeFunc{
        "ai_exp", 1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_number()) throw RuntimeError("ai_exp(x) khasha raqm", line);
            return Value(std::exp(std::get<double>(args[0].data)));
        }
    }));

    globals.set("ai_log", std::make_shared<NativeFunc>(NativeFunc{
        "ai_log", 1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_number()) throw RuntimeError("ai_log(x) khasha raqm", line);
            double x = std::get<double>(args[0].data);
            return Value(std::log(x > 1e-12 ? x : 1e-12));
        }
    }));

    globals.set("ai_tanh", std::make_shared<NativeFunc>(NativeFunc{
        "ai_tanh", 1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_number()) throw RuntimeError("ai_tanh(x) khasha raqm", line);
            return Value(std::tanh(std::get<double>(args[0].data)));
        }
    }));

    globals.set("ai_sigmoid", std::make_shared<NativeFunc>(NativeFunc{
        "ai_sigmoid", 1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_number()) throw RuntimeError("ai_sigmoid(x) khasha raqm", line);
            double x = std::get<double>(args[0].data);
            if (x >= 0) {
                double z = std::exp(-x);
                return Value(1.0 / (1.0 + z));
            } else {
                double z = std::exp(x);
                return Value(z / (1.0 + z));
            }
        }
    }));

    globals.set("ai_softmax", std::make_shared<NativeFunc>(NativeFunc{
        "ai_softmax", 1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_list()) throw RuntimeError("ai_softmax(lista) khasha lista", line);
            const auto& vec = *std::get<ListPtr>(args[0].data);
            if (vec.empty()) return Value(std::make_shared<std::vector<Value>>());
            double max_v = std::get<double>(vec[0].data);
            for (const auto& v : vec) {
                double d = std::get<double>(v.data);
                if (d > max_v) max_v = d;
            }
            std::vector<double> exps(vec.size());
            double sum = 0.0;
            for (size_t i = 0; i < vec.size(); ++i) {
                exps[i] = std::exp(std::get<double>(vec[i].data) - max_v);
                sum += exps[i];
            }
            auto out = std::make_shared<std::vector<Value>>();
            out->reserve(vec.size());
            for (double e : exps) out->emplace_back(e / sum);
            return Value(out);
        }
    }));

    globals.set("ai_matmul", std::make_shared<NativeFunc>(NativeFunc{
        "ai_matmul", 2,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_list() || !args[1].is_list()) {
                throw RuntimeError("ai_matmul(A, B) khasha 2 matrices", line);
            }
            const auto& A = *std::get<ListPtr>(args[0].data);
            const auto& B = *std::get<ListPtr>(args[1].data);
            if (A.empty() || B.empty()) return Value(std::make_shared<std::vector<Value>>());
            size_t rowsA = A.size();
            size_t colsA = std::get<ListPtr>(A[0].data)->size();
            size_t colsB = std::get<ListPtr>(B[0].data)->size();
            auto C = std::make_shared<std::vector<Value>>();
            C->reserve(rowsA);
            for (size_t i = 0; i < rowsA; ++i) {
                const auto& rowA = *std::get<ListPtr>(A[i].data);
                auto rowC = std::make_shared<std::vector<Value>>(colsB, Value(0.0));
                std::vector<double> acc(colsB, 0.0);
                for (size_t k = 0; k < colsA; ++k) {
                    double aik = std::get<double>(rowA[k].data);
                    const auto& rowB = *std::get<ListPtr>(B[k].data);
                    for (size_t j = 0; j < colsB; ++j) {
                        acc[j] += aik * std::get<double>(rowB[j].data);
                    }
                }
                for (size_t j = 0; j < colsB; ++j) (*rowC)[j] = Value(acc[j]);
                C->emplace_back(rowC);
            }
            return Value(C);
        }
    }));

}

}  // namespace lailang
