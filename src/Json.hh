// Json.hh - a small JSON reader, for what programs print as JSON (pactl
// --format=json): the values, arrays and objects of a document.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fbwl {

class Json {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolean = false;
    double number = 0;
    std::string string;
    std::vector<Json> items;                          // an array's
    std::vector<std::pair<std::string, Json>> members; // an object's, in order

    // an object's member; a null value when there is none (or this is no
    // object), so lookups chain: j["volume"]["front-left"]
    const Json &operator[](const std::string &key) const;
    bool isNull() const { return type == Type::Null; }
    // the value, else `def` when it has another type
    std::string str(const std::string &def = {}) const { return type == Type::String ? string : def; }
    double num(double def = 0) const { return type == Type::Number ? number : def; }
    bool flag(bool def = false) const { return type == Type::Bool ? boolean : def; }
};

// The document, nullopt when it is no JSON (or nested deeper than 64).
std::optional<Json> parseJson(std::string_view text);

} // namespace fbwl
