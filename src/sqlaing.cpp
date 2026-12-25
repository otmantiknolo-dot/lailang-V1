#include "sqlaing.hpp"
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <sstream>
#include <unordered_map>
#include <vector>

namespace lailang {
namespace {

struct SqlaTable {
    long long next_id = 1;
    std::vector<DictPtr> rows;
    std::unordered_map<std::string, std::unordered_map<std::string, std::vector<size_t>>> indexes;
    void rebuild_indexes() {
        for (auto& [field, bmap] : indexes) {
            bmap.clear();
            for (size_t idx = 0; idx < rows.size(); ++idx) {
                auto it = rows[idx]->find(field);
                if (it != rows[idx]->end()) bmap[it->second.to_string()].push_back(idx);
            }
        }
    }
};

struct SqlaDatabase {
    std::string path;
    std::unordered_map<std::string, SqlaTable> tables;
    std::mutex mtx;
    bool in_tx = false;
    std::unordered_map<std::string, SqlaTable> tx_snapshot;
};

std::unordered_map<std::string, std::shared_ptr<SqlaDatabase>> g_dbs;
std::mutex g_dbs_mtx;

std::string esc_str(const std::string& s) {
    std::string out = "\"";
    for (char c : s) {
        if (c == '"') out += "\\\""; else if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n"; else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t"; else out += c;
    }
    return out + "\"";
}

std::string val_to_json(const Value& v) {
    if (v.is_none()) return "null";
    if (v.is_bool()) return std::get<bool>(v.data) ? "true" : "false";
    if (v.is_number()) return v.to_string();
    if (v.is_string()) return esc_str(std::get<std::string>(v.data));
    if (v.is_list()) {
        std::string out = "["; const auto& vec = *std::get<ListPtr>(v.data);
        for (size_t i = 0; i < vec.size(); ++i) { if (i > 0) out += ","; out += val_to_json(vec[i]); }
        return out + "]";
    }
    if (v.is_dict()) {
        std::string out = "{"; bool first = true;
        for (const auto& [k, val] : *std::get<DictPtr>(v.data)) {
            if (!first) out += ","; first = false; out += esc_str(k) + ":" + val_to_json(val);
        }
        return out + "}";
    }
    return esc_str(v.to_string());
}

struct MiniJson {
    const std::string& s; size_t i = 0;
    void ws() { while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) i++; }
    std::string str() {
        i++; std::string out;
        while (i < s.size() && s[i] != '"') {
            if (s[i] == '\\' && i + 1 < s.size()) {
                i++; char e = s[i++];
                if (e == 'n') out += '\n'; else if (e == 'r') out += '\r'; else if (e == 't') out += '\t'; else out += e;
            } else out += s[i++];
        }
        if (i < s.size()) i++; return out;
    }
    Value parse() {
        ws(); if (i >= s.size()) return Value(); char c = s[i];
        if (c == '"') return Value(str());
        if (c == 't') { i += 4; return Value(true); }
        if (c == 'f') { i += 5; return Value(false); }
        if (c == 'n') { i += 4; return Value(); }
        if (c == '[') {
            i++; auto vec = std::make_shared<std::vector<Value>>(); ws();
            if (i < s.size() && s[i] == ']') { i++; return Value(vec); }
            while (i < s.size()) { vec->push_back(parse()); ws(); if (i < s.size() && s[i] == ',') { i++; continue; } if (i < s.size() && s[i] == ']') { i++; break; } break; }
            return Value(vec);
        }
        if (c == '{') {
            i++; auto d = std::make_shared<std::unordered_map<std::string, Value>>(); ws();
            if (i < s.size() && s[i] == '}') { i++; return Value(d); }
            while (i < s.size()) {
                ws(); if (i >= s.size() || s[i] != '"') break;
                std::string k = str(); ws(); if (i < s.size() && s[i] == ':') i++;
                (*d)[k] = parse(); ws(); if (i < s.size() && s[i] == ',') { i++; continue; } if (i < s.size() && s[i] == '}') { i++; break; } break;
            }
            return Value(d);
        }
        size_t st = i; if (s[i] == '-') i++;
        while (i < s.size() && (std::isdigit(static_cast<unsigned char>(s[i])) || s[i] == '.')) i++;
        if (i == st) return Value();
        try { return Value(std::stod(s.substr(st, i - st))); } catch (...) { return Value(s); }
    }
};

void save_db_locked(const SqlaDatabase& db) {
    if (db.in_tx) return;
    std::string tmp = db.path + ".tmp";
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!out) return;
    out << "{\n"; size_t ti = 0;
    for (const auto& [tn, tbl] : db.tables) {
        out << "  " << esc_str(tn) << ": {\"next_id\":" << tbl.next_id << ",\"rows\":[";
        for (size_t ri = 0; ri < tbl.rows.size(); ++ri) { if (ri > 0) out << ","; out << val_to_json(Value(tbl.rows[ri])); }
        out << "]}"; if (++ti < db.tables.size()) out << ","; out << "\n";
    }
    out << "}\n"; out.close();
    std::error_code ec; std::filesystem::rename(tmp, db.path, ec);
}

void load_db_locked(SqlaDatabase& db) {
    if (!std::filesystem::exists(db.path)) return;
    std::ifstream in(db.path, std::ios::binary); if (!in) return;
    std::ostringstream ss; ss << in.rdbuf(); std::string content = ss.str(); if (content.empty()) return;
    MiniJson parser{content, 0}; Value root = parser.parse(); if (!root.is_dict()) return;
    for (const auto& [tn, tv] : *std::get<DictPtr>(root.data)) {
        if (!tv.is_dict()) continue; SqlaTable tbl; const auto& td = *std::get<DictPtr>(tv.data);
        auto nid = td.find("next_id"); if (nid != td.end() && nid->second.is_number()) tbl.next_id = static_cast<long long>(std::get<double>(nid->second.data));
        auto rit = td.find("rows"); if (rit != td.end() && rit->second.is_list()) for (const auto& r : *std::get<ListPtr>(rit->second.data)) if (r.is_dict()) tbl.rows.push_back(std::get<DictPtr>(r.data));
        db.tables[tn] = std::move(tbl);
    }
}

std::shared_ptr<SqlaDatabase> get_db(const Value& v, int line) {
    if (!v.is_string()) throw RuntimeError("Sqlaing DB handle khaso ykon nas", line);
    std::lock_guard<std::mutex> lk(g_dbs_mtx);
    auto it = g_dbs.find(std::get<std::string>(v.data));
    if (it == g_dbs.end()) throw RuntimeError("Sqlaing DB ma mftouhach", line);
    return it->second;
}

std::string trim_str(const std::string& s) {
    size_t a = 0; while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) a++;
    size_t b = s.size(); while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) b--;
    return s.substr(a, b - a);
}
std::string upper_str(std::string s) { for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c))); return s; }

bool match_where_clause(const DictPtr& row, const std::string& where_raw) {
    if (where_raw.empty()) return true;
    std::vector<std::string> conds; std::string uw = upper_str(where_raw); size_t pos = 0;
    while (true) {
        size_t found = uw.find(" AND ", pos);
        if (found == std::string::npos) { conds.push_back(trim_str(where_raw.substr(pos))); break; }
        conds.push_back(trim_str(where_raw.substr(pos, found - pos))); pos = found + 5;
    }
    for (const auto& cond : conds) {
        std::string op; size_t op_pos = std::string::npos;
        for (const std::string cand : {">=", "<=", "!=", "=", ">", "<"}) { op_pos = cond.find(cand); if (op_pos != std::string::npos) { op = cand; break; } }
        if (op.empty()) continue;
        std::string col = trim_str(cond.substr(0, op_pos)), rhs = trim_str(cond.substr(op_pos + op.size()));
        if (rhs.size() >= 2 && ((rhs.front()=='\'' && rhs.back()=='\'') || (rhs.front()=='"' && rhs.back()=='"'))) rhs = rhs.substr(1, rhs.size() - 2);
        auto rit = row->find(col); if (rit == row->end()) return false;
        const Value& val = rit->second;
        if (val.is_number()) {
            double lv = std::get<double>(val.data), rv = 0.0; try { rv = std::stod(rhs); } catch (...) { return false; }
            if (op=="=" && lv!=rv) return false; if (op=="!=" && lv==rv) return false;
            if (op==">" && !(lv>rv)) return false; if (op=="<" && !(lv<rv)) return false;
            if (op==">=" && !(lv>=rv)) return false; if (op=="<=" && !(lv<=rv)) return false;
        } else {
            std::string lv = val.to_string();
            if (op=="=" && lv!=rhs) return false; if (op=="!=" && lv==rhs) return false;
        }
    }
    return true;
}
}  // namespace

void register_sqlaing_builtins(Environment& globals) {
    globals.set("sqlaing_ftah", std::make_shared<NativeFunc>(NativeFunc{"sqlaing_ftah", 1, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        if (!a[0].is_string()) throw RuntimeError("sqlaing_ftah(path) khasha nas", l);
        std::string path = std::get<std::string>(a[0].data);
        std::lock_guard<std::mutex> lk(g_dbs_mtx);
        if (g_dbs.count(path)) return Value(path);
        auto db = std::make_shared<SqlaDatabase>(); db->path = path; load_db_locked(*db); g_dbs[path] = db; return Value(path);
    }}));
    globals.set("sqlaing_table", std::make_shared<NativeFunc>(NativeFunc{"sqlaing_table", 2, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        auto db = get_db(a[0], l); std::lock_guard<std::mutex> lk(db->mtx);
        const auto& tn = std::get<std::string>(a[1].data);
        if (!db->tables.count(tn)) { db->tables[tn] = SqlaTable{}; save_db_locked(*db); } return Value(true);
    }}));
    globals.set("sqlaing_index", std::make_shared<NativeFunc>(NativeFunc{"sqlaing_index", 3, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        auto db = get_db(a[0], l); std::lock_guard<std::mutex> lk(db->mtx);
        auto& tbl = db->tables[std::get<std::string>(a[1].data)]; tbl.indexes[std::get<std::string>(a[2].data)] = {}; tbl.rebuild_indexes(); return Value(true);
    }}));
    globals.set("sqlaing_begin", std::make_shared<NativeFunc>(NativeFunc{"sqlaing_begin", 1, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        auto db = get_db(a[0], l); std::lock_guard<std::mutex> lk(db->mtx);
        if (!db->in_tx) {
            db->tx_snapshot.clear();
            for (const auto& [tn, tbl] : db->tables) {
                SqlaTable cp; cp.next_id = tbl.next_id; cp.indexes = tbl.indexes;
                for (const auto& r : tbl.rows) cp.rows.push_back(std::make_shared<std::unordered_map<std::string, Value>>(*r));
                db->tx_snapshot[tn] = std::move(cp);
            }
            db->in_tx = true;
        }
        return Value(true);
    }}));
    globals.set("sqlaing_commit", std::make_shared<NativeFunc>(NativeFunc{"sqlaing_commit", 1, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        auto db = get_db(a[0], l); std::lock_guard<std::mutex> lk(db->mtx);
        db->in_tx = false; db->tx_snapshot.clear(); save_db_locked(*db); return Value(true);
    }}));
    globals.set("sqlaing_rollback", std::make_shared<NativeFunc>(NativeFunc{"sqlaing_rollback", 1, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        auto db = get_db(a[0], l); std::lock_guard<std::mutex> lk(db->mtx);
        if (db->in_tx) { db->tables = std::move(db->tx_snapshot); db->tx_snapshot.clear(); db->in_tx = false; }
        return Value(true);
    }}));
    globals.set("sqlaing_zid", std::make_shared<NativeFunc>(NativeFunc{"sqlaing_zid", 3, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        auto db = get_db(a[0], l); std::lock_guard<std::mutex> lk(db->mtx);
        auto& tbl = db->tables[std::get<std::string>(a[1].data)];
        auto row = std::make_shared<std::unordered_map<std::string, Value>>(*std::get<DictPtr>(a[2].data));
        long long id = tbl.next_id++; (*row)["id"] = Value(static_cast<double>(id));
        size_t nidx = tbl.rows.size(); tbl.rows.push_back(row);
        for (auto& [f, bm] : tbl.indexes) { auto it = row->find(f); if (it != row->end()) bm[it->second.to_string()].push_back(nidx); }
        save_db_locked(*db); return Value(static_cast<double>(id));
    }}));
    globals.set("sqlaing_jib", std::make_shared<NativeFunc>(NativeFunc{"sqlaing_jib", 3, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        auto db = get_db(a[0], l); std::lock_guard<std::mutex> lk(db->mtx);
        const auto& filter = *std::get<DictPtr>(a[2].data); auto res = std::make_shared<std::vector<Value>>();
        auto it = db->tables.find(std::get<std::string>(a[1].data)); if (it == db->tables.end()) return Value(res);
        for (const auto& row : it->second.rows) {
            bool m = true;
            for (const auto& [fk, fv] : filter) { auto rit = row->find(fk); if (rit == row->end() || rit->second.to_string() != fv.to_string()) { m = false; break; } }
            if (m) res->emplace_back(row);
        }
        return Value(res);
    }}));
    globals.set("sqlaing_baddel", std::make_shared<NativeFunc>(NativeFunc{"sqlaing_baddel", 4, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        auto db = get_db(a[0], l); std::lock_guard<std::mutex> lk(db->mtx);
        auto it = db->tables.find(std::get<std::string>(a[1].data)); if (it == db->tables.end()) return Value(false);
        double tid = std::get<double>(a[2].data);
        for (auto& row : it->second.rows) {
            auto id_it = row->find("id");
            if (id_it != row->end() && id_it->second.is_number() && std::get<double>(id_it->second.data) == tid) {
                for (const auto& [k, v] : *std::get<DictPtr>(a[3].data)) if (k != "id") (*row)[k] = v;
                it->second.rebuild_indexes(); save_db_locked(*db); return Value(true);
            }
        }
        return Value(false);
    }}));
    globals.set("sqlaing_msah", std::make_shared<NativeFunc>(NativeFunc{"sqlaing_msah", 3, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        auto db = get_db(a[0], l); std::lock_guard<std::mutex> lk(db->mtx);
        auto it = db->tables.find(std::get<std::string>(a[1].data)); if (it == db->tables.end()) return Value(false);
        double tid = std::get<double>(a[2].data); auto& rows = it->second.rows;
        for (size_t i = 0; i < rows.size(); ++i) {
            auto id_it = rows[i]->find("id");
            if (id_it != rows[i]->end() && id_it->second.is_number() && std::get<double>(id_it->second.data) == tid) {
                rows.erase(rows.begin() + static_cast<long>(i)); it->second.rebuild_indexes(); save_db_locked(*db); return Value(true);
            }
        }
        return Value(false);
    }}));
    globals.set("sqlaing_sql", std::make_shared<NativeFunc>(NativeFunc{"sqlaing_sql", 2, [](Interpreter&, const std::vector<Value>& a, int l) -> Value {
        auto db = get_db(a[0], l); std::string q = trim_str(std::get<std::string>(a[1].data)), uq = upper_str(q);
        size_t fp = uq.find(" FROM "); if (uq.find("SELECT ") != 0 || fp == std::string::npos) throw RuntimeError("sqlaing_sql syntax", l);
        std::string cols = trim_str(q.substr(7, fp - 7));
        size_t wp = uq.find(" WHERE ", fp), op = uq.find(" ORDER BY ", fp), lp = uq.find(" LIMIT ", fp);
        std::string tn = trim_str(q.substr(fp + 6, std::min({wp, op, lp, q.size()}) - (fp + 6)));
        std::string ws = (wp != std::string::npos) ? trim_str(q.substr(wp + 7, std::min({op, lp, q.size()}) - (wp + 7))) : "";
        std::string ocol; bool desc = false;
        if (op != std::string::npos) {
            std::string os = trim_str(q.substr(op + 10, std::min(lp, q.size()) - (op + 10))), uo = upper_str(os);
            if (uo.size() > 5 && uo.substr(uo.size() - 5) == " DESC") { desc = true; ocol = trim_str(os.substr(0, os.size() - 5)); }
            else if (uo.size() > 4 && uo.substr(uo.size() - 4) == " ASC") ocol = trim_str(os.substr(0, os.size() - 4));
            else ocol = os;
        }
        long long lim = (lp != std::string::npos) ? std::stoll(trim_str(q.substr(lp + 7))) : -1;
        std::lock_guard<std::mutex> lk(db->mtx); auto out = std::make_shared<std::vector<Value>>();
        auto it = db->tables.find(tn); if (it == db->tables.end()) return Value(out);
        std::vector<DictPtr> matched;
        for (const auto& r : it->second.rows) if (match_where_clause(r, ws)) matched.push_back(r);
        std::string uc = upper_str(cols);
        if (uc == "COUNT(*)") return Value(static_cast<double>(matched.size()));
        if (uc.rfind("SUM(", 0) == 0 && cols.back() == ')') {
            std::string c = trim_str(cols.substr(4, cols.size() - 5)); double s = 0;
            for (const auto& r : matched) { auto ri = r->find(c); if (ri != r->end() && ri->second.is_number()) s += std::get<double>(ri->second.data); }
            return Value(s);
        }
        if (uc.rfind("AVG(", 0) == 0 && cols.back() == ')') {
            std::string c = trim_str(cols.substr(4, cols.size() - 5)); double s = 0; size_t cnt = 0;
            for (const auto& r : matched) { auto ri = r->find(c); if (ri != r->end() && ri->second.is_number()) { s += std::get<double>(ri->second.data); cnt++; } }
            return Value(cnt > 0 ? s / cnt : 0.0);
        }
        if (!ocol.empty()) std::sort(matched.begin(), matched.end(), [&](const DictPtr& x, const DictPtr& y) {
            auto ix = x->find(ocol), iy = y->find(ocol); if (ix == x->end() || iy == y->end()) return false;
            if (ix->second.is_number() && iy->second.is_number()) return desc ? (std::get<double>(ix->second.data) > std::get<double>(iy->second.data)) : (std::get<double>(ix->second.data) < std::get<double>(iy->second.data));
            return desc ? (ix->second.to_string() > iy->second.to_string()) : (ix->second.to_string() < iy->second.to_string());
        });
        if (lim >= 0 && static_cast<size_t>(lim) < matched.size()) matched.resize(static_cast<size_t>(lim));
        if (cols == "*") { for (const auto& r : matched) out->emplace_back(r); }
        else {
            std::vector<std::string> sc; std::stringstream css(cols); std::string item;
            while (std::getline(css, item, ',')) sc.push_back(trim_str(item));
            for (const auto& r : matched) {
                auto p = std::make_shared<std::unordered_map<std::string, Value>>();
                for (const auto& c : sc) { auto ri = r->find(c); if (ri != r->end()) (*p)[c] = ri->second; }
                out->emplace_back(p);
            }
        }
        return Value(out);
    }}));
}
}  // namespace lailang
