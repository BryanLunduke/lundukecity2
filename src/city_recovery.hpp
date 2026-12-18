// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Bryan Lunduke
// See COPYING and NOTICE.
//
// C-1 (round 15): autosave and crash recovery.
//
// Each running City writes its own recovery file,
// $XDG_STATE_HOME/lunduke-city-2/recovery-<time>-<pid>.cty (else
// ~/.local/state/lunduke-city-2; on Windows, %LOCALAPPDATA%\lunduke-city-2;
// on Haiku, ~/config/settings/lunduke-city-2 beside the settings),
// with a small ".info" sidecar naming the city,
// the file it came from, and when it was written. The city file is written
// by the engine's atomic save, so a crash mid-write keeps the previous
// autosave. A clean save, Discard, or a quit that answered the unsaved-city
// question removes this session's file. A crash, an OOM kill, or a logout
// (SIGTERM/SIGHUP) leaves it, and the next start offers it back.
//
// Header-only so every test that builds app_window.cpp picks it up.

#pragma once

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <direct.h>
#include <io.h>
#include <process.h>
#include <sys/stat.h>
#include <windows.h>
#else
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#ifdef __HAIKU__
#include "platform.hpp" // haiku_user_dir()
#endif

namespace city_recovery {

struct Entry {
    std::string path;        // recovery .cty
    std::string city_name;   // as shown in the title
    std::string origin;      // file the city came from, may be empty
    std::string date_text;   // in-game date, e.g. "Mar 1923"
    long long written = 0;   // wall-clock seconds of the autosave
    // The view and the NEWS log at the autosave, so Recover puts the player
    // back where they were. tile_size 0 means "not recorded" (older info).
    int tile_size = 0;
    double center_x = 0.5;
    double center_y = 0.5;
    struct News {
        std::string text;
        int tile_x = 0;
        int tile_y = 0;
        int month = 0;
        int year = 1900;
        bool has_place = false;
    };
    std::vector<News> news; // newest first
};

// A path is usable only when every existing component is a real directory
// owned by this user (no symlinks), like Paint's recovery folder.
// On Windows the folder just has to be a real directory (not a reparse point).
inline bool owned_real_dir(const std::string &path)
{
#ifdef _WIN32
    const DWORD attr = GetFileAttributesA(path.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) {
        return false;
    }
    return (attr & FILE_ATTRIBUTE_DIRECTORY) != 0 && (attr & FILE_ATTRIBUTE_REPARSE_POINT) == 0;
#else
    struct stat st;
    return lstat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode) && !S_ISLNK(st.st_mode) &&
           st.st_uid == geteuid();
#endif
}

inline std::string state_base()
{
#ifdef _WIN32
    const char *local = std::getenv("LOCALAPPDATA");
    if (local != nullptr && local[0] != '\0') {
        return local;
    }
    const char *home = std::getenv("USERPROFILE");
    if (home == nullptr || home[0] == '\0') {
        return {};
    }
    return std::string(home) + "\\AppData\\Local";
#elif defined(__HAIKU__)
    // Haiku has no XDG state directory; keep recovery files with the
    // settings (B_USER_SETTINGS_DIRECTORY).
    return haiku_user_dir(B_USER_SETTINGS_DIRECTORY);
#else
    const char *xdg = std::getenv("XDG_STATE_HOME");
    if (xdg != nullptr && xdg[0] == '/') {
        return xdg;
    }
    const char *home = std::getenv("HOME");
    if (home == nullptr || home[0] != '/') {
        return {};
    }
    return std::string(home) + "/.local/state";
#endif
}

// The recovery folder, created 0700 when missing. Empty when it cannot be
// used safely (a symlink, someone else's folder, or no home).
inline std::string dir(bool create = true)
{
    const std::string base = state_base();
    if (base.empty()) {
        return {};
    }
    const std::string out = base + "/lunduke-city-2";
    struct stat st;
#ifdef _WIN32
    if (::stat(out.c_str(), &st) != 0) {
#else
    if (lstat(out.c_str(), &st) != 0) {
#endif
        if (!create) {
            return {};
        }
        // Create the parents with the usual 0700 for a state tree.
        std::string partial;
        for (std::string::size_type i = 1; i <= base.size(); ++i) {
            const bool boundary = i == base.size() || base[i] == '/' || base[i] == '\\';
            if (boundary) {
                partial = base.substr(0, i);
#ifdef _WIN32
                if (partial.size() == 2 && partial[1] == ':') {
                    continue;
                }
                if (_mkdir(partial.c_str()) != 0 && errno != EEXIST) {
                    return {};
                }
#else
                if (::mkdir(partial.c_str(), 0700) != 0 && errno != EEXIST) {
                    return {};
                }
#endif
            }
        }
#ifdef _WIN32
        if (_mkdir(out.c_str()) != 0 && errno != EEXIST) {
            return {};
        }
#else
        if (::mkdir(out.c_str(), 0700) != 0 && errno != EEXIST) {
            return {};
        }
#endif
    }
    if (!owned_real_dir(out)) {
        return {};
    }
#ifndef _WIN32
    ::chmod(out.c_str(), 0700);
#endif
    return out;
}

inline std::string info_path(const std::string &recovery)
{
    return recovery + ".info";
}

// A fresh recovery file name for this process.
inline std::string new_recovery_path()
{
    const std::string d = dir(true);
    if (d.empty()) {
        return {};
    }
    char name[96];
#ifdef _WIN32
    std::snprintf(name, sizeof(name), "\\recovery-%lld-%d.cty", static_cast<long long>(std::time(nullptr)),
                  static_cast<int>(_getpid()));
#else
    std::snprintf(name, sizeof(name), "/recovery-%lld-%d.cty", static_cast<long long>(std::time(nullptr)),
                  static_cast<int>(::getpid()));
#endif
    return d + name;
}

inline bool is_recovery_name(const std::string &name)
{
    const std::string prefix = "recovery-";
    const std::string suffix = ".cty";
    return name.size() > prefix.size() + suffix.size() && name.compare(0, prefix.size(), prefix) == 0 &&
           name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0;
}

// Strip control characters and keep a sidecar line short.
inline std::string clean_line(const std::string &text)
{
    std::string out;
    for (const char c : text) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (u < 0x20 || u == 0x7f) {
            continue;
        }
        out.push_back(c);
    }
    if (out.size() > 4096) {
        out.resize(4096);
    }
    return out;
}

// The view and NEWS lines of an info file. Each news line is
// "news=month|year|x|y|place|text"; the text is last so it may hold '|'.
inline std::string view_and_news_lines(int tile_size, double center_x, double center_y,
                                       const std::vector<Entry::News> &news)
{
    std::string body;
    if (tile_size > 0) {
        char view[96];
        std::snprintf(view, sizeof(view), "tile=%d\ncenter=%.4f,%.4f\n", tile_size, center_x, center_y);
        body += view;
    }
    std::size_t count = 0;
    for (const Entry::News &n : news) {
        if (++count > 50) {
            break;
        }
        std::string text = clean_line(n.text);
        if (text.size() > 200) {
            text.resize(200);
        }
        body += "news=" + std::to_string(n.month) + "|" + std::to_string(n.year) + "|" + std::to_string(n.tile_x) + "|" +
                std::to_string(n.tile_y) + "|" + (n.has_place ? "1" : "0") + "|" + text + "\n";
    }
    return body;
}

inline bool parse_news_line(const std::string &value, Entry::News &out)
{
    int fields[5] = {0, 0, 0, 0, 0};
    std::size_t at = 0;
    for (int i = 0; i < 5; ++i) {
        const std::size_t bar = value.find('|', at);
        if (bar == std::string::npos || bar == at || bar - at > 11) {
            return false;
        }
        const std::string part = value.substr(at, bar - at);
        if (part.find_first_not_of("-0123456789") != std::string::npos) {
            return false;
        }
        fields[i] = std::atoi(part.c_str());
        at = bar + 1;
    }
    out.month = fields[0] >= 0 && fields[0] <= 11 ? fields[0] : 0;
    out.year = fields[1];
    out.tile_x = fields[2];
    out.tile_y = fields[3];
    out.has_place = fields[4] != 0;
    out.text = value.substr(at);
    return !out.text.empty();
}

inline bool write_info(const std::string &recovery, const std::string &city_name, const std::string &origin,
                       const std::string &date_text, int tile_size = 0, double center_x = 0.5, double center_y = 0.5,
                       const std::vector<Entry::News> &news = {})
{
    const std::string path = info_path(recovery);
    const std::string tmp = path + ".tmp";
    const std::string body = "name=" + clean_line(city_name) + "\norigin=" + clean_line(origin) +
                             "\ndate=" + clean_line(date_text) + "\nwritten=" +
                             std::to_string(static_cast<long long>(std::time(nullptr))) + "\n" +
                             view_and_news_lines(tile_size, center_x, center_y, news);
#ifdef _WIN32
    FILE *out = std::fopen(tmp.c_str(), "wb");
    if (out == nullptr) {
        return false;
    }
    const bool ok = std::fwrite(body.data(), 1, body.size(), out) == body.size();
    std::fclose(out);
    if (!ok || std::rename(tmp.c_str(), path.c_str()) != 0) {
        std::remove(tmp.c_str());
        return false;
    }
    return true;
#else
    const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) {
        return false;
    }
    const bool ok = ::write(fd, body.data(), body.size()) == static_cast<ssize_t>(body.size());
    ::close(fd);
    if (!ok || ::rename(tmp.c_str(), path.c_str()) != 0) {
        ::unlink(tmp.c_str());
        return false;
    }
    return true;
#endif
}

inline Entry read_entry(const std::string &recovery)
{
    Entry e;
    e.path = recovery;
#ifdef _WIN32
    const std::string info = info_path(recovery);
    WIN32_FILE_ATTRIBUTE_DATA info_attr;
    if (!GetFileAttributesExA(info.c_str(), GetFileExInfoStandard, &info_attr) ||
        (info_attr.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 ||
        (info_attr.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        return e;
    }
    const unsigned long long info_size =
        (static_cast<unsigned long long>(info_attr.nFileSizeHigh) << 32) | info_attr.nFileSizeLow;
    if (info_size > 32768) {
        return e;
    }
#else
    struct stat st;
    if (lstat(recovery.c_str(), &st) == 0) {
        e.written = static_cast<long long>(st.st_mtime);
    }
    struct stat ist;
    const std::string info = info_path(recovery);
    if (lstat(info.c_str(), &ist) != 0 || !S_ISREG(ist.st_mode) || ist.st_size > 32768) {
        return e;
    }
#endif
    std::ifstream in(info);
    std::string line;
    while (std::getline(in, line)) {
        const auto eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        const std::string key = line.substr(0, eq);
        const std::string value = clean_line(line.substr(eq + 1));
        if (key == "name") {
            e.city_name = value;
        } else if (key == "origin") {
            e.origin = value;
        } else if (key == "date") {
            e.date_text = value;
        } else if (key == "written") {
            e.written = std::atoll(value.c_str());
        } else if (key == "tile") {
            const int tile = std::atoi(value.c_str());
            e.tile_size = tile > 0 && tile <= 256 ? tile : 0;
        } else if (key == "center") {
            double cx = 0.5;
            double cy = 0.5;
            if (std::sscanf(value.c_str(), "%lf,%lf", &cx, &cy) == 2 && cx >= 0.0 && cx <= 1.0 && cy >= 0.0 &&
                cy <= 1.0) {
                e.center_x = cx;
                e.center_y = cy;
            }
        } else if (key == "news" && e.news.size() < 50) {
            Entry::News n;
            if (parse_news_line(value, n)) {
                e.news.push_back(n);
            }
        }
    }
    return e;
}

inline void sweep_orphan_sidecars();

// Recovery files left by other runs, newest first. own_path (this run's
// file) is never listed.
inline std::vector<Entry> list(const std::string &own_path = std::string())
{
    sweep_orphan_sidecars();
    std::vector<Entry> out;
    const std::string d = dir(false);
    if (d.empty()) {
        return out;
    }
#ifdef _WIN32
    const std::string pattern = d + "\\*";
    WIN32_FIND_DATAA found;
    HANDLE handle = FindFirstFileA(pattern.c_str(), &found);
    if (handle == INVALID_HANDLE_VALUE) {
        return out;
    }
    do {
        const std::string name = found.cFileName;
        if (!is_recovery_name(name)) {
            continue;
        }
        if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 ||
            (found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
            continue;
        }
        const std::string path = d + "\\" + name;
        if (path == own_path) {
            continue;
        }
        out.push_back(read_entry(path));
    } while (FindNextFileA(handle, &found));
    FindClose(handle);
#else
    DIR *dp = ::opendir(d.c_str());
    if (dp == nullptr) {
        return out;
    }
    while (dirent *ent = ::readdir(dp)) {
        const std::string name = ent->d_name;
        if (!is_recovery_name(name)) {
            continue;
        }
        const std::string path = d + "/" + name;
        if (path == own_path) {
            continue;
        }
        struct stat st;
        if (lstat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode) || st.st_uid != geteuid()) {
            continue;
        }
        out.push_back(read_entry(path));
    }
    ::closedir(dp);
#endif
    std::sort(out.begin(), out.end(), [](const Entry &a, const Entry &b) {
        if (a.written != b.written) {
            return a.written > b.written;
        }
        return a.path > b.path;
    });
    return out;
}

// recovery-*.cty.json is the scenario clock written beside the autosave.
inline bool is_recovery_sidecar_name(const std::string &name)
{
    const std::string suffix = ".json";
    if (name.size() <= suffix.size() || name.compare(name.size() - suffix.size(), suffix.size(), suffix) != 0) {
        return false;
    }
    return is_recovery_name(name.substr(0, name.size() - suffix.size()));
}

inline void remove(const std::string &recovery)
{
    if (recovery.empty()) {
        return;
    }
    const std::string sidecar = recovery + ".json";
#ifdef _WIN32
    DeleteFileA(recovery.c_str());
    DeleteFileA(info_path(recovery).c_str());
    DeleteFileA(sidecar.c_str());
#else
    ::unlink(recovery.c_str());
    ::unlink(info_path(recovery).c_str());
    ::unlink(sidecar.c_str());
#endif
}

// Drop scenario sidecars whose recovery city file is already gone.
inline void sweep_orphan_sidecars()
{
    const std::string d = dir(false);
    if (d.empty()) {
        return;
    }
#ifdef _WIN32
    const std::string pattern = d + "\\*";
    WIN32_FIND_DATAA found;
    HANDLE handle = FindFirstFileA(pattern.c_str(), &found);
    if (handle == INVALID_HANDLE_VALUE) {
        return;
    }
    do {
        const std::string name = found.cFileName;
        if (!is_recovery_sidecar_name(name)) {
            continue;
        }
        const std::string json_path = d + "\\" + name;
        const std::string city = json_path.substr(0, json_path.size() - 5);
        if (GetFileAttributesA(city.c_str()) != INVALID_FILE_ATTRIBUTES) {
            continue;
        }
        DeleteFileA(json_path.c_str());
    } while (FindNextFileA(handle, &found));
    FindClose(handle);
#else
    DIR *dp = ::opendir(d.c_str());
    if (dp == nullptr) {
        return;
    }
    while (dirent *ent = ::readdir(dp)) {
        const std::string name = ent->d_name;
        if (!is_recovery_sidecar_name(name)) {
            continue;
        }
        const std::string json_path = d + "/" + name;
        const std::string city = json_path.substr(0, json_path.size() - 5);
        struct stat st;
        if (lstat(city.c_str(), &st) == 0) {
            continue;
        }
        ::unlink(json_path.c_str());
    }
    ::closedir(dp);
#endif
}

// "Harbor Town (Harbor.cty), Mar 1923 - autosaved Fri 16 Oct 14:05"
inline std::string describe(const Entry &e)
{
    std::string text = e.city_name.empty() ? std::string("Unnamed city") : e.city_name;
    if (!e.origin.empty()) {
        const auto slash = e.origin.find_last_of("/\\");
        text += " (" + (slash == std::string::npos ? e.origin : e.origin.substr(slash + 1)) + ")";
    } else {
        text += " (never saved)";
    }
    if (!e.date_text.empty()) {
        text += ", " + e.date_text;
    }
    if (e.written > 0) {
        const std::time_t t = static_cast<std::time_t>(e.written);
        struct tm tmv;
#ifdef _WIN32
        const bool have_tm = localtime_s(&tmv, &t) == 0;
#else
        const bool have_tm = localtime_r(&t, &tmv) != nullptr;
#endif
        if (have_tm) {
            char buf[64];
#ifdef _WIN32
            // msvcrt's strftime has no %e (its invalid-parameter handler
            // would abort); use %d and drop the leading zero instead.
            if (std::strftime(buf, sizeof(buf), "%a %d %b %H:%M", &tmv) > 0) {
                std::string when = buf;
                const auto sp = when.find(' ');
                if (sp != std::string::npos && sp + 1 < when.size() && when[sp + 1] == '0') {
                    when.erase(sp + 1, 1);
                }
#else
            if (std::strftime(buf, sizeof(buf), "%a %e %b %H:%M", &tmv) > 0) {
                std::string when = buf;
#endif
                // %e pads a one-digit day with a space.
                const auto dbl = when.find("  ");
                if (dbl != std::string::npos) {
                    when.erase(dbl, 1);
                }
                text += " \u2014 autosaved " + when;
            }
        }
    }
    return text;
}

} // namespace city_recovery
