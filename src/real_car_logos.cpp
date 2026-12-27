#include "pengvin_mod.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cinttypes>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <mutex>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>
#include <zlib.h>

using sync_patches_fn = int32_t (*)(
    const uint8_t *mod_dir_ptr,
    size_t mod_dir_len,
    const uint8_t *data_dir_ptr,
    size_t data_dir_len,
    const uint8_t *title_dir_ptr,
    size_t title_dir_len,
    uint32_t *out_count,
    uint8_t *err_buf,
    size_t err_cap);

namespace {

constexpr uint32_t kFlagNeedsUnsigned = 1u;
constexpr uint32_t kExpectedTitleTimestamp = 0x6af783d4u;
constexpr uint32_t kMaxPartsPerFile = 65536u;
constexpr uint32_t kMaxStartsPerPart = 4096u;
constexpr size_t kMaxVfsChunk = 32u * 1024u * 1024u; // < 64 MiB PengVIn limit

struct Patch {
    std::string name;
    uint64_t archive_size = 0;
    uint32_t flags = 0;
    size_t first = 0;
    size_t count = 0;
    std::atomic<int> state{0}; // 0 = unchecked, 1 = active, 2 = refused
};

struct Part {
    Patch *patch = nullptr;
    uint64_t offset = 0;
    uint64_t old_length = 0;
    uint64_t new_length = 0;
    uint32_t start_count = 0;
    const uint8_t *starts = nullptr;
    const uint8_t *old_bytes = nullptr;
    const uint8_t *new_bytes = nullptr;
    bool vfs_registered = false;
    uint32_t hits = 0;
};

struct ArchiveGroup {
    uint64_t archive_size = 0;
    std::vector<Patch *> patches;
    std::vector<size_t> part_indices;
    uint64_t min_offset = UINT64_MAX;
    uint64_t max_end = 0;
};

struct MappedFile {
    void *ptr = nullptr;
    size_t size = 0;
};

struct ModState {
    pengvin_host_api_t host{};
    bool has_host = false;
    std::string data_dir;
    std::string title_dir;
    std::atomic<bool> unsigned_ok{false};
    uint64_t watcher_handle = 0;

    std::mutex mutex;
    std::vector<MappedFile> mappings;
    std::vector<Patch *> patches;
    std::vector<Part> parts;
    std::vector<ArchiveGroup> archives;
    std::vector<uint64_t> vfs_handles;
    std::atomic<uint32_t> warn_bcpack{0};
};

ModState g_state;

void log_msg(pengvin_log_level_t level, const char *fmt, ...) noexcept {
    if (!g_state.has_host || !g_state.host.log) return;
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n <= 0) return;
    size_t len = static_cast<size_t>(n);
    if (len >= sizeof(buf)) len = sizeof(buf) - 1;
    pengvin_utf8_t msg{reinterpret_cast<const uint8_t *>(buf), len};
    g_state.host.log(g_state.host.ctx, level, msg);
}

void toast_msg(uint32_t duration_ms, const char *fmt, ...) noexcept {
    if (!g_state.has_host || !g_state.host.toast) return;
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    int n = std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n <= 0) return;
    size_t len = static_cast<size_t>(n);
    if (len >= sizeof(buf)) len = sizeof(buf) - 1;
    pengvin_utf8_t msg{reinterpret_cast<const uint8_t *>(buf), len};
    g_state.host.toast(g_state.host.ctx, msg, duration_ms);
}

bool ends_with_ci(const std::string &s, const char *suffix) noexcept {
    size_t slen = std::strlen(suffix);
    if (s.size() < slen) return false;
    size_t off = s.size() - slen;
    for (size_t i = 0; i < slen; ++i) {
        char a = s[off + i];
        char b = suffix[i];
        if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
        if (a != b) return false;
    }
    return true;
}

std::string extract_basename(const std::string &path) {
    size_t pos = path.find_last_of("/\\");
    return (pos == std::string::npos) ? path : path.substr(pos + 1);
}

bool matches_regular_file(const std::string &cand, uint64_t expected_len) noexcept {
    if (cand.empty()) return false;
    struct stat st {};
    if (::stat(cand.c_str(), &st) != 0) return false;
    return S_ISREG(st.st_mode) && static_cast<uint64_t>(st.st_size) == expected_len;
}

std::string resolve_archive_path(const char *raw_path, size_t raw_len, uint64_t expected_len) {
    // 1. Pass the original path (including \\?\ or G:\ prefixes) directly to host.session.to_host_path
    if (g_state.host.session.to_host_path && raw_path && raw_len > 0) {
        char buf[4096];
        pengvin_utf8_t in_utf8{reinterpret_cast<const uint8_t *>(raw_path), raw_len};
        size_t out_len = g_state.host.session.to_host_path(
            g_state.host.session.ctx,
            in_utf8,
            reinterpret_cast<uint8_t *>(buf),
            sizeof(buf));
        if (out_len > 0 && out_len <= sizeof(buf)) {
            std::string host_p(buf, out_len);
            if (matches_regular_file(host_p, expected_len)) {
                return host_p;
            }
        }
    }

    // 2. Fallback: normalize slashes and resolve against host.title_dir
    std::string p(raw_path, raw_len);
    std::replace(p.begin(), p.end(), '\\', '/');

    if (matches_regular_file(p, expected_len)) return p;

    if (p.rfind("//?/", 0) == 0) {
        p = p.substr(4);
        if (matches_regular_file(p, expected_len)) return p;
    }

    // Strip Windows drive prefix like "G:/..." or "Z:/..."
    std::string rel = p;
    if (rel.size() >= 3 && rel[1] == ':' && rel[2] == '/') {
        std::string stripped = rel.substr(2);
        if (matches_regular_file(stripped, expected_len)) return stripped;
        rel = rel.substr(3);
    }

    if (!g_state.title_dir.empty()) {
        while (!rel.empty() && rel.front() == '/') rel.erase(rel.begin());
        if (!rel.empty()) {
            std::string cand_rel = g_state.title_dir + "/" + rel;
            if (matches_regular_file(cand_rel, expected_len)) return cand_rel;
        }

        std::string base = extract_basename(p);
        if (!base.empty()) {
            std::string cand_root = g_state.title_dir + "/" + base;
            if (matches_regular_file(cand_root, expected_len)) return cand_root;

            std::string cand_ttpf = g_state.title_dir + "/data/ttdb/vehicles/" + base;
            if (matches_regular_file(cand_ttpf, expected_len)) return cand_ttpf;
        }
    }

    return {};
}

bool load_carpatch_file(const std::string &full_path, const std::string &name) {
    int fd = ::open(full_path.c_str(), O_RDONLY);
    if (fd < 0) {
        log_msg(PENGVIN_LOG_WARN, "%s: cannot be opened (%s), skipped", name.c_str(), std::strerror(errno));
        return false;
    }
    struct stat st {};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 32) {
        ::close(fd);
        log_msg(PENGVIN_LOG_WARN, "%s: invalid file size, skipped", name.c_str());
        return false;
    }
    size_t size = static_cast<size_t>(st.st_size);
    void *mapped = ::mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
    ::close(fd);
    if (mapped == MAP_FAILED) {
        log_msg(PENGVIN_LOG_WARN, "%s: mmap failed (%s), skipped", name.c_str(), std::strerror(errno));
        return false;
    }

    const uint8_t *d = static_cast<const uint8_t *>(mapped);
    uint32_t version = 0, flags = 0, count = 0;
    uint64_t archive = 0;
    std::memcpy(&version, d + 8, 4);
    std::memcpy(&flags, d + 12, 4);
    std::memcpy(&count, d + 16, 4);
    std::memcpy(&archive, d + 24, 8);

    if (std::memcmp(d, "CARPATCH", 8) != 0 ||
        version != 2 ||
        (flags & ~kFlagNeedsUnsigned) != 0 ||
        count == 0 ||
        count > kMaxPartsPerFile ||
        archive == 0) {
        ::munmap(mapped, size);
        log_msg(PENGVIN_LOG_WARN, "%s: invalid header or part count (%u), skipped", name.c_str(), count);
        return false;
    }

    Patch *patch = new Patch();
    patch->name = name;
    patch->archive_size = archive;
    patch->flags = flags;
    patch->first = g_state.parts.size();
    patch->count = count;

    std::vector<Part> parsed;
    parsed.reserve(count);

    size_t at = 32;
    bool ok = true;
    for (uint32_t i = 0; i < count; ++i) {
        if (size - at < 32) {
            ok = false;
            break;
        }
        Part r;
        r.patch = patch;
        std::memcpy(&r.offset, d + at, 8);
        std::memcpy(&r.old_length, d + at + 8, 8);
        std::memcpy(&r.new_length, d + at + 16, 8);
        std::memcpy(&r.start_count, d + at + 24, 4);
        at += 32;

        if (r.old_length == 0 || r.new_length == 0 || r.start_count > kMaxStartsPerPart ||
            (r.start_count == 0 && r.old_length != r.new_length)) {
            ok = false;
            break;
        }
        uint64_t longest = std::max(r.new_length, r.old_length);
        if (r.offset > archive || longest > archive - r.offset) {
            ok = false;
            break;
        }
        uint64_t starts_bytes = 8ull * static_cast<uint64_t>(r.start_count);
        uint64_t left = static_cast<uint64_t>(size - at);
        if (starts_bytes > left || r.old_length > left - starts_bytes ||
            r.new_length > left - starts_bytes - r.old_length) {
            ok = false;
            break;
        }

        r.starts = d + at;
        r.old_bytes = r.starts + starts_bytes;
        r.new_bytes = r.old_bytes + r.old_length;
        at += static_cast<size_t>(starts_bytes + r.old_length + r.new_length);

        for (const Part &o : g_state.parts) {
            if (o.patch->archive_size == archive &&
                r.offset < o.offset + o.old_length &&
                o.offset < r.offset + r.old_length) {
                log_msg(PENGVIN_LOG_WARN, "%s: overlaps %s, skipped",
                        name.c_str(), o.patch->name.c_str());
                delete patch;
                ::munmap(mapped, size);
                return false;
            }
        }
        parsed.push_back(std::move(r));
    }

    if (!ok || at != size) {
        delete patch;
        ::munmap(mapped, size);
        log_msg(PENGVIN_LOG_WARN, "%s: truncated or corrupt part data (parsed %zu/%u), skipped",
                name.c_str(), parsed.size(), count);
        return false;
    }

    g_state.mappings.push_back(MappedFile{mapped, size});
    g_state.patches.push_back(patch);

    ArchiveGroup *group = nullptr;
    for (auto &ag : g_state.archives) {
        if (ag.archive_size == archive) {
            group = &ag;
            break;
        }
    }
    if (!group) {
        g_state.archives.push_back(ArchiveGroup{});
        group = &g_state.archives.back();
        group->archive_size = archive;
    }
    group->patches.push_back(patch);

    for (auto &r : parsed) {
        size_t idx = g_state.parts.size();
        if (r.offset < group->min_offset) group->min_offset = r.offset;
        if (r.offset + r.new_length > group->max_end) group->max_end = r.offset + r.new_length;
        g_state.parts.push_back(std::move(r));
        group->part_indices.push_back(idx);
    }

    log_msg(PENGVIN_LOG_INFO, "%s: loaded (%u parts, archive_size=%" PRIu64 ")",
            name.c_str(), count, archive);
    return true;
}

bool bypass_signature_check() noexcept {
    if (g_state.host.title_timestamp != kExpectedTitleTimestamp) {
        log_msg(PENGVIN_LOG_WARN,
                "unexpected title build timestamp (0x%08x, expected 0x%08x); signature-check patch refused, mod disabled",
                g_state.host.title_timestamp, kExpectedTitleTimestamp);
        toast_msg(6000, "Real Car Logos: unsupported title build (0x%08x); mod disabled",
                  g_state.host.title_timestamp);
        return false;
    }

    if (!g_state.host.memory.find_pattern || !g_state.host.hooks.stage_patch) {
        log_msg(PENGVIN_LOG_ERROR, "host missing find_pattern or stage_patch; mod disabled");
        return false;
    }
    uintptr_t start = g_state.host.title_base;
    size_t len = static_cast<size_t>(g_state.host.title_image_size);
    if (!start || len < 16) {
        log_msg(PENGVIN_LOG_ERROR, "invalid title image range (base=0x%zx, size=%zu); mod disabled", start, len);
        return false;
    }

    const char *pat_on = "8A 42 08 A8 01 0F 94 C2 E9";
    const char *pat_off = "8A 42 08 A8 01 30 D2 90 E9";
    pengvin_utf8_t u_on{reinterpret_cast<const uint8_t *>(pat_on), std::strlen(pat_on)};
    pengvin_utf8_t u_off{reinterpret_cast<const uint8_t *>(pat_off), std::strlen(pat_off)};

    uintptr_t found = g_state.host.memory.find_pattern(start, len, u_on);
    if (found != 0) {
        size_t rem = (start + len) - (found + 1);
        uintptr_t second = (rem >= 9) ? g_state.host.memory.find_pattern(found + 1, rem, u_on) : 0;
        if (second != 0) {
            log_msg(PENGVIN_LOG_ERROR, "signature check pattern matched multiple times; left alone");
            return false;
        }
        static const uint8_t expected[3] = {0x0F, 0x94, 0xC2};
        static const uint8_t replacement[3] = {0x30, 0xD2, 0x90};
        if (!g_state.host.hooks.stage_patch(g_state.host.hooks.ctx, found + 5, expected, replacement, 3)) {
            log_msg(PENGVIN_LOG_ERROR, "stage_patch failed at title+0x%" PRIxPTR, found - start + 5);
            return false;
        }
        g_state.unsigned_ok.store(true, std::memory_order_release);
        log_msg(PENGVIN_LOG_INFO, "signature check staged off (title+0x%" PRIxPTR ")", found - start);
        return true;
    }

    uintptr_t found_off = g_state.host.memory.find_pattern(start, len, u_off);
    if (found_off != 0) {
        size_t rem = (start + len) - (found_off + 1);
        uintptr_t second = (rem >= 9) ? g_state.host.memory.find_pattern(found_off + 1, rem, u_off) : 0;
        if (second == 0) {
            g_state.unsigned_ok.store(true, std::memory_order_release);
            log_msg(PENGVIN_LOG_INFO, "signature check already off (title+0x%" PRIxPTR ")", found_off - start);
            return true;
        }
    }

    log_msg(PENGVIN_LOG_ERROR, "signature check pattern not found in title image; mod disabled");
    return false;
}

bool pread_exact(int fd, uint8_t *buf, size_t len, uint64_t offset) noexcept {
    size_t done = 0;
    while (done < len) {
        ssize_t n = ::pread(fd, buf + done, len - done, static_cast<off_t>(offset + done));
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) return false;
        done += static_cast<size_t>(n);
    }
    return true;
}

bool holds_original_linux(int fd, const Part &r) {
    std::vector<uint8_t> now(static_cast<size_t>(r.old_length));
    if (!pread_exact(fd, now.data(), now.size(), r.offset)) return false;
    return std::memcmp(now.data(), r.old_bytes, now.size()) == 0;
}

bool starts_at(const Part &r, uint64_t at) noexcept {
    if (r.old_length > 16 && at > r.offset && at < r.offset + r.old_length) return true;
    for (uint32_t i = 0; i < r.start_count; ++i) {
        uint64_t s = 0;
        std::memcpy(&s, r.starts + 8u * i, 8);
        if (s == at) return true;
    }
    return false;
}

uint64_t on_open_cb(uintptr_t, const uint8_t *path, size_t path_len, uint64_t file_len) noexcept {
    try {
        if (!path || path_len == 0) return 0;

        size_t group_idx = SIZE_MAX;
        for (size_t i = 0; i < g_state.archives.size(); ++i) {
            if (g_state.archives[i].archive_size == file_len) {
                group_idx = i;
                break;
            }
        }
        if (group_idx == SIZE_MAX) return 0;

        ArchiveGroup &group = g_state.archives[group_idx];

        bool any_unchecked = false;
        for (Patch *p : group.patches) {
            if (p->state.load(std::memory_order_acquire) == 0) {
                any_unchecked = true;
                break;
            }
        }

        if (any_unchecked) {
            std::lock_guard<std::mutex> lock(g_state.mutex);
            std::string raw_str(reinterpret_cast<const char *>(path), path_len);
            std::string basename = extract_basename(raw_str);
            std::string real_path;
            int fd = -1;

            for (Patch *p : group.patches) {
                if (p->state.load(std::memory_order_acquire) != 0) continue;

                const char *why = nullptr;
                if ((p->flags & kFlagNeedsUnsigned) && !g_state.unsigned_ok.load(std::memory_order_acquire)) {
                    why = "the signature check is still on";
                }
                if (!why && fd < 0) {
                    real_path = resolve_archive_path(reinterpret_cast<const char *>(path), path_len, file_len);
                    if (real_path.empty()) {
                        why = "archive path could not be resolved on disk";
                    } else {
                        fd = ::open(real_path.c_str(), O_RDONLY);
                        if (fd < 0) why = "archive cannot be opened for verification";
                    }
                }
                for (size_t i = p->first; !why && i < p->first + p->count; ++i) {
                    if (!holds_original_linux(fd, g_state.parts[i])) {
                        why = "not the expected bytes (other title version?)";
                    }
                }
                if (why) {
                    p->state.store(2, std::memory_order_release);
                    log_msg(PENGVIN_LOG_WARN, "%s: %s, the original stays", p->name.c_str(), why);
                } else {
                    p->state.store(1, std::memory_order_release);
                    size_t vfs_chunks = 0;
                    for (size_t i = p->first; i < p->first + p->count; ++i) {
                        Part &part = g_state.parts[i];
                        if (part.start_count == 0 && g_state.host.world.register_vfs_override) {
                            uint64_t off = 0;
                            bool all_ok = true;
                            while (off < part.new_length) {
                                size_t chunk = static_cast<size_t>(std::min<uint64_t>(kMaxVfsChunk, part.new_length - off));
                                pengvin_utf8_t suffix{
                                    reinterpret_cast<const uint8_t *>(basename.data()),
                                    basename.size()
                                };
                                uint64_t h = g_state.host.world.register_vfs_override(
                                    g_state.host.world.ctx,
                                    suffix,
                                    part.offset + off,
                                    part.new_bytes + off,
                                    chunk);
                                if (h != 0) {
                                    g_state.vfs_handles.push_back(h);
                                    ++vfs_chunks;
                                } else {
                                    all_ok = false;
                                    log_msg(PENGVIN_LOG_WARN, "%s: register_vfs_override failed at +%" PRIu64,
                                            p->name.c_str(), part.offset + off);
                                }
                                off += chunk;
                            }
                            part.vfs_registered = all_ok && vfs_chunks > 0;
                        }
                    }
                    log_msg(PENGVIN_LOG_INFO, "%s: archive checked, active (%zu VFS overrides)",
                            p->name.c_str(), vfs_chunks);
                }
            }
            if (fd >= 0) ::close(fd);
        }

        return static_cast<uint64_t>(group_idx + 1);
    } catch (...) {
        return 0;
    }
}

void on_close_cb(uintptr_t, uint64_t) noexcept {}

pengvin_read_plan_t before_read_cb(uintptr_t, uint64_t token, const pengvin_read_info_t *read) noexcept {
    pengvin_read_plan_t usual{PENGVIN_PLAN_AS_USUAL, 0, 0};
    try {
        if (!read || token == 0 || token > g_state.archives.size()) return usual;
        if (read->path_kind != PENGVIN_PATH_DSTORAGE || read->compression == PENGVIN_COMPRESSION_NONE) {
            return usual;
        }
        const ArchiveGroup &group = g_state.archives[static_cast<size_t>(token - 1)];
        uint64_t at = read->offset;
        uint64_t src_end = at + read->source_size;
        if (src_end <= group.min_offset || at >= group.max_end) return usual;

        for (size_t idx : group.part_indices) {
            const Part &part = g_state.parts[idx];
            if (part.start_count == 0) continue;
            if (part.patch->state.load(std::memory_order_acquire) != 1) continue;
            if (at >= part.offset && src_end <= part.offset + part.new_length && starts_at(part, at)) {
                if ((read->compression & PENGVIN_COMPRESSION_ZLIB) &&
                    !(read->compression & PENGVIN_COMPRESSION_BCPACK)) {
                    return pengvin_read_plan_t{PENGVIN_PLAN_SKIP, 0, static_cast<uint64_t>(idx + 1)};
                }
                if (g_state.warn_bcpack.fetch_add(1, std::memory_order_relaxed) < 8) {
                    log_msg(PENGVIN_LOG_WARN, "%s: compressed read (flags=0x%x) not zlib-only at +%" PRIu64,
                            part.patch->name.c_str(), read->compression, at);
                }
                return usual;
            }
        }
        return usual;
    } catch (...) {
        return usual;
    }
}

int64_t after_read_cb(
    uintptr_t,
    uint64_t token,
    const pengvin_read_info_t *read,
    uint8_t *out,
    size_t out_len,
    size_t filled,
    uint64_t cookie) noexcept {
    try {
        if (!read || !out || token == 0 || token > g_state.archives.size()) {
            return static_cast<int64_t>(filled);
        }

        if (cookie > 0) {
            size_t idx = static_cast<size_t>(cookie - 1);
            if (idx >= g_state.parts.size()) return -1;
            const Part &part = g_state.parts[idx];
            if (read->offset < part.offset ||
                read->offset + read->source_size > part.offset + part.new_length) {
                return -1;
            }
            const uint8_t *src = part.new_bytes + (read->offset - part.offset);
            z_stream strm{};
            strm.next_in = const_cast<Bytef *>(src);
            strm.avail_in = static_cast<uInt>(read->source_size);
            strm.next_out = out;
            strm.avail_out = static_cast<uInt>(std::min<size_t>(out_len, static_cast<size_t>(read->destination_size)));

            if (inflateInit(&strm) != Z_OK) {
                log_msg(PENGVIN_LOG_ERROR, "inflateInit failed");
                return -1;
            }
            int rc = inflate(&strm, Z_FINISH);
            size_t total_out = strm.total_out;
            inflateEnd(&strm);
            if ((rc != Z_STREAM_END && rc != Z_OK) || total_out < read->destination_size) {
                log_msg(PENGVIN_LOG_ERROR, "%s: zlib inflate failed (rc=%d, out=%zu/%llu)",
                        part.patch->name.c_str(), rc, total_out,
                        static_cast<unsigned long long>(read->destination_size));
                return -1;
            }
            if (__atomic_fetch_add(&const_cast<Part &>(part).hits, 1, __ATOMIC_RELAXED) < 8) {
                log_msg(PENGVIN_LOG_INFO, "%s: zlib part served (%zu bytes at +%" PRIu64 ")",
                        part.patch->name.c_str(), total_out, read->offset);
            }
            return static_cast<int64_t>(total_out);
        }

        if (read->compression != PENGVIN_COMPRESSION_NONE) {
            return static_cast<int64_t>(filled);
        }

        const ArchiveGroup &group = g_state.archives[static_cast<size_t>(token - 1)];
        uint64_t at = read->offset;
        uint64_t got = static_cast<uint64_t>(filled);
        if (at + got <= group.min_offset || at >= group.max_end) {
            return static_cast<int64_t>(filled);
        }

        for (size_t idx : group.part_indices) {
            Part &part = g_state.parts[idx];
            if (read->path_kind == PENGVIN_PATH_DSTORAGE && part.start_count == 0 && part.vfs_registered) {
                continue;
            }
            if (part.patch->state.load(std::memory_order_acquire) != 1) continue;

            uint64_t from = std::max(at, part.offset);
            uint64_t to = std::min(at + got, part.offset + part.new_length);
            if (from >= to) continue;
            if (part.start_count != 0 && !starts_at(part, at)) continue;

            std::memcpy(out + (from - at), part.new_bytes + (from - part.offset), static_cast<size_t>(to - from));
            if (__atomic_fetch_add(&part.hits, 1, __ATOMIC_RELAXED) < 8) {
                log_msg(PENGVIN_LOG_INFO, "%s: part %zu given (%" PRIu64 " bytes at +%" PRIu64 ")",
                        part.patch->name.c_str(), idx - part.patch->first,
                        to - from, from - part.offset);
            }
        }
        return static_cast<int64_t>(filled);
    } catch (...) {
        return -1;
    }
}

void shutdown_cb(uintptr_t) noexcept {
    try {
        std::lock_guard<std::mutex> lock(g_state.mutex);
        if (g_state.has_host) {
            if (g_state.watcher_handle && g_state.host.world.unwatch_files) {
                g_state.host.world.unwatch_files(g_state.host.world.ctx, g_state.watcher_handle);
                g_state.watcher_handle = 0;
            }
            if (g_state.host.world.unregister_vfs_override) {
                for (uint64_t h : g_state.vfs_handles) {
                    g_state.host.world.unregister_vfs_override(g_state.host.world.ctx, h);
                }
            }
        }
        g_state.vfs_handles.clear();
        for (const auto &m : g_state.mappings) {
            if (m.ptr && m.size > 0) ::munmap(m.ptr, m.size);
        }
        g_state.mappings.clear();
        for (Patch *p : g_state.patches) {
            delete p;
        }
        g_state.patches.clear();
        g_state.parts.clear();
        g_state.archives.clear();
        g_state.unsigned_ok.store(false, std::memory_order_release);
        g_state.has_host = false;
    } catch (...) {
    }
}

} // namespace

extern "C" __attribute__((visibility("default"))) bool pengvin_mod_entry(
    const pengvin_host_api_t *host,
    pengvin_mod_callbacks_t *callbacks,
    sync_patches_fn sync_fn) {
    try {
        if (!host || !callbacks) return false;
        if (host->abi_version != PENGVIN_MOD_ABI_VERSION) return false;
        // Require at least ABI 1.6 (session.to_host_path + title_dir)
        constexpr size_t kMinHostSize = offsetof(pengvin_host_api_t, session) + sizeof(host->session);
        if (host->size < kMinHostSize) return false;

        std::memset(&g_state.host, 0, sizeof(g_state.host));
        std::memcpy(&g_state.host, host, std::min(sizeof(g_state.host), static_cast<size_t>(host->size)));
        g_state.has_host = true;

        if (!g_state.host.data_dir.data || g_state.host.data_dir.len == 0) {
            log_msg(PENGVIN_LOG_ERROR, "data_dir missing");
            return false;
        }
        g_state.data_dir.assign(
            reinterpret_cast<const char *>(g_state.host.data_dir.data),
            g_state.host.data_dir.len);
        while (!g_state.data_dir.empty() && g_state.data_dir.back() == '/') {
            g_state.data_dir.pop_back();
        }

        if (g_state.host.title_dir.data && g_state.host.title_dir.len > 0) {
            g_state.title_dir.assign(
                reinterpret_cast<const char *>(g_state.host.title_dir.data),
                g_state.host.title_dir.len);
            while (!g_state.title_dir.empty() && g_state.title_dir.back() == '/') {
                g_state.title_dir.pop_back();
            }
        } else {
            g_state.title_dir.clear();
        }

        // Refuse unsupported title builds before running any auto-generation
        if (g_state.host.title_timestamp != kExpectedTitleTimestamp) {
            log_msg(PENGVIN_LOG_WARN,
                    "unexpected title build timestamp (0x%08x, expected 0x%08x); mod disabled",
                    g_state.host.title_timestamp, kExpectedTitleTimestamp);
            toast_msg(6000, "Real Car Logos: unsupported title build (0x%08x); mod disabled",
                      g_state.host.title_timestamp);
            callbacks->shutdown = shutdown_cb;
            return true;
        }

        // Auto-generate or update .carpatch files from <mod_dir>/logos.pak if present
        if (sync_fn && g_state.host.mod_dir.data && g_state.host.mod_dir.len > 0) {
            uint32_t gen_count = 0;
            uint8_t err_buf[512]{};
            int32_t sync_rc = sync_fn(
                g_state.host.mod_dir.data, g_state.host.mod_dir.len,
                g_state.host.data_dir.data, g_state.host.data_dir.len,
                g_state.host.title_dir.data, g_state.host.title_dir.len,
                &gen_count, err_buf, sizeof(err_buf));
            if (sync_rc == 2) {
                log_msg(PENGVIN_LOG_INFO, "auto-generated %u .carpatch files from logos.pak", gen_count);
                toast_msg(5000, "Real Car Logos: generated %u patch files automatically", gen_count);
            } else if (sync_rc == 1) {
                log_msg(PENGVIN_LOG_INFO, "patch cache up to date with logos.pak");
            } else if (sync_rc < 0) {
                const char *err_s = err_buf[0] ? reinterpret_cast<const char *>(err_buf) : "unknown error";
                log_msg(PENGVIN_LOG_ERROR, "auto-generation failed: %s", err_s);
                toast_msg(7000, "Real Car Logos: patch setup failed (%s)", err_s);
                callbacks->shutdown = shutdown_cb;
                return true;
            }
        }

        std::string carswap_dir = g_state.data_dir + "/carswap";
        DIR *dir = ::opendir(carswap_dir.c_str());
        if (!dir) {
            log_msg(PENGVIN_LOG_WARN, "carswap directory not found: %s", carswap_dir.c_str());
            toast_msg(6000, "Real Car Logos: no .carpatch files in data/carswap/");
            callbacks->shutdown = shutdown_cb;
            return true;
        }

        std::vector<std::string> patch_names;
        while (struct dirent *ent = ::readdir(dir)) {
            if (ent->d_name[0] == '.') continue;
            std::string name(ent->d_name);
            if (ends_with_ci(name, ".carpatch")) {
                patch_names.push_back(std::move(name));
            }
        }
        ::closedir(dir);
        std::sort(patch_names.begin(), patch_names.end());

        size_t loaded_files = 0;
        size_t skipped_files = 0;
        for (const auto &name : patch_names) {
            if (load_carpatch_file(carswap_dir + "/" + name, name)) {
                ++loaded_files;
            } else {
                ++skipped_files;
            }
        }
        if (skipped_files > 0) {
            log_msg(PENGVIN_LOG_WARN, "patch scan summary: %zu loaded, %zu skipped",
                    loaded_files, skipped_files);
        }

        if (g_state.parts.empty()) {
            log_msg(PENGVIN_LOG_WARN, "no active .carpatch files in %s", carswap_dir.c_str());
            toast_msg(6000, "Real Car Logos: no .carpatch files found in data/carswap/");
            callbacks->shutdown = shutdown_cb;
            return true;
        }

        bool needs_unsigned = false;
        for (const Patch *p : g_state.patches) {
            if (p->flags & kFlagNeedsUnsigned) {
                needs_unsigned = true;
                break;
            }
        }
        if (needs_unsigned && !bypass_signature_check()) {
            callbacks->shutdown = shutdown_cb;
            return true;
        }

        if (!g_state.host.world.watch_files) {
            log_msg(PENGVIN_LOG_ERROR, "host missing world.watch_files");
            return false;
        }

        pengvin_file_watcher_t watcher{};
        watcher.size = PENGVIN_FILE_WATCHER_SIZE_V1;
        watcher.on_open = on_open_cb;
        watcher.on_close = on_close_cb;
        watcher.before_read = before_read_cb;
        watcher.after_read = after_read_cb;

        g_state.watcher_handle = g_state.host.world.watch_files(g_state.host.world.ctx, &watcher, 0);
        if (g_state.watcher_handle == 0) {
            log_msg(PENGVIN_LOG_ERROR, "world.watch_files refused registration");
            return false;
        }

        callbacks->shutdown = shutdown_cb;
        log_msg(PENGVIN_LOG_INFO, "real-car-logos ready (%zu patches, %zu parts, %zu archives)",
                g_state.patches.size(), g_state.parts.size(), g_state.archives.size());
        return true;
    } catch (...) {
        return false;
    }
}
