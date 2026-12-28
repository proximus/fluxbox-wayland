// Programs.cc - finding programs in PATH.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "Programs.hh"

#include "StringUtil.hh"

#include <unistd.h>

namespace fbwl {

std::string findProgram(const std::string &name, const char *path) {
    if (name.empty())
        return {};
    if (name.find('/') != std::string::npos)
        return access(name.c_str(), X_OK) == 0 ? name : std::string();
    for (const std::string &dir : split(path ? path : "", ':')) {
        std::string p = dir + "/" + name;
        if (access(p.c_str(), X_OK) == 0)
            return p;
    }
    return {};
}

std::string firstProgram(const std::vector<std::string> &names, const char *path) {
    for (const std::string &n : names)
        if (!findProgram(n, path).empty())
            return n;
    return {};
}

} // namespace fbwl
