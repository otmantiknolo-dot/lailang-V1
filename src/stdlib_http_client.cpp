#include "stdlib_http_client.hpp"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <map>
#include <csignal>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

#if defined(__unix__) || defined(__APPLE__)
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace lailang {

namespace {

std::mutex g_env_mu;
std::map<std::string, std::string> g_dotenv;

std::string trim(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) ++start;
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) --end;
    return s.substr(start, end - start);
}

std::string strip_quotes(const std::string& s) {
    if (s.size() >= 2) {
        if ((s.front() == '"' && s.back() == '"') || (s.front() == '\'' && s.back() == '\'')) {
            return s.substr(1, s.size() - 2);
        }
    }
    return s;
}

std::string url_encode_impl(const std::string& s) {
    std::ostringstream out;
    out << std::hex << std::uppercase;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out << c;
        } else {
            out << '%' << std::setw(2) << std::setfill('0') << static_cast<int>(c);
        }
    }
    return out.str();
}

Value make_http_response(int status, const std::string& body, const std::string& error = "") {
    auto dict = std::make_shared<DictPtr::element_type>();
    (*dict)["status"] = Value(static_cast<double>(status));
    (*dict)["ok"] = Value(status >= 200 && status < 300);
    (*dict)["body"] = Value(body);
    if (!error.empty()) {
        (*dict)["error"] = Value(error);
    }
    return Value(dict);
}

}  // namespace

#if defined(__unix__) || defined(__APPLE__)
// Safe execvp("curl", ...) with zero shell injection; passes body via stdin.
Value lailang_http_curl_request(const std::string& method,
                        const std::string& url,
                        const std::string& body,
                        const DictPtr& headers,
                        int timeout_sec,
                        int line,
                        bool force_body) {
    if (url.rfind("http://", 0) != 0 && url.rfind("https://", 0) != 0) {
        throw RuntimeError("http: URL khasso ybda b http:// wla https://", line);
    }

    int in_pipe[2] = {-1, -1};
    int out_pipe[2] = {-1, -1};
    int err_pipe[2] = {-1, -1};
    if (pipe(in_pipe) != 0 || pipe(out_pipe) != 0 || pipe(err_pipe) != 0) {
        if (in_pipe[0] >= 0) { close(in_pipe[0]); close(in_pipe[1]); }
        if (out_pipe[0] >= 0) { close(out_pipe[0]); close(out_pipe[1]); }
        if (err_pipe[0] >= 0) { close(err_pipe[0]); close(err_pipe[1]); }
        throw RuntimeError("http: fchel f create pipe", line);
    }

    std::vector<std::string> args;
    args.push_back("curl");
    args.push_back("-sS");
    args.push_back("-L");
    args.push_back("--max-time");
    args.push_back(std::to_string(timeout_sec > 0 ? timeout_sec : 30));
    args.push_back("-X");
    args.push_back(method);

    if (headers) {
        for (const auto& kv : *headers) {
            std::string hval = kv.second.to_string();
            // Reject CR/LF in header names/values to prevent header injection
            if (kv.first.find_first_of("\r\n") != std::string::npos ||
                hval.find_first_of("\r\n") != std::string::npos) {
                throw RuntimeError("http: header mamno3 ykono fih \\r wla \\n", line);
            }
            args.push_back("-H");
            args.push_back(kv.first + ": " + hval);
        }
    }

    if (!body.empty() || force_body) {
        args.push_back("--data-binary");
        args.push_back("@-");
    }

    static const std::string kMarker = "\n__LAILANG_HTTP_STATUS__:";
    args.push_back("-w");
    args.push_back(kMarker + "%{http_code}");
    args.push_back("--");  // url can never be read as a curl option
    args.push_back(url);

    pid_t pid = fork();
    if (pid < 0) {
        close(in_pipe[0]); close(in_pipe[1]);
        close(out_pipe[0]); close(out_pipe[1]);
        close(err_pipe[0]); close(err_pipe[1]);
        throw RuntimeError("http: fchel fork()", line);
    }

    if (pid == 0) {
        dup2(in_pipe[0], STDIN_FILENO);
        dup2(out_pipe[1], STDOUT_FILENO);
        dup2(err_pipe[1], STDERR_FILENO);
        close(in_pipe[0]); close(in_pipe[1]);
        close(out_pipe[0]); close(out_pipe[1]);
        close(err_pipe[0]); close(err_pipe[1]);

        std::vector<char*> cargs;
        cargs.reserve(args.size() + 1);
        for (auto& a : args) cargs.push_back(a.data());
        cargs.push_back(nullptr);
        execvp("curl", cargs.data());
        _exit(127);
    }

    close(in_pipe[0]);
    close(out_pipe[1]);
    close(err_pipe[1]);

    // Interleave stdin/stdout/stderr with poll(): writing a large body
    // before reading would deadlock once a pipe buffer fills.
    std::signal(SIGPIPE, SIG_IGN);
    std::string out_buf, err_buf;
    size_t written = 0;
    int in_fd = in_pipe[1], out_fd = out_pipe[0], err_fd = err_pipe[0];
    if (body.empty() && !force_body) { close(in_fd); in_fd = -1; }
    for (int fd : {in_fd, out_fd, err_fd})
        if (fd >= 0) fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
    char tmp[4096];
    while (in_fd >= 0 || out_fd >= 0 || err_fd >= 0) {
        struct pollfd pfds[3] = {{in_fd, POLLOUT, 0}, {out_fd, POLLIN, 0}, {err_fd, POLLIN, 0}};
        if (poll(pfds, 3, -1) < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (in_fd >= 0 && pfds[0].revents) {
            if (written < body.size()) {
                ssize_t n = write(in_fd, body.data() + written, body.size() - written);
                if (n > 0) written += static_cast<size_t>(n);
                else if (n < 0 && errno != EAGAIN && errno != EINTR) { close(in_fd); in_fd = -1; }
            }
            if (in_fd >= 0 && written >= body.size()) { close(in_fd); in_fd = -1; }
        }
        for (int k = 1; k <= 2; ++k) {
            int& fd = (k == 1 ? out_fd : err_fd);
            if (fd < 0 || !pfds[k].revents) continue;
            ssize_t n = read(fd, tmp, sizeof(tmp));
            if (n > 0) (k == 1 ? out_buf : err_buf).append(tmp, static_cast<size_t>(n));
            else if (n == 0 || (errno != EAGAIN && errno != EINTR)) { close(fd); fd = -1; }
        }
    }
    if (in_fd >= 0) close(in_fd);
    if (out_fd >= 0) close(out_fd);
    if (err_fd >= 0) close(err_fd);

    int wstatus = 0;
    waitpid(pid, &wstatus, 0);
    int exit_code = WIFEXITED(wstatus) ? WEXITSTATUS(wstatus) : -1;

    if (exit_code == 127) {
        return make_http_response(0, "", "curl ma kaynch f l-system");
    }

    int http_status = 0;
    std::string resp_body = out_buf;
    size_t pos = out_buf.rfind(kMarker);
    if (pos != std::string::npos) {
        std::string code_str = out_buf.substr(pos + kMarker.size());
        try { http_status = std::stoi(trim(code_str)); } catch (...) { http_status = 0; }
        resp_body = out_buf.substr(0, pos);
    }

    if (exit_code != 0 && http_status == 0) {
        return make_http_response(0, resp_body, trim(err_buf));
    }
    return make_http_response(http_status, resp_body, trim(err_buf));
}
#else
Value lailang_http_curl_request(const std::string&, const std::string&, const std::string&,
                        const DictPtr&, int, int line, bool) {
    throw RuntimeError("http client ma md3omch f had l-platform", line);
}
#endif

void register_http_client_stdlib(Environment& globals) {
    // url_encode(nas) -> encoded string
    globals.set("url_encode", std::make_shared<NativeFunc>(NativeFunc{
        "url_encode", 1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_string()) throw RuntimeError("url_encode(nas) khasha nas", line);
            return Value(url_encode_impl(std::get<std::string>(args[0].data)));
        }
    }));

    // env_t3mer(path=".env") -> count of loaded keys
    globals.set("env_t3mer", std::make_shared<NativeFunc>(NativeFunc{
        "env_t3mer", -1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            std::string path = ".env";
            if (!args.empty()) {
                if (!args[0].is_string()) throw RuntimeError("env_t3mer(path) khasha nas", line);
                path = std::get<std::string>(args[0].data);
            }
            std::ifstream f(path);
            if (!f.is_open()) return Value(0.0);
            std::string raw;
            int loaded = 0;
            std::lock_guard<std::mutex> lk(g_env_mu);
            while (std::getline(f, raw)) {
                std::string ln = trim(raw);
                if (ln.empty() || ln[0] == '#') continue;
                if (ln.rfind("export ", 0) == 0) ln = trim(ln.substr(7));
                size_t eq = ln.find('=');
                if (eq == std::string::npos || eq == 0) continue;
                std::string k = trim(ln.substr(0, eq));
                std::string v = strip_quotes(trim(ln.substr(eq + 1)));
                g_dotenv[k] = v;
#if defined(__unix__) || defined(__APPLE__)
                setenv(k.c_str(), v.c_str(), 1);
#endif
                ++loaded;
            }
            return Value(static_cast<double>(loaded));
        }
    }));

    // env_jib(key, default="") -> string
    globals.set("env_jib", std::make_shared<NativeFunc>(NativeFunc{
        "env_jib", -1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (args.empty() || args.size() > 2 || !args[0].is_string()) {
                throw RuntimeError("env_jib(key, default) khasha 1-2 arguments", line);
            }
            const auto& k = std::get<std::string>(args[0].data);
            std::string def = (args.size() == 2) ? args[1].to_string() : "";
            {
                std::lock_guard<std::mutex> lk(g_env_mu);
                auto it = g_dotenv.find(k);
                if (it != g_dotenv.end()) return Value(it->second);
            }
            if (const char* v = std::getenv(k.c_str())) return Value(std::string(v));
            return Value(def);
        }
    }));

    // env_dir(key, value) -> true
    globals.set("env_dir", std::make_shared<NativeFunc>(NativeFunc{
        "env_dir", 2,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (!args[0].is_string()) throw RuntimeError("env_dir(key, val) khasha nas l key", line);
            const auto& k = std::get<std::string>(args[0].data);
            std::string v = args[1].to_string();
            std::lock_guard<std::mutex> lk(g_env_mu);
            g_dotenv[k] = v;
#if defined(__unix__) || defined(__APPLE__)
            setenv(k.c_str(), v.c_str(), 1);
#endif
            return Value(true);
        }
    }));

    // http_request(method, url, body="", headers={}, timeout=30)
    globals.set("http_request", std::make_shared<NativeFunc>(NativeFunc{
        "http_request", -1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (args.size() < 2 || args.size() > 5 || !args[0].is_string() || !args[1].is_string()) {
                throw RuntimeError("http_request(method, url, body, headers, timeout)", line);
            }
            std::string method = std::get<std::string>(args[0].data);
            std::transform(method.begin(), method.end(), method.begin(),
                           [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
            std::string url = std::get<std::string>(args[1].data);
            std::string body = (args.size() >= 3 && !args[2].is_none()) ? args[2].to_string() : "";
            DictPtr headers = nullptr;
            if (args.size() >= 4 && !args[3].is_none()) {
                if (!args[3].is_dict()) throw RuntimeError("http_request: headers khasha qamous {}", line);
                headers = std::get<DictPtr>(args[3].data);
            }
            int timeout = 30;
            if (args.size() >= 5 && args[4].is_number()) {
                timeout = static_cast<int>(std::get<double>(args[4].data));
            }
            return lailang_http_curl_request(method, url, body, headers, timeout, line);
        }
    }));

    // http_get(url, headers={})
    globals.set("http_get", std::make_shared<NativeFunc>(NativeFunc{
        "http_get", -1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (args.empty() || args.size() > 2 || !args[0].is_string()) {
                throw RuntimeError("http_get(url, headers={})", line);
            }
            DictPtr headers = nullptr;
            if (args.size() == 2 && !args[1].is_none()) {
                if (!args[1].is_dict()) throw RuntimeError("http_get: headers khasha qamous {}", line);
                headers = std::get<DictPtr>(args[1].data);
            }
            return lailang_http_curl_request("GET", std::get<std::string>(args[0].data), "", headers, 30, line);
        }
    }));

    // http_post(url, body, headers={})
    globals.set("http_post", std::make_shared<NativeFunc>(NativeFunc{
        "http_post", -1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (args.size() < 2 || args.size() > 3 || !args[0].is_string()) {
                throw RuntimeError("http_post(url, body, headers={})", line);
            }
            DictPtr headers = nullptr;
            if (args.size() == 3 && !args[2].is_none()) {
                if (!args[2].is_dict()) throw RuntimeError("http_post: headers khasha qamous {}", line);
                headers = std::get<DictPtr>(args[2].data);
            }
            return lailang_http_curl_request("POST", std::get<std::string>(args[0].data), args[1].to_string(), headers, 30, line);
        }
    }));

    // http_put(url, body, headers={})
    globals.set("http_put", std::make_shared<NativeFunc>(NativeFunc{
        "http_put", -1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (args.size() < 2 || args.size() > 3 || !args[0].is_string()) {
                throw RuntimeError("http_put(url, body, headers={})", line);
            }
            DictPtr headers = nullptr;
            if (args.size() == 3 && !args[2].is_none()) {
                if (!args[2].is_dict()) throw RuntimeError("http_put: headers khasha qamous {}", line);
                headers = std::get<DictPtr>(args[2].data);
            }
            return lailang_http_curl_request("PUT", std::get<std::string>(args[0].data), args[1].to_string(), headers, 30, line);
        }
    }));

    // http_delete(url, headers={})
    globals.set("http_delete", std::make_shared<NativeFunc>(NativeFunc{
        "http_delete", -1,
        [](Interpreter&, const std::vector<Value>& args, int line) -> Value {
            if (args.empty() || args.size() > 2 || !args[0].is_string()) {
                throw RuntimeError("http_delete(url, headers={})", line);
            }
            DictPtr headers = nullptr;
            if (args.size() == 2 && !args[1].is_none()) {
                if (!args[1].is_dict()) throw RuntimeError("http_delete: headers khasha qamous {}", line);
                headers = std::get<DictPtr>(args[1].data);
            }
            return lailang_http_curl_request("DELETE", std::get<std::string>(args[0].data), "", headers, 30, line);
        }
    }));
}

}  // namespace lailang