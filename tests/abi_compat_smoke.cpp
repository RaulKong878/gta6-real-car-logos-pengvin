#include "pengvin_mod.h"

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <filesystem>
#include <string>
#include <unistd.h>

namespace {
void mock_log(uintptr_t, pengvin_log_level_t, pengvin_utf8_t) {}
size_t mock_to_host_path(uintptr_t, pengvin_utf8_t path, uint8_t *out, size_t cap) {
    if (!path.data || path.len == 0 || path.len >= cap) return 0;
    std::memcpy(out, path.data, path.len);
    out[path.len] = 0;
    return path.len;
}
}

int main(int argc, char **argv) {
    if (argc != 3) {
        std::fprintf(stderr, "usage: %s <module.so> <host-minor: 4|6|8>\n", argv[0]);
        return 2;
    }

    const unsigned minor = static_cast<unsigned>(std::strtoul(argv[2], nullptr, 10));
    size_t host_size = 0;
    switch (minor) {
    case 4:
        host_size = offsetof(pengvin_host_api_t, register_command);
        break;
    case 6:
        host_size = offsetof(pengvin_host_api_t, phone);
        break;
    case 8:
        host_size = sizeof(pengvin_host_api_t);
        break;
    default:
        std::fprintf(stderr, "unsupported ABI minor: %u\n", minor);
        return 2;
    }

    const char *home = std::getenv("HOME");
    if (!home || !*home) {
        std::fprintf(stderr, "HOME is required for the scratch test directory\n");
        return 2;
    }
    const std::filesystem::path root = std::filesystem::path(home) / ".hermes/cache/scratch" /
        ("real-car-logos-abi-" + std::to_string(minor) + "-" + std::to_string(::getpid()));
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root / "carswap");
    const std::string data_dir = root.string();
    const std::string mod_dir = root.string();

    void *library = ::dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!library) {
        std::fprintf(stderr, "dlopen failed: %s\n", ::dlerror());
        std::filesystem::remove_all(root);
        return 1;
    }
    auto entry = reinterpret_cast<pengvin_mod_entry_fn>(::dlsym(library, PENGVIN_MOD_ENTRY_SYMBOL));
    if (!entry) {
        std::fprintf(stderr, "missing %s: %s\n", PENGVIN_MOD_ENTRY_SYMBOL, ::dlerror());
        ::dlclose(library);
        std::filesystem::remove_all(root);
        return 1;
    }

    pengvin_host_api_t host{};
    host.abi_version = PENGVIN_MOD_ABI_VERSION;
    host.size = static_cast<uint32_t>(host_size);
    host.log = mock_log;
    host.data_dir = pengvin_utf8_t{reinterpret_cast<const uint8_t *>(data_dir.data()), data_dir.size()};
    host.mod_dir = pengvin_utf8_t{reinterpret_cast<const uint8_t *>(mod_dir.data()), mod_dir.size()};
    if (minor >= 6) {
        host.title_dir = pengvin_utf8_t{reinterpret_cast<const uint8_t *>(data_dir.data()), data_dir.size()};
        host.session.to_host_path = mock_to_host_path;
    }

    pengvin_mod_callbacks_t callbacks{};
    callbacks.size = sizeof(callbacks);
    const bool loaded = entry(&host, &callbacks);

    ::dlclose(library);
    std::filesystem::remove_all(root);
    if (!loaded) {
        std::fprintf(stderr, "mod entry rejected ABI 1.%u host-size=%zu\n", minor, host_size);
        return 1;
    }
    std::printf("ABI 1.%u smoke test passed (host-size=%zu)\n", minor, host_size);
    return 0;
}
