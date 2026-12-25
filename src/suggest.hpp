#pragma once
#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace lailang {

// "Wach qsedti ...?" (did you mean ...?) suggestions for typo'd names,
// used in Darija error messages for undefined variables and modules.

inline std::string suggest_lower(const std::string& s) {
    std::string out = s;
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

inline int suggest_distance(const std::string& a, const std::string& b) {
    const size_t n = a.size(), m = b.size();
    std::vector<int> prev(m + 1), cur(m + 1);
    for (size_t j = 0; j <= m; ++j) prev[j] = static_cast<int>(j);
    for (size_t i = 1; i <= n; ++i) {
        cur[0] = static_cast<int>(i);
        for (size_t j = 1; j <= m; ++j) {
            int cost = (a[i - 1] == b[j - 1]) ? 0 : 1;
            cur[j] = std::min({prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + cost});
        }
        std::swap(prev, cur);
    }
    return prev[m];
}

// Returns a suffix like ", wach qsedti 'tba3'?" for the closest candidate
// names, or "" when nothing is close enough to suggest confidently.
inline std::string suggest_suffix(const std::string& name,
                                  const std::vector<std::string>& candidates) {
    if (name.empty()) return "";
    const std::string lower = suggest_lower(name);
    const int max_dist = name.size() <= 3 ? 1 : (name.size() <= 6 ? 2 : 3);
    int best = max_dist + 1;
    std::vector<std::string> hits;
    for (const auto& cand : candidates) {
        if (cand.empty() || cand == name) continue;
        if (cand.rfind("__", 0) == 0) continue;
        int d = suggest_distance(lower, suggest_lower(cand));
        if (d > max_dist || d >= static_cast<int>(name.size())) continue;
        if (d < best) {
            best = d;
            hits = {cand};
        } else if (d == best &&
                   std::find(hits.begin(), hits.end(), cand) == hits.end()) {
            hits.push_back(cand);
        }
    }
    if (hits.empty()) return "";
    std::sort(hits.begin(), hits.end());
    if (hits.size() > 3) hits.resize(3);
    std::string out = ", wach qsedti ";
    for (size_t i = 0; i < hits.size(); ++i) {
        if (i) out += " wla ";
        out += "'" + hits[i] + "'";
    }
    out += "?";
    return out;
}

}  // namespace lailang
