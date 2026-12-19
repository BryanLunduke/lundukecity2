// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Bryan Lunduke
// See COPYING and NOTICE.

#include "shell.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>

#if defined(__APPLE__)
#include <limits.h>
#include <mach-o/dyld.h>
#include <stdint.h>
#include <stdlib.h>
#endif

// On Windows this supplies WinMain and hands main() UTF-8 arguments.
#include <SDL3/SDL_main.h>

#ifdef _WIN32
#include <cstdlib>
#endif

#ifndef LUNDUKE_CITY_PACKAGE_VERSION
#define LUNDUKE_CITY_PACKAGE_VERSION "2.0.0"
#endif

int main(int argc, char **argv)
{
    // Release nov24 #19: --version and --help print and exit before any
    // window opens. Other dash arguments are still ignored.
    for (int i = 1; i < argc; ++i) {
        if (argv[i] == nullptr) {
            continue;
        }
        if (std::strcmp(argv[i], "--version") == 0 || std::strcmp(argv[i], "-V") == 0) {
            std::printf("Lunduke City 2 %s\n", LUNDUKE_CITY_PACKAGE_VERSION);
            return 0;
        }
        if (std::strcmp(argv[i], "--help") == 0 || std::strcmp(argv[i], "-h") == 0) {
            std::printf("Usage: lunduke-city-2 [OPTION] [CITY.cty]\n"
                        "Lunduke City 2, a city-building game. Opens CITY.cty when given.\n\n"
                        "  -h, --help     show this help and exit\n"
                        "  -V, --version  show the version and exit\n");
            return 0;
        }
    }
#ifdef _WIN32
    // Render text through fontconfig + the fonts shipped next to the exe
    // (etc/fonts, share/fonts) so Windows matches the Linux look and metrics.
    // Setting PANGOCAIRO_BACKEND=win32 beforehand restores native fonts.
    if (std::getenv("PANGOCAIRO_BACKEND") == nullptr) {
        _putenv_s("PANGOCAIRO_BACKEND", "fc");
    }
#endif
#if defined(__APPLE__)
    // Homebrew fontconfig looks in /opt/homebrew/etc/fonts. A self-contained
    // .app ships Contents/Resources/fonts.conf and points FONTCONFIG_FILE at
    // it so Pango can find macOS system fonts without Homebrew.
    if (std::getenv("FONTCONFIG_FILE") == nullptr) {
        char buf[4096];
        uint32_t size = static_cast<uint32_t>(sizeof(buf));
        if (_NSGetExecutablePath(buf, &size) == 0) {
            char resolved[PATH_MAX];
            const char *exe = buf;
            if (::realpath(buf, resolved) != nullptr) {
                exe = resolved;
            }
            std::string path(exe);
            const auto slash = path.find_last_of('/');
            if (slash != std::string::npos) {
                const std::string dir = path.substr(0, slash);
                const std::string suffix = "/Contents/MacOS";
                if (dir.size() >= suffix.size() &&
                    dir.compare(dir.size() - suffix.size(), suffix.size(), suffix) == 0) {
                    const std::string conf =
                        dir.substr(0, dir.size() - std::string("/MacOS").size()) + "/Resources/fonts.conf";
                    std::ifstream in(conf);
                    if (in.good()) {
                        setenv("FONTCONFIG_FILE", conf.c_str(), 0);
                    }
                }
            }
        }
    }
#endif
    return run_shell(argc, argv);
}
