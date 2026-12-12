// DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
#include "ini.h"
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>

namespace da {

static bool sameText(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
    return true;
}

static std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

bool IniFile::load(const std::string& path) {
    sections_.clear();
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::string line;
    Section* cur = nullptr;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string t = trim(line);
        if (t.empty() || t[0] == ';') continue;
        if (t[0] == '[') {
            const size_t e = t.find(']');
            const std::string name = trim(t.substr(1, e == std::string::npos ? std::string::npos : e - 1));
            cur = find(name);
            if (!cur) { sections_.push_back({name, {}}); cur = &sections_.back(); }
            continue;
        }
        const size_t eq = t.find('=');
        if (!cur || eq == std::string::npos) continue;
        set(cur->name, trim(t.substr(0, eq)), trim(t.substr(eq + 1)));
        cur = find(cur->name);
    }
    return true;
}

bool IniFile::save(const std::string& path) const {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    for (const Section& s : sections_) {
        f << '[' << s.name << "]\r\n";
        for (const Entry& e : s.entries) f << e.key << '=' << e.value << "\r\n";
        f << "\r\n";
    }
    return bool(f);
}

IniFile::Section* IniFile::find(const std::string& name) {
    for (Section& s : sections_) if (sameText(s.name, name)) return &s;
    return nullptr;
}
const IniFile::Section* IniFile::find(const std::string& name) const {
    for (const Section& s : sections_) if (sameText(s.name, name)) return &s;
    return nullptr;
}

std::string IniFile::get(const std::string& section, const std::string& key, const std::string& def) const {
    if (const Section* s = find(section))
        for (const Entry& e : s->entries) if (sameText(e.key, key)) return e.value;
    return def;
}

int IniFile::getInt(const std::string& section, const std::string& key, int def) const {
    const std::string v = get(section, key, "");
    if (v.empty()) return def;
    return std::atoi(v.c_str());
}

void IniFile::set(const std::string& section, const std::string& key, const std::string& value) {
    Section* s = find(section);
    if (!s) { sections_.push_back({section, {}}); s = &sections_.back(); }
    for (Entry& e : s->entries) if (sameText(e.key, key)) { e.value = value; return; }
    s->entries.push_back({key, value});
}

void IniFile::setInt(const std::string& section, const std::string& key, int value) {
    set(section, key, std::to_string(value));
}

// 1020:0000 (goals, "Wyoming") and 1020:0380 (zones, "Hawaii"): full keys of ten
// ("<seed>,<k>,10,..."), then one key for the rest ("<seed>,<k>,<rest>,...").
std::vector<std::pair<std::string, std::string>> encodeIniList(const std::string& name, const std::vector<int>& list,
                                                               int32_t seed, int rand15) {
    std::vector<std::pair<std::string, std::string>> out;
    const int key = rand15 % 0xFF + 1;
    const int n = int(list.size());
    if (n <= 0) return out;
    const int full = n / 10, rest = n % 10;
    char buf[64];
    auto head = [&](int count) {
        std::string v;
        std::snprintf(buf, sizeof buf, "%ld,", long(seed)); v += buf;
        std::snprintf(buf, sizeof buf, "%d,", key); v += buf;
        std::snprintf(buf, sizeof buf, "%d,", count); v += buf;
        return v;
    };
    auto item = [&](int i, bool last) {
        std::snprintf(buf, sizeof buf, last ? "%d" : "%d,", int(int16_t(list[i] + key)));
        return std::string(buf);
    };
    for (int k = 0; k < full; ++k) {
        std::string v = head(10);
        for (int i = 0; i < 10; ++i) v += item(k * 10 + i, i == 9);
        out.push_back({name + std::to_string(k), v});
    }
    if (rest > 0) {
        std::string v = head(rest);
        for (int i = 0; i < rest; ++i) v += item(full * 10 + i, i == rest - 1);
        out.push_back({name + std::to_string(full), v});
    }
    return out;
}

// 1018:e79e / 1018:eb1e: <name>0, <name>1, ... with "0" as the default; a value
// starting with '0' ends the list. Fields: seed (skipped), k, count, items + k.
std::vector<int> decodeIniList(const IniFile& ini, const std::string& name) {
    std::vector<int> out;
    for (int k = 0; k < 1000; ++k) {
        const std::string v = ini.get("GameData", name + std::to_string(k), "0");
        if (v.empty() || v[0] == '0') break;
        std::vector<std::string> f;
        size_t p = 0;
        for (;;) {
            const size_t c = v.find(',', p);
            f.push_back(v.substr(p, c == std::string::npos ? std::string::npos : c - p));
            if (c == std::string::npos) break;
            p = c + 1;
        }
        if (f.size() < 3) continue;
        const int key = std::atoi(f[1].c_str());
        const int count = std::atoi(f[2].c_str());
        for (int i = 0; i < count && 3 + size_t(i) < f.size(); ++i)
            out.push_back(int(int16_t(std::atoi(f[3 + i].c_str()) - key)));
    }
    return out;
}

void trimGoalList(std::vector<int>& goals) {
    if (goals.size() > 10) goals.erase(goals.begin());
    if (goals.empty()) goals.push_back(0x86);
}

} // namespace da
