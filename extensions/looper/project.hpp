#pragma once
// Found Motive Looper project keys and Kit 056 sidecar format.
// A named project owns a key derived from its path. Only a matching workspace
// can inherit that key. Keep unverified sets on the card for manual recovery.
#include <opxy/core/Types.hpp>

namespace opxy { namespace looper_project {
const u32 key_bytes = 40, path_bytes = 128;
const u32 sidecar_magic = 0x504c4d46u;   // "FMLP"
struct Shared {
    volatile u32 loads;        // project loads that succeeded (the workspace at boot included)
    volatile u32 renames;      // named saves that gave the open project another key
    volatile u32 named_saves, workspace_saves;
    volatile u32 verified;     // 1 when the last workspace load's sidecar binding matched
    u32 workspace_bytes, workspace_crc;
    bool detached;
    volatile bool binding_failed;
    bool temporary, move_on_rename;
    char key[key_bytes];       // the open project's loop set; "" for a new, unnamed one
    char renamed_from[key_bytes];
    char loaded_path[path_bytes];
    char workspace_path[path_bytes];   // the workspace's path as stock passed it (for its sidecar)
};
// The sidecar: binding and key.
struct Sidecar { u32 magic, bytes, crc; char key[key_bytes]; };

inline u32 length(const char* s) { u32 n = 0; while (s && s[n]) ++n; return n; }
inline void copy(char* to, const char* from, u32 size) {
    u32 n = 0;
    for (; from && from[n] && n + 1 < size; ++n) to[n] = from[n];
    to[n] = 0;
}
inline bool same(const char* a, const char* b) {
    u32 i = 0;
    for (; a[i] && a[i] == b[i]; ++i) {}
    return a[i] == b[i];
}
inline const char* base(const char* path) {
    const char* b = path;
    for (const char* p = path; p && *p; ++p) if (*p == '/') b = p + 1;
    return b;
}
inline bool ends_xy(const char* path) {
    const u32 n = length(path);
    return n >= 4 && path[n - 3] == '.' && (path[n - 2] | 32) == 'x' && (path[n - 1] | 32) == 'y';
}
inline bool workspace(const char* path) {
    const char* b = base(path);
    const char* w = "workspace.xy";
    u32 i = 0;
    for (; w[i] && b[i] && (b[i] | (b[i] >= 'A' && b[i] <= 'Z' ? 32 : 0)) == w[i]; ++i) {}
    return !w[i] && !b[i];
}
// FNV-1a over the path, case folded.
inline u32 hash(const char* s) {
    u32 h = 2166136261u;
    for (; s && *s; ++s) {
        const u32 c = static_cast<unsigned char>(*s >= 'A' && *s <= 'Z' ? *s + 32 : *s);
        h = (h ^ c) * 16777619u;
    }
    return h;
}
// The part of a project path after its last "projects/" (the whole path without one),
// so a path stock writes with or without a volume prefix names the same project.
inline const char* relative(const char* path) {
    const char* r = path;
    for (const char* p = path; p && *p; ++p) {
        const char* w = "projects/";
        u32 i = 0;
        for (; w[i] && (p[i] | (p[i] >= 'A' && p[i] <= 'Z' ? 32 : 0)) == w[i]; ++i) {}
        if (!w[i] && (p == path || p[-1] == '/')) r = p + i;
    }
    return r;
}
// "song-1a2b3c4d": up to 16 letters, digits, '-' or '_' of the name (others '_'), lower
// case, and a hash of the path within the projects folder (case folded).
inline void key_of(const char* path, char* out) {
    const char* b = base(path);
    u32 n = length(b);
    if (ends_xy(b)) n -= 3;
    u32 k = 0;
    for (u32 i = 0; i < n && k < 16; ++i) {
        char c = b[i];
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
        const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
        out[k++] = ok ? c : '_';
    }
    if (!k) out[k++] = 'p';
    out[k++] = '-';
    const u32 h = hash(relative(path));
    for (u32 i = 0; i < 8; ++i) {
        const u32 d = (h >> (28 - 4 * i)) & 15u;
        out[k++] = static_cast<char>(d < 10 ? '0' + d : 'a' + d - 10);
    }
    out[k] = 0;
}
// song.xy -> song.fml
inline bool sidecar_path(const char* path, char* out, u32 size) {
    const u32 n = length(path);
    if (!ends_xy(path) || n + 2 >= size) return false;
    for (u32 i = 0; i < n - 2; ++i) out[i] = path[i];
    out[n - 2] = 'f'; out[n - 1] = 'm'; out[n] = 'l'; out[n + 1] = 0;
    return true;
}
// A key the extension can trust: 1..39 of [a-z0-9_-].
inline bool valid_key(const char* k) {
    u32 n = 0;
    for (; n < key_bytes && k[n]; ++n) {
        const char c = k[n];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) return false;
    }
    return n > 0 && n < key_bytes;
}

// Publish only a complete file. A failed close can signal a full card.
template <class F> bool bind(const char* side, const Sidecar& r) {
    char temp[path_bytes + 4];
    ::looper::append(temp, sizeof temp, ::looper::append(temp, sizeof temp, 0, side), ".tmp");
    auto h = F::file_open(temp, "wb");
    if (!h) return false;
    const bool wrote = F::file_write(&r, 1, sizeof r, h) == sizeof r;
    if (F::file_close(h) && wrote && ::looper::replace_metadata<F>(temp, side)) return true;
    F::remove_file(temp);
    return false;
}

// The two hooks' work, shared by the firmware (project_companion.cpp) and the host
// tests. F: open(path, mode) -> handle or null, read(to, bytes, h), write(from,
// bytes, h), close(h), remove(path), measure(path, bytes&, crc&) -> bool.
template <class F> void saved(Shared& s, const char* path, bool measured, u32 bytes, u32 crc) {
    if (!ends_xy(path)) return;   // only a project file names a project
    if (workspace(path)) {
        s.workspace_saves = s.workspace_saves + 1;
        s.workspace_bytes = measured ? bytes : 0;
        s.workspace_crc = measured ? crc : 0;
        copy(s.workspace_path, path, path_bytes);
        char side[path_bytes];
        if (!sidecar_path(path, side, sizeof side)) return;
        if (!measured || !bytes) return;
        if (!s.key[0]) {
            char backup[path_bytes + 4];
            ::looper::append(backup, sizeof backup, ::looper::append(backup, sizeof backup, 0, side), ".bak");
            F::remove_file(backup);
            F::remove_file(side);
            if (F::file_exists(side) || F::file_exists(backup)) s.binding_failed = true;
            return;
        }
        Sidecar r;
        r.magic = sidecar_magic; r.bytes = bytes; r.crc = crc;
        for (u32 i = 0; i < key_bytes; ++i) r.key[i] = 0;
        copy(r.key, s.renamed_from[0] ? s.renamed_from : s.key, key_bytes);
        if (!bind<F>(side, r)) s.binding_failed = true;
        return;
    }
    char k[key_bytes];
    key_of(path, k);
    if (!same(k, s.key)) {
        s.move_on_rename = s.temporary;
        s.temporary = false;
        if (!s.renamed_from[0]) copy(s.renamed_from, s.key, key_bytes);
        copy(s.key, k, key_bytes);
        F::barrier();
        s.renames = s.renames + 1;
    }
    if (!same(s.loaded_path, path)) s.workspace_bytes = 0;
    s.named_saves = s.named_saves + 1;
}
template <class F> void loaded(Shared& s, const char* path) {
    if (!ends_xy(path)) return;
    s.verified = 0;
    s.detached = false;
    s.temporary = false;
    s.move_on_rename = false;
    s.renamed_from[0] = 0;
    s.workspace_bytes = 0;
    s.workspace_crc = 0;
    char k[key_bytes] = {};
    if (workspace(path)) {
        copy(s.workspace_path, path, path_bytes);
        char side[path_bytes];
        Sidecar r;
        u32 n = 0, bytes = 0, crc = 0;
        if (sidecar_path(path, side, sizeof side)) {
            if (!::looper::recover_metadata<F>(side)) s.detached = true;
            else if (auto h = F::file_open(side, "rb")) {
                n = F::file_read(&r, 1, sizeof r, h);
                if (!F::file_close(h) || !n) { s.detached = true; n = 0; }
            } else if (F::file_exists(side)) s.detached = true;
        }
        if (F::measure(path, bytes, crc) && bytes) {
            s.workspace_bytes = bytes;
            s.workspace_crc = crc;
        }
        if (n == sizeof r && r.magic == sidecar_magic && valid_key(r.key)) {
            s.verified = s.workspace_bytes && s.workspace_bytes == r.bytes && s.workspace_crc == r.crc;
            if (s.verified) copy(k, r.key, key_bytes);
            else s.detached = true;
        } else if (n) s.detached = true;
    } else key_of(path, k);
    copy(s.key, k, key_bytes);
    copy(s.loaded_path, path, path_bytes);
    F::barrier();
    s.loads = s.loads + 1;
}
}}

namespace opxy::looper_project {
// Project events and the extension use this state on the GUI processor.
inline Shared& shared() { static Shared local{}; return local; }
}
