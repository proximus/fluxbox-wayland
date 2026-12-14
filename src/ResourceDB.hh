// ResourceDB.hh - a small X resource manager (Xrm) compatible database.
//
// Fluxbox's init file, style files and style overlays are all X resource
// files: "name: value" lines where the name can contain the '*' (loose) and
// '?' (single component) wildcards. This is a self contained reimplementation
// so that nothing needs libX11.
//
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace fbwl {

class ResourceDB {
public:
    // Parses `text` and merges its entries (later entries override earlier
    // ones with the identical specifier).
    void merge(const std::string &text);
    bool mergeFile(const std::string &path);
    void clear();

    // Looks up a fully qualified resource. `cls` is the class string with
    // the same number of components; if empty it is derived by upper-casing
    // the first letter of every component of `name`.
    std::optional<std::string> get(const std::string &name,
                                   const std::string &cls = {}) const;

    // Sets an exact (non wildcard) entry.
    void set(const std::string &name, const std::string &value);

    // All exact entries, in insertion order (used to write the file back).
    std::vector<std::pair<std::string, std::string>> exactEntries() const;

    static std::string deriveClass(const std::string &name);

private:
    struct Comp {
        bool loose;      // binding before this component was '*'
        std::string str; // component text, "?" for any
    };
    struct Entry {
        std::string spec;
        std::vector<Comp> comps;
        std::string value;
        size_t order;
    };

    static std::vector<Comp> parseSpec(const std::string &spec);
    static bool match(const std::vector<Comp> &pat, size_t pi,
                      const std::vector<std::string> &names,
                      const std::vector<std::string> &classes, size_t ni,
                      std::vector<int> &score, std::vector<int> &best,
                      bool &found);

    std::unordered_map<std::string, size_t> m_exact; // spec -> index in m_entries
    std::vector<Entry> m_entries;
    std::vector<size_t> m_wild;                      // indices of wildcard entries
    std::unordered_map<std::string, size_t> m_wild_spec;
    size_t m_order = 0;
};

} // namespace fbwl
