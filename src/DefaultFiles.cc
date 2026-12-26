// DefaultFiles.cc - the files a new user gets in ~/.fluxbox.
// Part of fluxbox-wayland. MIT license, see COPYING.
#include "DefaultFiles.hh"
#include "DefaultsData.hh"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace fbwl {

const std::vector<std::string> &defaultFileNames() {
    static const std::vector<std::string> names = {"init", "keys", "menu"};
    return names;
}

std::string defaultFileText(const std::string &name, const std::string &datadir) {
    std::string t;
    if (name == "init")
        t = kDefaultInit;
    else if (name == "keys")
        t = kDefaultKeys;
    else if (name == "menu")
        t = kDefaultMenu;
    const std::string key = "@FBWL_DATADIR@";
    for (size_t p = t.find(key); p != std::string::npos; p = t.find(key, p + datadir.size()))
        t.replace(p, key.size(), datadir);
    return t;
}

namespace {

// mkdir -p
bool makeDirs(const std::string &dir) {
    if (dir.empty())
        return false;
    struct stat st;
    if (stat(dir.c_str(), &st) == 0)
        return S_ISDIR(st.st_mode);
    size_t slash = dir.find_last_of('/');
    if (slash != std::string::npos && slash > 0 && !makeDirs(dir.substr(0, slash)))
        return false;
    return mkdir(dir.c_str(), 0755) == 0 || errno == EEXIST;
}

} // namespace

std::vector<std::string> installDefaultFiles(const std::string &dir, std::string *error, const std::string &datadir) {
    std::vector<std::string> written;
    auto fail = [&](const std::string &what) {
        if (error && error->empty())
            *error = what + ": " + strerror(errno);
    };
    if (!makeDirs(dir)) {
        fail(dir);
        return written;
    }
    for (const std::string &name : defaultFileNames()) {
        std::string path = dir + "/" + name;
        // O_EXCL: not over a file that exists (or a symlink, even dangling)
        int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
        if (fd < 0) {
            if (errno != EEXIST)
                fail(path);
            continue;
        }
        std::string text = defaultFileText(name, datadir);
        const char *p = text.data();
        size_t left = text.size();
        bool ok = true;
        while (left > 0) {
            ssize_t n = write(fd, p, left);
            if (n < 0 && errno == EINTR)
                continue;
            if (n <= 0) {
                ok = false;
                break;
            }
            p += n;
            left -= static_cast<size_t>(n);
        }
        if (close(fd) != 0)
            ok = false;
        if (!ok) {
            fail(path);
            unlink(path.c_str()); // not half a file: written again next time
            continue;
        }
        written.push_back(name);
    }
    return written;
}

} // namespace fbwl
