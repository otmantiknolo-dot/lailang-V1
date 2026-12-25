#pragma once
#include "interpreter.hpp"
#include <string>
namespace lailang {
void register_http_client_stdlib(Environment& globals);

// Shared, shell-free HTTP/HTTPS request used by every http_* builtin
// (stdlib_web.cpp's http_get/http_post and this file's http_request & co).
// Runs curl via fork/execvp with an argv array -- url, method, headers and
// body are never interpolated into a shell command; the body goes over
// stdin. Returns a dict {status, ok, body[, error]}.
// force_body sends --data-binary even for an empty body (POST semantics).
Value lailang_http_curl_request(const std::string& method, const std::string& url,
                                const std::string& body, const DictPtr& headers,
                                int timeout_sec, int line, bool force_body = false);
}
