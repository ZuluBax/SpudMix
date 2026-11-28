#include "configuration/SettingsStore.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace spudmix {

namespace {
bool validName(const std::string& name) {
    if (name.empty() || name.size() > 64) return false;
    for (char c : name) {
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) return false;
    }
    return true;
}

void makeDirs(const std::string& path) {
    std::string partial;
    std::stringstream ss(path);
    std::string part;
    if (!path.empty() && path[0] == '/') partial = "/";
    while (std::getline(ss, part, '/')) {
        if (part.empty()) continue;
        partial += part + "/";
        if (mkdir(partial.c_str(), 0700) != 0 && errno != EEXIST) {
            throw std::runtime_error("cannot create " + partial + ": " + std::strerror(errno));
        }
    }
}
}  // namespace

SettingsStore::SettingsStore(std::string directory) : dir_(std::move(directory)) {}

std::string SettingsStore::defaultDirectory() {
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg != nullptr && *xdg == '/') {
        return std::string(xdg) + "/spudmix";
    }
    const char* home = std::getenv("HOME");
    if (home == nullptr || *home == '\0') throw std::runtime_error("HOME is not set");
    return std::string(home) + "/.config/spudmix";
}

std::string SettingsStore::pathOf(const std::string& name) const {
    if (!validName(name)) throw std::invalid_argument("bad settings name: " + name);
    return dir_ + "/" + name + ".json";
}

nlohmann::json SettingsStore::load(const std::string& name, const nlohmann::json& fallback) const {
    const std::string path = pathOf(name);
    std::ifstream in(path);
    if (!in) return fallback;
    nlohmann::json value = nlohmann::json::parse(in, nullptr, /*allow_exceptions=*/false);
    if (value.is_discarded()) {
        std::fprintf(stderr, "spudmix: %s is not valid JSON; keeping it as %s.bad and using defaults\n",
                     path.c_str(), path.c_str());
        std::rename(path.c_str(), (path + ".bad").c_str());
        return fallback;
    }
    return value;
}

void SettingsStore::save(const std::string& name, const nlohmann::json& value) const {
    makeDirs(dir_);
    const std::string path = pathOf(name);
    const std::string tmp = path + ".tmp";
    const std::string text = value.dump(2) + "\n";

    const int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) throw std::runtime_error("cannot write " + tmp + ": " + std::strerror(errno));
    std::size_t done = 0;
    while (done < text.size()) {
        const ssize_t n = write(fd, text.data() + done, text.size() - done);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) {
            const std::string why = std::strerror(errno);
            close(fd);
            unlink(tmp.c_str());
            throw std::runtime_error("cannot write " + tmp + ": " + why);
        }
        done += static_cast<std::size_t>(n);
    }
    if (fsync(fd) != 0 || close(fd) != 0) {
        unlink(tmp.c_str());
        throw std::runtime_error("cannot flush " + tmp);
    }
    if (std::rename(tmp.c_str(), path.c_str()) != 0) {
        unlink(tmp.c_str());
        throw std::runtime_error("cannot replace " + path + ": " + std::strerror(errno));
    }
}

}  // namespace spudmix
