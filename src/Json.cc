// Json.cc - a small JSON reader.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Json.hh"

#include <charconv>
#include <system_error>

namespace fbwl {

const Json &Json::operator[](const std::string &key) const {
    static const Json none;
    if (type == Type::Object)
        for (const auto &m : members)
            if (m.first == key)
                return m.second;
    return none;
}

namespace {

struct Reader {
    std::string_view t;
    size_t i = 0;

    void space() {
        while (i < t.size() && (t[i] == ' ' || t[i] == '\t' || t[i] == '\n' || t[i] == '\r'))
            ++i;
    }
    bool literal(std::string_view w) {
        if (t.substr(i, w.size()) != w)
            return false;
        i += w.size();
        return true;
    }
    static void utf8(std::string &out, unsigned cp) {
        if (cp < 0x80) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }
    bool hex4(unsigned &v) {
        if (i + 4 > t.size())
            return false;
        v = 0;
        for (int k = 0; k < 4; ++k) {
            char c = t[i++];
            v <<= 4;
            if (c >= '0' && c <= '9')
                v |= c - '0';
            else if (c >= 'a' && c <= 'f')
                v |= c - 'a' + 10;
            else if (c >= 'A' && c <= 'F')
                v |= c - 'A' + 10;
            else
                return false;
        }
        return true;
    }
    bool str(std::string &out) {
        if (i >= t.size() || t[i] != '"')
            return false;
        ++i;
        while (i < t.size()) {
            char c = t[i++];
            if (c == '"')
                return true;
            if (c != '\\') {
                out += c;
                continue;
            }
            if (i >= t.size())
                return false;
            char e = t[i++];
            switch (e) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                unsigned cp;
                if (!hex4(cp))
                    return false;
                // a surrogate pair: one character
                if (cp >= 0xD800 && cp < 0xDC00 && literal("\\u")) {
                    unsigned lo;
                    if (!hex4(lo) || lo < 0xDC00 || lo >= 0xE000)
                        return false;
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                }
                utf8(out, cp);
                break;
            }
            default: return false;
            }
        }
        return false;
    }
    bool value(Json &v, int depth) {
        if (depth > 64)
            return false;
        space();
        if (i >= t.size())
            return false;
        char c = t[i];
        if (c == '{') {
            ++i;
            v.type = Json::Type::Object;
            space();
            if (i < t.size() && t[i] == '}') {
                ++i;
                return true;
            }
            for (;;) {
                space();
                std::string key;
                if (!str(key))
                    return false;
                space();
                if (i >= t.size() || t[i++] != ':')
                    return false;
                Json m;
                if (!value(m, depth + 1))
                    return false;
                v.members.emplace_back(std::move(key), std::move(m));
                space();
                if (i < t.size() && t[i] == ',') {
                    ++i;
                    continue;
                }
                return i < t.size() && t[i++] == '}';
            }
        }
        if (c == '[') {
            ++i;
            v.type = Json::Type::Array;
            space();
            if (i < t.size() && t[i] == ']') {
                ++i;
                return true;
            }
            for (;;) {
                Json it;
                if (!value(it, depth + 1))
                    return false;
                v.items.push_back(std::move(it));
                space();
                if (i < t.size() && t[i] == ',') {
                    ++i;
                    continue;
                }
                return i < t.size() && t[i++] == ']';
            }
        }
        if (c == '"') {
            v.type = Json::Type::String;
            return str(v.string);
        }
        if (literal("true")) {
            v.type = Json::Type::Bool;
            v.boolean = true;
            return true;
        }
        if (literal("false")) {
            v.type = Json::Type::Bool;
            return true;
        }
        if (literal("null"))
            return true;
        if (c == '-' || (c >= '0' && c <= '9')) {
            size_t start = i;
            while (i < t.size() && (t[i] == '-' || t[i] == '+' || t[i] == '.' || t[i] == 'e' || t[i] == 'E' ||
                                    (t[i] >= '0' && t[i] <= '9')))
                ++i;
            // not strtod: the locale's decimal sign (a comma in Swedish)
            const char *b = t.data() + start, *e = t.data() + i;
            auto r = std::from_chars(b, e, v.number);
            v.type = Json::Type::Number;
            return r.ec == std::errc() && r.ptr == e;
        }
        return false;
    }
};

} // namespace

std::optional<Json> parseJson(std::string_view text) {
    Reader r{text};
    Json v;
    if (!r.value(v, 0))
        return std::nullopt;
    r.space();
    if (r.i != text.size())
        return std::nullopt;
    return v;
}

} // namespace fbwl
