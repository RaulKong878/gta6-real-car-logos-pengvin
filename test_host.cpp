#include "pengvin_mod.h"

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace {

struct VfsOverride {
    uint64_t handle;
    std::string suffix;
    uint64_t offset;
    std::vector<uint8_t> data;
};

struct MockHost {
    std::vector<uint8_t> title_img;
    int stage_patch_calls = 0;
    uintptr_t staged_addr = 0;
    uint8_t staged_new[3]{};

    pengvin_file_watcher_t watcher{};
    uintptr_t watcher_user = 0;
    bool watcher_registered = false;
    bool watcher_unregistered = false;

    uint64_t next_vfs_handle = 1;
    std::vector<VfsOverride> vfs_overrides;
    size_t vfs_unregistered = 0;
    int error_logs = 0;
    int warn_logs = 0;
};

MockHost g_mock;

void mock_log(uintptr_t, pengvin_log_level_t level, pengvin_utf8_t msg) {
    if (level == PENGVIN_LOG_ERROR) g_mock.error_logs++;
    if (level == PENGVIN_LOG_WARN) g_mock.warn_logs++;
    const char *lvl = level == PENGVIN_LOG_ERROR ? "ERR" : (level == PENGVIN_LOG_WARN ? "WARN" : "INFO");
    std::printf("[%s] %.*s\n", lvl, static_cast<int>(msg.len), reinterpret_cast<const char *>(msg.data));
}

uintptr_t mock_find_pattern(uintptr_t start, size_t len, pengvin_utf8_t pattern) {
    std::string pat_str(reinterpret_cast<const char *>(pattern.data), pattern.len);
    std::istringstream iss(pat_str);
    std::vector<uint8_t> bytes;
    std::string tok;
    while (iss >> tok) {
        bytes.push_back(static_cast<uint8_t>(std::stoul(tok, nullptr, 16)));
    }
    if (bytes.empty() || len < bytes.size()) return 0;
    const uint8_t *p = reinterpret_cast<const uint8_t *>(start);
    for (size_t i = 0; i <= len - bytes.size(); ++i) {
        if (std::memcmp(p + i, bytes.data(), bytes.size()) == 0) {
            return start + i;
        }
    }
    return 0;
}

bool mock_stage_patch(uintptr_t, uintptr_t addr, const uint8_t *expected, const uint8_t *new_bytes, size_t len) {
    g_mock.stage_patch_calls++;
    g_mock.staged_addr = addr;
    const uint8_t *cur = reinterpret_cast<const uint8_t *>(addr);
    if (std::memcmp(cur, expected, len) != 0) return false;
    if (len == 3) std::memcpy(g_mock.staged_new, new_bytes, 3);
    return true;
}

uint64_t mock_watch_files(uintptr_t, const pengvin_file_watcher_t *w, uintptr_t user) {
    if (!w || w->size < sizeof(pengvin_file_watcher_t)) return 0;
    g_mock.watcher = *w;
    g_mock.watcher_user = user;
    g_mock.watcher_registered = true;
    return 1;
}

bool mock_unwatch_files(uintptr_t, uint64_t handle) {
    if (handle != 1) return false;
    g_mock.watcher_unregistered = true;
    return true;
}

uint64_t mock_register_vfs_override(uintptr_t, pengvin_utf8_t suffix, uint64_t file_offset, const uint8_t *data, size_t len) {
    uint64_t h = g_mock.next_vfs_handle++;
    g_mock.vfs_overrides.push_back(VfsOverride{
        h,
        std::string(reinterpret_cast<const char *>(suffix.data), suffix.len),
        file_offset,
        std::vector<uint8_t>(data, data + len)
    });
    return h;
}

bool mock_unregister_vfs_override(uintptr_t, uint64_t handle) {
    for (auto &ov : g_mock.vfs_overrides) {
        if (ov.handle == handle) {
            g_mock.vfs_unregistered++;
            return true;
        }
    }
    return false;
}

} // namespace

int main(int argc, char **argv) {
    const bool zero_only = (argc > 1 && std::string(argv[1]) == "zero");
    if (zero_only) {
        // 16 MiB fake title image with signature check at +0x8eb600
        g_mock.title_img.assign(16u * 1024u * 1024u, 0xCC);
        const size_t sig_off = 0x8eb600;
        const uint8_t sig_bytes[9] = {0x8A, 0x42, 0x08, 0xA8, 0x01, 0x0F, 0x94, 0xC2, 0xE9};
        std::memcpy(g_mock.title_img.data() + sig_off, sig_bytes, sizeof(sig_bytes));

        const char *so_path = "/home/raulkong878/.local/share/PengVIn/mods/real-car-logos/real-car-logos.so";
        void *lib = dlopen(so_path, RTLD_NOW | RTLD_LOCAL);
        if (!lib) {
            std::fprintf(stderr, "dlopen failed: %s\n", dlerror());
            return 1;
        }
        auto entry = reinterpret_cast<pengvin_mod_entry_fn>(dlsym(lib, PENGVIN_MOD_ENTRY_SYMBOL));
        assert(entry != nullptr);

        const std::string mod_dir = "/home/raulkong878/.local/share/PengVIn/mods/real-car-logos";
        pengvin_host_api_t host{};
        host.size = sizeof(pengvin_host_api_t);
        host.abi_version = PENGVIN_MOD_ABI_VERSION;
        host.title_base = reinterpret_cast<uintptr_t>(g_mock.title_img.data());
        host.title_image_size = static_cast<uint32_t>(g_mock.title_img.size());
        host.title_timestamp = 0;
        host.log = mock_log;
        host.memory.find_pattern = mock_find_pattern;
        host.hooks.stage_patch = mock_stage_patch;
        host.world.watch_files = mock_watch_files;
        host.world.unwatch_files = mock_unwatch_files;
        host.world.register_vfs_override = mock_register_vfs_override;
        host.world.unregister_vfs_override = mock_unregister_vfs_override;
        host.mod_dir = pengvin_utf8_t{reinterpret_cast<const uint8_t *>(mod_dir.data()), mod_dir.size()};

        pengvin_mod_callbacks_t cbs{};
        cbs.size = sizeof(pengvin_mod_callbacks_t);

        bool ok = entry(&host, &cbs);
        // The signature patch is refused (not staged); the rest of the mod may still load.
        assert(g_mock.stage_patch_calls == 0);
        assert(!g_mock.watcher_registered);
        dlclose(lib);
        std::printf("ZERO-TIMESTAMP TEST PASSED (signature patch refused, not staged; ok=%d)\n", ok ? 1 : 0);
        return 0;
    }

    // 16 MiB fake title image with signature check at +0x8eb600
    g_mock.title_img.assign(16u * 1024u * 1024u, 0xCC);
    const size_t sig_off = 0x8eb600;
    const uint8_t sig_bytes[9] = {0x8A, 0x42, 0x08, 0xA8, 0x01, 0x0F, 0x94, 0xC2, 0xE9};
    std::memcpy(g_mock.title_img.data() + sig_off, sig_bytes, sizeof(sig_bytes));

    const char *so_path = "/home/raulkong878/.local/share/PengVIn/mods/real-car-logos/real-car-logos.so";
    void *lib = dlopen(so_path, RTLD_NOW | RTLD_LOCAL);
    if (!lib) {
        std::fprintf(stderr, "dlopen failed: %s\n", dlerror());
        return 1;
    }

    auto entry = reinterpret_cast<pengvin_mod_entry_fn>(dlsym(lib, PENGVIN_MOD_ENTRY_SYMBOL));
    assert(entry != nullptr);

    const std::string mod_dir = "/home/raulkong878/.local/share/PengVIn/mods/real-car-logos";
    pengvin_host_api_t host{};
    host.size = sizeof(pengvin_host_api_t);
    host.abi_version = PENGVIN_MOD_ABI_VERSION;
    host.title_base = reinterpret_cast<uintptr_t>(g_mock.title_img.data());
    host.title_image_size = static_cast<uint32_t>(g_mock.title_img.size());
    host.title_timestamp = 0x6af783d4u; // GTA VI build 1.0.2.1 expected by the signature patch
    pengvin_mod_callbacks_t cbs{};
    cbs.size = sizeof(pengvin_mod_callbacks_t);

    // Re-run the entry point for the zero-timestamp guard below.
    {
        g_mock.stage_patch_calls = 0;
        g_mock.staged_addr = 0;
        g_mock.vfs_overrides.clear();
        g_mock.watcher_registered = false;
        g_mock.watcher_unregistered = false;
        host.title_timestamp = 0;
        bool ok0 = entry(&host, &cbs);
        assert(!ok0); // disabled with no signature patch when the timestamp is unavailable
        assert(g_mock.stage_patch_calls == 0);
        assert(!g_mock.watcher_registered);
        host.title_timestamp = 0x6af783d4u;
    }
    host.log = mock_log;
    host.memory.find_pattern = mock_find_pattern;
    host.hooks.stage_patch = mock_stage_patch;
    host.world.watch_files = mock_watch_files;
    host.world.unwatch_files = mock_unwatch_files;
    host.world.register_vfs_override = mock_register_vfs_override;
    host.world.unregister_vfs_override = mock_unregister_vfs_override;
    host.mod_dir = pengvin_utf8_t{reinterpret_cast<const uint8_t *>(mod_dir.data()), mod_dir.size()};
    const std::string data_dir = "/home/raulkong878/.local/share/PengVIn/mods/.pengvin/data/real-car-logos";
    host.data_dir = pengvin_utf8_t{reinterpret_cast<const uint8_t *>(data_dir.data()), data_dir.size()};

    bool ok = entry(&host, &cbs);
    assert(ok);
    assert(g_mock.stage_patch_calls == 1);
    assert(g_mock.staged_addr == host.title_base + sig_off + 5);
    assert(g_mock.staged_new[0] == 0x30 && g_mock.staged_new[1] == 0xD2 && g_mock.staged_new[2] == 0x90);
    assert(g_mock.watcher_registered);
    assert(cbs.shutdown != nullptr);

    struct ArchiveTest {
        const char *win_path;
        const char *linux_path;
    };
    const ArchiveTest archives[] = {
        {"Z:\\Games\\GTAVI\\levels.rpf", "/home/raulkong878/Games/GTAVI/levels.rpf"},
        {"Z:\\Games\\GTAVI\\packs.rpf", "/home/raulkong878/Games/GTAVI/packs.rpf"},
        {"Z:\\Games\\GTAVI\\data.rpf", "/home/raulkong878/Games/GTAVI/data.rpf"},
        {"Z:\\Games\\GTAVI\\data\\ttdb\\vehicles\\ttdb_vehicles.ttpf", "/home/raulkong878/Games/GTAVI/data/ttdb/vehicles/ttdb_vehicles.ttpf"},
        {"Z:\\Games\\GTAVI\\data\\ttdb\\vehicles\\ttdb_vehicles_loose_0_1.ttpf", "/home/raulkong878/Games/GTAVI/data/ttdb/vehicles/ttdb_vehicles_loose_0_1.ttpf"},
        {"Z:\\Games\\GTAVI\\data\\ttdb\\vehicles\\ttdb_vehicles_loose_1_1.ttpf", "/home/raulkong878/Games/GTAVI/data/ttdb/vehicles/ttdb_vehicles_loose_1_1.ttpf"},
    };

    for (const auto &a : archives) {
        struct stat st {};
        assert(::stat(a.linux_path, &st) == 0);
        uint64_t tok = g_mock.watcher.on_open(
            g_mock.watcher_user,
            reinterpret_cast<const uint8_t *>(a.win_path),
            std::strlen(a.win_path),
            static_cast<uint64_t>(st.st_size));
        assert(tok != 0);
    }

    // Test ReadFile patching on the first VFS override from data.rpf (e.g. TOC)
    assert(!g_mock.vfs_overrides.empty());
    const VfsOverride &sample = g_mock.vfs_overrides.front();
    std::vector<uint8_t> buf(std::min<size_t>(sample.data.size(), 4096), 0xAA);
    pengvin_read_info_t rinfo{};
    rinfo.size = sizeof(pengvin_read_info_t);
    rinfo.path_kind = PENGVIN_PATH_READFILE;
    rinfo.compression = PENGVIN_COMPRESSION_NONE;
    rinfo.offset = sample.offset;
    rinfo.source_size = buf.size();
    rinfo.destination_size = buf.size();

    // Token 3 is data.rpf? Let's just call on_open for data.rpf to get its exact token
    struct stat st_data {};
    assert(::stat("/home/raulkong878/Games/GTAVI/data.rpf", &st_data) == 0);
    uint64_t data_tok = g_mock.watcher.on_open(
        g_mock.watcher_user,
        reinterpret_cast<const uint8_t *>("data.rpf"),
        8,
        static_cast<uint64_t>(st_data.st_size));
    assert(data_tok != 0);

    // Find a VFS override for data.rpf
    const VfsOverride *data_ov = nullptr;
    for (const auto &ov : g_mock.vfs_overrides) {
        if (ov.suffix == "data.rpf") {
            data_ov = &ov;
            break;
        }
    }
    assert(data_ov != nullptr);
    rinfo.offset = data_ov->offset;
    std::vector<uint8_t> dbuf(std::min<size_t>(data_ov->data.size(), 4096), 0x55);
    rinfo.source_size = dbuf.size();
    rinfo.destination_size = dbuf.size();

    pengvin_read_plan_t plan = g_mock.watcher.before_read(g_mock.watcher_user, data_tok, &rinfo);
    assert(plan.kind == PENGVIN_PLAN_AS_USUAL);
    int64_t served = g_mock.watcher.after_read(g_mock.watcher_user, data_tok, &rinfo, dbuf.data(), dbuf.size(), dbuf.size(), plan.cookie);
    assert(served == static_cast<int64_t>(dbuf.size()));
    assert(std::memcmp(dbuf.data(), data_ov->data.data(), dbuf.size()) == 0);

    cbs.shutdown(cbs.user);
    assert(g_mock.watcher_unregistered);
    assert(g_mock.vfs_unregistered == g_mock.vfs_overrides.size());
    assert(g_mock.error_logs == 0);
    assert(g_mock.warn_logs == 0);

    dlclose(lib);
    std::printf("ALL MOCK-HOST TESTS PASSED (vfs_overrides=%zu, errors=%d, warns=%d)\n",
                g_mock.vfs_overrides.size(), g_mock.error_logs, g_mock.warn_logs);
    return 0;
}
