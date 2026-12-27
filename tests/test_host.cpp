#include "pengvin_mod.h"

#include <algorithm>
#include <cassert>
#include <cstddef>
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

struct MockState {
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

    std::vector<std::string> logs;
    std::vector<std::string> toasts;
    std::vector<std::string> to_host_inputs;
    int error_logs = 0;
    int warn_logs = 0;
};

MockState g_mock;

void reset_mock() {
    g_mock.stage_patch_calls = 0;
    g_mock.staged_addr = 0;
    std::memset(g_mock.staged_new, 0, sizeof(g_mock.staged_new));
    g_mock.watcher = {};
    g_mock.watcher_user = 0;
    g_mock.watcher_registered = false;
    g_mock.watcher_unregistered = false;
    g_mock.next_vfs_handle = 1;
    g_mock.vfs_overrides.clear();
    g_mock.vfs_unregistered = 0;
    g_mock.logs.clear();
    g_mock.toasts.clear();
    g_mock.to_host_inputs.clear();
    g_mock.error_logs = 0;
    g_mock.warn_logs = 0;
}

void mock_log(uintptr_t, pengvin_log_level_t level, pengvin_utf8_t msg) {
    if (level == PENGVIN_LOG_ERROR) g_mock.error_logs++;
    if (level == PENGVIN_LOG_WARN) g_mock.warn_logs++;
    g_mock.logs.emplace_back(reinterpret_cast<const char *>(msg.data), msg.len);
}

void mock_toast(uintptr_t, pengvin_utf8_t msg, uint32_t) {
    g_mock.toasts.emplace_back(reinterpret_cast<const char *>(msg.data), msg.len);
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
    if (!w || w->size < PENGVIN_FILE_WATCHER_SIZE_V1) return 0;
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

size_t mock_to_host_path(uintptr_t, pengvin_utf8_t title_path, uint8_t *out, size_t cap) {
    std::string in(reinterpret_cast<const char *>(title_path.data), title_path.len);
    g_mock.to_host_inputs.push_back(in);
    std::string mapped;
    if (in == "\\\\?\\G:\\levels.rpf") {
        mapped = "/home/raulkong878/Games/GTAVI/levels.rpf";
    } else if (in == "Z:\\Games\\GTAVI\\data.rpf") {
        mapped = "/home/raulkong878/Games/GTAVI/data.rpf";
    } else {
        return 0;
    }
    if (mapped.size() > cap) return 0;
    std::memcpy(out, mapped.data(), mapped.size());
    return mapped.size();
}

bool has_log_substr(const char *sub) {
    for (const auto &l : g_mock.logs) {
        if (l.find(sub) != std::string::npos) return true;
    }
    return false;
}

pengvin_host_api_t make_host(const std::string &data_dir, const std::string &title_dir, uint32_t ts) {
    pengvin_host_api_t host{};
    host.size = sizeof(pengvin_host_api_t);
    host.abi_version = PENGVIN_MOD_ABI_VERSION;
    host.title_base = reinterpret_cast<uintptr_t>(g_mock.title_img.data());
    host.title_image_size = static_cast<uint32_t>(g_mock.title_img.size());
    host.title_timestamp = ts;
    host.data_dir = pengvin_utf8_t{reinterpret_cast<const uint8_t *>(data_dir.data()), data_dir.size()};
    host.title_dir = pengvin_utf8_t{reinterpret_cast<const uint8_t *>(title_dir.data()), title_dir.size()};
    host.log = mock_log;
    host.toast = mock_toast;
    host.memory.find_pattern = mock_find_pattern;
    host.hooks.stage_patch = mock_stage_patch;
    host.world.watch_files = mock_watch_files;
    host.world.unwatch_files = mock_unwatch_files;
    host.world.register_vfs_override = mock_register_vfs_override;
    host.world.unregister_vfs_override = mock_unregister_vfs_override;
    host.session.to_host_path = mock_to_host_path;
    return host;
}

} // namespace

int main(int argc, char **argv) {
    const char *so_path = (argc > 1)
        ? argv[1]
        : "/home/raulkong878/Projects/gta6-real-car-logos-pengvin/target/release/libreal_car_logos.so";

    g_mock.title_img.assign(16u * 1024u * 1024u, 0xCC);
    const size_t sig_off = 0x8eb600;
    const uint8_t sig_bytes[9] = {0x8A, 0x42, 0x08, 0xA8, 0x01, 0x0F, 0x94, 0xC2, 0xE9};
    std::memcpy(g_mock.title_img.data() + sig_off, sig_bytes, sizeof(sig_bytes));

    void *lib = dlopen(so_path, RTLD_NOW | RTLD_LOCAL);
    assert(lib != nullptr);
    auto entry = reinterpret_cast<pengvin_mod_entry_fn>(dlsym(lib, PENGVIN_MOD_ENTRY_SYMBOL));
    assert(entry != nullptr);

    const std::string data_dir = "/home/raulkong878/.local/share/PengVIn/mods/.pengvin/data/real-car-logos";
    const std::string title_dir = "/home/raulkong878/Games/GTAVI";

    // Test 1: ABI 1.6 exact size host
    {
        reset_mock();
        pengvin_host_api_t host = make_host(data_dir, title_dir, 0x6af783d4u);
        host.size = static_cast<uint32_t>(offsetof(pengvin_host_api_t, session) + sizeof(host.session));
        pengvin_mod_callbacks_t cbs{};
        cbs.size = sizeof(cbs);
        assert(entry(&host, &cbs));
        assert(g_mock.stage_patch_calls == 1);
        assert(g_mock.watcher_registered);
        assert(has_log_substr("signature check staged off"));
        cbs.shutdown(cbs.user);
        assert(g_mock.watcher_unregistered);
    }

    // Test 2: Zero timestamp and unexpected timestamp refusal (no "staged off", no "patch files loaded" toast)
    for (uint32_t bad_ts : {0u, 0x12345678u}) {
        reset_mock();
        pengvin_host_api_t host = make_host(data_dir, title_dir, bad_ts);
        pengvin_mod_callbacks_t cbs{};
        cbs.size = sizeof(cbs);
        assert(entry(&host, &cbs));
        assert(g_mock.stage_patch_calls == 0);
        assert(!g_mock.watcher_registered);
        assert(!has_log_substr("staged off"));
        assert(!g_mock.toasts.empty());
        assert(g_mock.toasts.front().find("disabled") != std::string::npos);
        for (const auto &t : g_mock.toasts) {
            assert(t.find("loaded") == std::string::npos);
        }
        cbs.shutdown(cbs.user);
    }

    // Test 3: Empty carswap/ directory produces toast and exits cleanly
    {
        reset_mock();
        pengvin_host_api_t host = make_host("/tmp/nonexistent-rcl-data-dir", title_dir, 0x6af783d4u);
        pengvin_mod_callbacks_t cbs{};
        cbs.size = sizeof(cbs);
        assert(entry(&host, &cbs));
        assert(g_mock.stage_patch_calls == 0);
        assert(!g_mock.watcher_registered);
        assert(!g_mock.toasts.empty());
        cbs.shutdown(cbs.user);
    }

    // Test 4: Oversized future host (ABI 1.8+) + full real-archive verification + \\?\ path preservation
    {
        reset_mock();
        struct OversizedHost {
            pengvin_host_api_t base;
            uint8_t extra[256];
        } ohost{};
        ohost.base = make_host(data_dir, title_dir, 0x6af783d4u);
        ohost.base.size = sizeof(OversizedHost);
        std::memset(ohost.extra, 0xA5, sizeof(ohost.extra));

        pengvin_mod_callbacks_t cbs{};
        cbs.size = sizeof(cbs);
        assert(entry(&ohost.base, &cbs));
        assert(g_mock.stage_patch_calls == 1);
        assert(g_mock.watcher_registered);

        struct ArchiveTest {
            const char *win_path;
            const char *linux_path;
        };
        const ArchiveTest archives[] = {
            {"\\\\?\\G:\\levels.rpf", "/home/raulkong878/Games/GTAVI/levels.rpf"},
            {"Z:\\Games\\GTAVI\\packs.rpf", "/home/raulkong878/Games/GTAVI/packs.rpf"},
            {"Z:\\Games\\GTAVI\\data.rpf", "/home/raulkong878/Games/GTAVI/data.rpf"},
            {"G:\\data\\ttdb\\vehicles\\ttdb_vehicles.ttpf", "/home/raulkong878/Games/GTAVI/data/ttdb/vehicles/ttdb_vehicles.ttpf"},
            {"G:\\data\\ttdb\\vehicles\\ttdb_vehicles_loose_0_1.ttpf", "/home/raulkong878/Games/GTAVI/data/ttdb/vehicles/ttdb_vehicles_loose_0_1.ttpf"},
            {"G:\\data\\ttdb\\vehicles\\ttdb_vehicles_loose_1_1.ttpf", "/home/raulkong878/Games/GTAVI/data/ttdb/vehicles/ttdb_vehicles_loose_1_1.ttpf"},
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

        // Verify \\?\G:\levels.rpf was passed verbatim to to_host_path (before replacing \ with /)
        assert(std::find(g_mock.to_host_inputs.begin(), g_mock.to_host_inputs.end(), "\\\\?\\G:\\levels.rpf") != g_mock.to_host_inputs.end());

        // Verify ReadFile patching on data.rpf
        struct stat st_data {};
        assert(::stat("/home/raulkong878/Games/GTAVI/data.rpf", &st_data) == 0);
        uint64_t data_tok = g_mock.watcher.on_open(
            g_mock.watcher_user,
            reinterpret_cast<const uint8_t *>("data.rpf"),
            8,
            static_cast<uint64_t>(st_data.st_size));
        assert(data_tok != 0);

        const VfsOverride *data_ov = nullptr;
        for (const auto &ov : g_mock.vfs_overrides) {
            if (ov.suffix == "data.rpf") {
                data_ov = &ov;
                break;
            }
        }
        assert(data_ov != nullptr);
        pengvin_read_info_t rinfo{};
        rinfo.size = sizeof(rinfo);
        rinfo.path_kind = PENGVIN_PATH_READFILE;
        rinfo.compression = PENGVIN_COMPRESSION_NONE;
        rinfo.offset = data_ov->offset;
        std::vector<uint8_t> dbuf(std::min<size_t>(data_ov->data.size(), 4096), 0x55);
        rinfo.source_size = dbuf.size();
        rinfo.destination_size = dbuf.size();

        pengvin_read_plan_t plan = g_mock.watcher.before_read(g_mock.watcher_user, data_tok, &rinfo);
        assert(plan.kind == PENGVIN_PLAN_AS_USUAL);
        int64_t served = g_mock.watcher.after_read(g_mock.watcher_user, data_tok, &rinfo, dbuf.data(), dbuf.size(), dbuf.size(), plan.cookie);
        assert(served == static_cast<int64_t>(dbuf.size()));
        assert(std::memcmp(dbuf.data(), data_ov->data.data(), dbuf.size()) == 0);

        assert(g_mock.error_logs == 0);
        assert(g_mock.warn_logs == 0);
        assert(g_mock.vfs_overrides.size() == 1233);

        cbs.shutdown(cbs.user);
        assert(g_mock.watcher_unregistered);
        assert(g_mock.vfs_unregistered == g_mock.vfs_overrides.size());
    }

    // Test 5: End-to-end automatic .carpatch generation from logos.pak + cache hit on second launch
    {
        const char *pak_src = "/home/raulkong878/.local/share/PengVIn/mod-builds/real-car-logos/release-2.1/extracted/Vrais-Logos-Voitures-2.1/logos.pak";
        struct stat pak_st {};
        if (::stat(pak_src, &pak_st) == 0) {
            std::string tmp_mod = "/tmp/rcl-autogen-test-mod";
            std::string tmp_data = "/tmp/rcl-autogen-test-data";
            std::system(("rm -rf " + tmp_mod + " " + tmp_data + " && mkdir -p " + tmp_mod + " " + tmp_data).c_str());
            assert(::symlink(pak_src, (tmp_mod + "/logos.pak").c_str()) == 0);

            reset_mock();
            pengvin_host_api_t host = make_host(tmp_data, title_dir, 0x6af783d4u);
            host.mod_dir = pengvin_utf8_t{reinterpret_cast<const uint8_t *>(tmp_mod.data()), tmp_mod.size()};
            pengvin_mod_callbacks_t cbs{};
            cbs.size = sizeof(cbs);
            assert(entry(&host, &cbs));
            assert(g_mock.stage_patch_calls == 1);
            assert(g_mock.watcher_registered);
            assert(has_log_substr("auto-generated 41 .carpatch files"));
            struct stat stamp_st {};
            assert(::stat((tmp_data + "/carswap/.pak-sha256").c_str(), &stamp_st) == 0);
            cbs.shutdown(cbs.user);

            // Second launch: cache hit (0 ms rebuild)
            reset_mock();
            pengvin_host_api_t host2 = make_host(tmp_data, title_dir, 0x6af783d4u);
            host2.mod_dir = pengvin_utf8_t{reinterpret_cast<const uint8_t *>(tmp_mod.data()), tmp_mod.size()};
            pengvin_mod_callbacks_t cbs2{};
            cbs2.size = sizeof(cbs2);
            assert(entry(&host2, &cbs2));
            assert(has_log_substr("patch cache up to date"));
            assert(g_mock.error_logs == 0);
            assert(g_mock.warn_logs == 0);
            cbs2.shutdown(cbs2.user);

            std::system(("rm -rf " + tmp_mod + " " + tmp_data).c_str());
        }
    }

    dlclose(lib);
    std::printf("ALL ABI + REAL-ARCHIVE TESTS PASSED (vfs_overrides=%zu, errors=0, warns=0)\n", g_mock.vfs_overrides.size());
    return 0;
}
