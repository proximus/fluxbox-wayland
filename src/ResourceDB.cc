// ResourceDB.cc - a small X resource manager (Xrm) compatible database.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "ResourceDB.hh"
#include "StringUtil.hh"

#include <cctype>

namespace fbwl {

std::string ResourceDB::deriveClass(const std::string &name) {
    std::string cls = name;
    bool start = true;
    for (auto &c : cls) {
        if (c == '.' || c == '*') {
            start = true;
            continue;
        }
        if (start)
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        start = false;
    }
    return cls;
}

std::vector<ResourceDB::Comp> ResourceDB::parseSpec(const std::string &spec) {
    std::vector<Comp> comps;
    bool loose = false;
    std::string cur;
    auto flush = [&] {
        if (!cur.empty()) {
            comps.push_back({loose, cur});
            cur.clear();
            loose = false;
        }
    };
    for (char c : spec) {
        if (c == '.') {
            flush();
        } else if (c == '*') {
            flush();
            loose = true;
        } else if (!std::isspace(static_cast<unsigned char>(c))) {
            cur += c;
        }
    }
    flush();
    return comps;
}

void ResourceDB::clear() {
    m_exact.clear();
    m_entries.clear();
    m_wild.clear();
    m_wild_spec.clear();
    m_order = 0;
}

void ResourceDB::set(const std::string &name, const std::string &value) {
    auto it = m_exact.find(name);
    if (it != m_exact.end()) {
        m_entries[it->second].value = value;
        return;
    }
    m_exact[name] = m_entries.size();
    m_entries.push_back({name, parseSpec(name), value, m_order++});
}

void ResourceDB::merge(const std::string &text) {
    // join continuation lines first
    std::string joined;
    joined.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\\' && i + 1 < text.size() && text[i + 1] == '\n') {
            ++i;
            continue;
        }
        joined += text[i];
    }

    size_t pos = 0;
    while (pos < joined.size()) {
        size_t end = joined.find('\n', pos);
        if (end == std::string::npos)
            end = joined.size();
        std::string line = trim(std::string_view(joined).substr(pos, end - pos));
        pos = end + 1;
        if (line.empty() || line[0] == '!' || line[0] == '#')
            continue;
        size_t colon = line.find(':');
        if (colon == std::string::npos)
            continue;
        std::string spec = trim(std::string_view(line).substr(0, colon));
        std::string value = trim(std::string_view(line).substr(colon + 1));
        if (spec.empty())
            continue;
        // strip whitespace inside the specifier
        std::string s;
        for (char c : spec)
            if (!std::isspace(static_cast<unsigned char>(c)))
                s += c;
        if (s.find_first_of("*?") == std::string::npos) {
            set(s, value);
        } else {
            auto it = m_wild_spec.find(s);
            if (it != m_wild_spec.end()) {
                m_entries[it->second].value = value;
                m_entries[it->second].order = m_order++;
            } else {
                m_wild_spec[s] = m_entries.size();
                m_wild.push_back(m_entries.size());
                m_entries.push_back({s, parseSpec(s), value, m_order++});
            }
        }
    }
}

bool ResourceDB::mergeFile(const std::string &path) {
    bool ok = false;
    std::string text = readFile(path, &ok);
    if (!ok)
        return false;
    merge(text);
    return true;
}

// Score per name component: 4 tight name, 3 tight class, 2 loose name,
// 1 loose class/'?', 0 skipped by '*'. Compared lexicographically, which
// approximates the Xrm precedence rules (left components dominate, names
// beat classes, tight bindings beat loose ones).
bool ResourceDB::match(const std::vector<Comp> &pat, size_t pi,
                       const std::vector<std::string> &names,
                       const std::vector<std::string> &classes, size_t ni,
                       std::vector<int> &score, std::vector<int> &best,
                       bool &found) {
    if (pi == pat.size()) {
        if (ni != names.size())
            return false;
        if (!found || score > best) {
            best = score;
            found = true;
        }
        return true;
    }
    const Comp &c = pat[pi];
    bool any = false;
    size_t last = c.loose ? names.size() : ni + 1;
    for (size_t k = ni; k < last && k < names.size(); ++k) {
        int s = -1;
        if (c.str == names[k])
            s = c.loose ? 2 : 4;
        else if (c.str == classes[k])
            s = c.loose ? 1 : 3;
        else if (c.str == "?")
            s = 1;
        if (s >= 0) {
            for (size_t j = ni; j < k; ++j)
                score[j] = 0;
            score[k] = s;
            if (match(pat, pi + 1, names, classes, k + 1, score, best, found))
                any = true;
        }
    }
    return any;
}

std::optional<std::string> ResourceDB::get(const std::string &name,
                                           const std::string &cls_in) const {
    auto it = m_exact.find(name);
    if (it != m_exact.end())
        return m_entries[it->second].value;

    std::string cls = cls_in.empty() ? deriveClass(name) : cls_in;
    std::vector<std::string> names = split(name, '.');
    std::vector<std::string> classes = split(cls, '.');
    if (classes.size() != names.size())
        classes = split(deriveClass(name), '.');

    // exact class match is also possible ("Window.Font: ...")
    if (cls != name) {
        auto ci = m_exact.find(cls);
        if (ci != m_exact.end())
            return m_entries[ci->second].value;
    }

    const Entry *best_entry = nullptr;
    std::vector<int> best_score;
    for (size_t idx : m_wild) {
        const Entry &e = m_entries[idx];
        std::vector<int> score(names.size(), 0), best;
        bool found = false;
        match(e.comps, 0, names, classes, 0, score, best, found);
        if (!found)
            continue;
        if (!best_entry || best > best_score ||
            (best == best_score && e.order > best_entry->order)) {
            best_entry = &e;
            best_score = best;
        }
    }
    // Exact class/name mixes ("window.label.Focus.TextColor") are rare but
    // legal: they only appear as wildcard-free entries matched component wise.
    if (!best_entry) {
        for (const auto &e : m_entries) {
            if (e.spec.find_first_of("*?") != std::string::npos || e.comps.size() != names.size())
                continue;
            bool ok = true;
            for (size_t i = 0; i < names.size() && ok; ++i)
                ok = e.comps[i].str == names[i] || e.comps[i].str == classes[i];
            if (ok)
                return e.value;
        }
        return std::nullopt;
    }
    return best_entry->value;
}

std::vector<std::pair<std::string, std::string>> ResourceDB::exactEntries() const {
    std::vector<std::pair<std::string, std::string>> out;
    for (const auto &e : m_entries)
        if (e.spec.find_first_of("*?") == std::string::npos)
            out.emplace_back(e.spec, e.value);
    return out;
}

} // namespace fbwl
