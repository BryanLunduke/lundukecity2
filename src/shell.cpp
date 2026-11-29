// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Bryan Lunduke
// See COPYING and NOTICE.

#include "shell_state.hpp"
#include "layout_mode.hpp"

#include "assets.hpp"
#include "atomic_write.hpp"
#include "city_seed.hpp"
#include "controls_page.hpp"
#include "dialog_copy.hpp"
#include "messages.hpp"
#include "notice_bar.hpp"
#include "platform.hpp"
#include "save_path.hpp"
#include "scenario_scorebook.hpp"
#include "sim_pace.hpp"
#include "special_buildings.hpp"
#include "sprite_art.hpp"
#include "terrain_paint.hpp"
#include "text_edit.hpp"
#include "text_paint.hpp"
#include "theme.hpp"
#include "tile_atlas.hpp"
#include "tool_groups.hpp"
#include "tool_keys.hpp"
#include "tools.hpp"
#include "version.hpp"
#include "zoom_keys.hpp"

#include "micropolis.h"

#include <SDL3/SDL.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shlobj.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include "effects_fx.hpp"
#include "tutorial_goals.hpp"
#include "ui_sounds.hpp"

#include <iostream>
#include <sstream>
#include <string>

#ifndef _WIN32
#include <csignal>
#include <unistd.h>
#endif

namespace {

// Keeps an edge-scroll step only when the stick leans the same way.
double pad_edge_push(double step, double stick)
{
    if (step == 0.0 || stick == 0.0 || (step > 0.0) != (stick > 0.0)) {
        return 0.0;
    }
    return step;
}

#ifndef _WIN32
volatile std::sig_atomic_t g_terminate = 0;

void on_terminate(int)
{
    g_terminate = 1;
}
#endif

AccelKey accel_from_key(SDL_Keycode key)
{
    if (key >= 'a' && key <= 'z') {
        switch (key) {
        case 'n':
            return AccelKey::N;
        case 'o':
            return AccelKey::O;
        case 's':
            return AccelKey::S;
        case 'q':
            return AccelKey::Q;
        case 'p':
            return AccelKey::P;
        case 'b':
            return AccelKey::B;
        case 'g':
            return AccelKey::G;
        case 'e':
            return AccelKey::E;
        default:
            return AccelKey::Letter;
        }
    }
    switch (key) {
    case SDLK_1:
        return AccelKey::D1;
    case SDLK_2:
        return AccelKey::D2;
    case SDLK_3:
        return AccelKey::D3;
    case SDLK_EQUALS:
        return AccelKey::Equal;
    case SDLK_PLUS:
        return AccelKey::Plus;
    case SDLK_MINUS:
        return AccelKey::Minus;
    case SDLK_KP_PLUS:
        return AccelKey::KpAdd;
    case SDLK_KP_MINUS:
        return AccelKey::KpSub;
    case SDLK_F10:
        return AccelKey::F10;
    case SDLK_UP:
        return AccelKey::Up;
    case SDLK_DOWN:
        return AccelKey::Down;
    case SDLK_LEFT:
        return AccelKey::Left;
    case SDLK_RIGHT:
        return AccelKey::Right;
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
        return AccelKey::Return;
    case SDLK_ESCAPE:
        return AccelKey::Escape;
    case SDLK_SPACE:
        return AccelKey::Space;
    default:
        return AccelKey::None;
    }
}

int mods_from_sdl(SDL_Keymod mod)
{
    int mods = 0;
    if ((mod & SDL_KMOD_CTRL) != 0) {
        mods |= static_cast<int>(AccelMod::Ctrl);
    }
    if ((mod & SDL_KMOD_SHIFT) != 0) {
        mods |= static_cast<int>(AccelMod::Shift);
    }
    if ((mod & SDL_KMOD_ALT) != 0) {
        mods |= static_cast<int>(AccelMod::Alt);
    }
    return mods;
}

char letter_from_key(SDL_Keycode key)
{
    if (key >= 'a' && key <= 'z') {
        return static_cast<char>(key);
    }
    if (key >= 'A' && key <= 'Z') {
        return static_cast<char>(key - 'A' + 'a');
    }
    return 0;
}

unsigned gdk_mods(SDL_Keymod mod)
{
    unsigned out = 0;
    if ((mod & SDL_KMOD_CTRL) != 0) {
        out |= 1u << 2;
    }
    if ((mod & SDL_KMOD_ALT) != 0) {
        out |= 1u << 3;
    }
    return out;
}

unsigned gdk_key(SDL_Keycode key)
{
    switch (key) {
    case SDLK_EQUALS:
        return 0x03d;
    case SDLK_PLUS:
        return 0x02b;
    case SDLK_MINUS:
        return 0x02d;
    case SDLK_KP_PLUS:
        return 0xffab;
    case SDLK_KP_MINUS:
        return 0xffad;
    default:
        return 0;
    }
}

} // namespace

void Shell::on_file_result(const char *const *filelist)
{
    std::lock_guard<std::mutex> lock(file_mu_);
    if (file_ignore_) {
        return;
    }
    file_ready_ = true;
    if (filelist == nullptr) {
        file_state_ = 3;
        file_path_.clear();
        return;
    }
    if (filelist[0] == nullptr) {
        file_state_ = 2;
        file_path_.clear();
        return;
    }
    file_state_ = 1;
    file_path_ = filelist[0];
}

int run_shell(int argc, char **argv)
{
    Shell shell;
    return shell.run(argc, argv);
}

int Shell::run(int argc, char **argv)
{
    binds_ = default_binds();
    register_bundled_face(ui_data_file("fonts/DejaVuSerif.ttf"));
    register_bundled_face(ui_data_file("fonts/DejaVuSerif-Bold.ttf"));
    if (const char *smoke = std::getenv("LUNDUKE_CITY2_SMOKE")) {
        smoke_ = smoke[0] != '\0' && smoke[0] != '0';
    }
    if (const char *ui = std::getenv("LUNDUKE_CITY2_UI_TEST")) {
        ui_test_ = ui[0] != '\0' && ui[0] != '0';
    }
#ifdef CITY_REVIEW_CHECKS
    if (const char *review = std::getenv("LUNDUKE_CITY2_REVIEW")) {
        review_ = review[0] != '\0' && review[0] != '0';
    }
    // The self-test locks a 1280x800 window. A Deck flag or a size override
    // inherited from the environment must not change that.
    if (review_) {
#ifdef _WIN32
        _putenv_s("SteamDeck", "");
        _putenv_s("LUNDUKE_CITY2_SIZE", "");
#else
        unsetenv("SteamDeck");
        unsetenv("LUNDUKE_CITY2_SIZE");
#endif
    }
#endif
    if (const char *demo = std::getenv("LUNDUKE_CITY2_DEMO")) {
        demo_ = demo;
    }
    if (const char *shot = std::getenv("LUNDUKE_CITY2_SHOT")) {
        shot_path_ = shot;
    }
    if (const char *save = std::getenv("LUNDUKE_CITY2_SAVE")) {
        save_path_env_ = save;
    }
    for (int i = 1; i < argc; ++i) {
        if (argv[i] != nullptr && argv[i][0] != '\0' && argv[i][0] != '-') {
            pending_opens_.emplace_back(argv[i]);
        }
    }
    if (!init_video()) {
        return 1;
    }
    // Pause before the first city exists, matching the gtkmm shell. The
    // generated city starts in January 1900. Starting the clock afterwards
    // is a preference, not an edit, same as New City.
    session_.set_speed(0);
    speed_ = 0;
    session_.new_city("New City");
    session_.set_speed(0);
    apply_loaded_settings();
    bind_session();
    if (!tile_atlas().loaded() && dialog_ == Dialog::None) {
        info_title_ = "Missing game data";
        info_body_ = tile_atlas().load_error().empty() ? asset_missing_text(asset_candidates()) : tile_atlas().load_error();
        open_dialog(Dialog::Info);
    }
    load_recent();
    started_ = std::chrono::steady_clock::now();
    schedule_autosave();
    layout();
    map_.set_tile_size(opening_map_tile(handheld_, map_.tile_size()));
    center_on_fraction(0.5, 0.5);
    // Command-line opens happen before the first tick, so a brand-new city
    // has not yet become unsaved work and the file replaces it directly.
    const bool launched_with_file = !pending_opens_.empty();
    while (dialog_ == Dialog::None && !pending_opens_.empty()) {
        queued_path_ = pending_opens_.front();
        pending_opens_.erase(pending_opens_.begin());
        request_with_save(AfterSave::OpenPath);
    }
    if (smoke_ && !ui_test_ && !launched_with_file && session_.city_name() == "New City") {
        session_.load_scenario(CitySession::scenario_def(0).id);
        speed_ = session_.speed();
        center_on_fraction(0.5, 0.5);
    }
    if (ui_test_ || review_) {
        recovery_checked_ = true;
        speed_ = 0;
        session_.set_speed(0);
    }
    // The launch screen is for a player who has not already named a city
    // on the command line, and not for the scripted demo / review runs.
    const bool scripted = smoke_ || ui_test_ || review_ || !demo_.empty();
    motion_fx_ = !ui_test_ && !review_ && !smoke_ && demo_.empty();
    map_.set_effects(motion_fx_ ? effects_ : look_fx::EffectsOff);
    if (!scripted && !launched_with_file) {
        welcome_gate_ = true;
        // Offer recovery before Welcome. The gate used to keep a dialog
        // open from the first frame, so the offer waited until the player
        // had already started a city.
        recovery_checked_ = true;
        offer_recovery();
        if (dialog_ == Dialog::None) {
            open_dialog(Dialog::Welcome);
        }
    } else if (launched_with_file) {
        recovery_checked_ = true;
        if (dialog_ == Dialog::LoadError) {
            welcome_gate_ = true;
        }
    }
    if (!demo_.empty() && demo_ != "budget" && demo_ != "menu" && demo_ != "welcome" && demo_ != "scenario" &&
        demo_ != "learn" && demo_ != "learn_mid" && demo_ != "learn_win" && demo_ != "learn_picker" &&
        demo_ != "quit" && demo_ != "special" && demo_ != "gifts" && demo_ != "giftquery" && demo_ != "giftbudget" &&
        demo_ != "crime" && demo_ != "zones" && demo_ != "police" && demo_ != "graphs" && demo_ != "terrain" &&
        demo_ != "controls" && demo_ != "settings" && demo_ != "won" && demo_ != "lost" &&         demo_ != "fire" &&
        demo_ != "saveempty" && demo_ != "savefull" && demo_ != "newname" && demo_ != "about" &&
        demo_ != "howto" && demo_ != "help" && demo_ != "yearreview" && demo_ != "landmarks" &&
        demo_ != "transition") {
        int ox = 0;
        int oy = 0;
        if (session_.stamp_neighborhood(ox, oy)) {
            center_on_fraction((ox + 8.0) / CitySession::kWorldW, (oy + 8.0) / CitySession::kWorldH);
        }
    }
#ifndef _WIN32
    std::signal(SIGTERM, on_terminate);
    std::signal(SIGHUP, on_terminate);
    // A terminal Ctrl+C should autosave, the same as SIGTERM.
    std::signal(SIGINT, on_terminate);
#endif
    loop();
    shutdown();
    if ((smoke_ || ui_test_ || review_) && !ran_ok_) {
        std::cerr << smoke_error_ << "\n";
        return 2;
    }
    return 0;
}

int Shell::dp(int px) const
{
    return ui_scale::scaled_px(px, ui_scale_);
}

bool Shell::minimap_engraved_active() const
{
    // The Classic look keeps the tile-colour minimap.
    return minimap_engraved_ && tile_atlas().look() != 0;
}

int Shell::mini_pad() const
{
    return minimap_engraved_active() ? minimap_.sheet_margin() : dp(4);
}

int Shell::mini_bottom() const
{
    return mini_y_ + mini_h_ + (minimap_engraved_active() ? minimap_.sheet_below() : 0);
}

const char *Shell::ui_font() const
{
    return font_ui_.c_str();
}

const char *Shell::body_font() const
{
    return font_body_.c_str();
}

const char *Shell::title_font() const
{
    return font_title_.c_str();
}

const char *Shell::menu_font() const
{
    return font_menu_.c_str();
}

const char *Shell::bold_font() const
{
    return font_bold_.c_str();
}

void Shell::refresh_ui_scale()
{
    float display = 1.0f;
    if (window_ != nullptr) {
        const float reported = SDL_GetWindowDisplayScale(window_);
        if (reported > 0.0f) {
            display = reported;
        }
    }
    const float user = scale_env_ > 0.05f ? scale_env_ : user_scale_;
    ui_scale_ = ui_scale::resolve_ui_scale(display, user);
    font_ui_ = ui_scale::scaled_font("Sans", 13, ui_scale_);
    font_body_ = ui_scale::scaled_font("Sans", 14, ui_scale_);
    font_title_ = ui_scale::scaled_font("Sans Bold", 18, ui_scale_);
    font_menu_ = ui_scale::scaled_font("Sans", 13, ui_scale_);
    font_bold_ = ui_scale::scaled_font("Sans Bold", 13, ui_scale_);
}

int Shell::auto_scale_percent() const
{
    float display = 1.0f;
    if (window_ != nullptr) {
        const float reported = SDL_GetWindowDisplayScale(window_);
        if (reported > 0.0f) {
            display = reported;
        }
    }
    return static_cast<int>(std::lround(ui_scale::resolve_ui_scale(display, 0.0f) * 100.0f));
}

bool Shell::allow_saved_settings() const
{
    return !headless_ && !size_override_ && !smoke_ && !ui_test_ && !review_ && demo_.empty() && shot_path_.empty();
}

void Shell::load_window_settings()
{
    if (smoke_ || ui_test_ || review_ || !demo_.empty() || !shot_path_.empty() || headless_) {
        return;
    }
    const std::string dir = city_config_dir();
    if (dir.empty()) {
        return;
    }
    std::ifstream in(dir + "/settings.txt");
    if (!in) {
        return;
    }
    std::stringstream buffer;
    buffer << in.rdbuf();
    const ui_scale::StoredSettings stored = ui_scale::settings_parse(buffer.str());
    loaded_ = stored;
    user_scale_ = stored.user_scale;
    // Remember the desktop rectangle even on Deck. The window itself stays
    // fullscreen; the rectangle is written back when the session ends.
    if (stored.has_geometry && !size_override_) {
        saved_x_ = stored.x;
        saved_y_ = stored.y;
        saved_w_ = stored.w;
        saved_h_ = stored.h;
        if (!deck_) {
            want_maximized_ = stored.maximized;
        }
        has_saved_window_ = true;
    }
}

void Shell::save_window_settings()
{
    if (!allow_saved_settings() || window_ == nullptr) {
        return;
    }
    note_window_geometry();
    ui_scale::StoredSettings stored;
    stored.user_scale = user_scale_;
    stored.speed = std::max(0, std::min(3, pref_speed_ >= 0 ? pref_speed_ : speed_));
    // Sound, speed, and the auto flags are player preferences. A city file
    // has its own copies; those must not be what settings.txt stores.
    stored.sound = pref_sound_ >= 0 ? (pref_sound_ != 0 ? 1 : 0) : (session_.sound_enabled() ? 1 : 0);
    stored.volume = std::max(0, std::min(100, volume_));
    stored.auto_budget = pref_auto_budget_ >= 0 ? pref_auto_budget_ : (session_.auto_budget() ? 1 : 0);
    stored.auto_bulldoze = pref_auto_bulldoze_ >= 0 ? pref_auto_bulldoze_ : (session_.auto_bulldoze() ? 1 : 0);
    stored.disasters = pref_disasters_ >= 0 ? (pref_disasters_ != 0 ? 1 : 0) : (session_.disasters() ? 1 : 0);
    stored.auto_goto = pref_auto_goto_ >= 0 ? pref_auto_goto_ : (session_.auto_goto() ? 1 : 0);
    stored.pause_unfocused = pause_unfocused_ ? 1 : 0;
    stored.wheel_zoom = wheel_zooms_ ? 1 : 0;
    stored.screen_shake = screen_shake_ ? 1 : 0;
    // The drawn sheet may be Classic because an optional file is missing.
    // That is not the player's choice, so it is not what gets stored.
    stored.look = look_pref_.setting();
    stored.milestone_notes = milestone_notes_ ? 1 : 0;
    stored.autosave = std::max(0, autosave_seconds_);
    stored.skin = slate_ ? 0 : 1;
    stored.night = night_ ? 1 : 0;
    stored.layout = layout_mode::clamp_choice(layout_pref_);
    stored.minimap = minimap_engraved_ ? 1 : 0;
    stored.effects = look_fx::clamp_effects(effects_);
    keep_required_pad(binds_);
    stored.binds = binds_override_text(binds_);
    {
        const SDL_WindowFlags flags = SDL_GetWindowFlags(window_);
        const bool fullscreen = (flags & SDL_WINDOW_FULLSCREEN) != 0;
        const bool maximized =
            ui_scale::stored_window_maximized(fullscreen, (flags & SDL_WINDOW_MAXIMIZED) != 0, windowed_maximized_);
        ui_scale::keep_desktop_geometry(stored, loaded_, deck_, normal_valid_, normal_x_, normal_y_, normal_w_, normal_h_,
                                        deck_ ? loaded_.maximized : maximized);
    }
    const std::string dir = city_config_dir();
    if (dir.empty()) {
        return;
    }
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    write_text_atomic(dir + "/settings.txt", ui_scale::settings_text(stored));
}

void Shell::apply_loaded_settings()
{
    const ui_scale::StoredSettings &stored = loaded_;
    if (stored.speed >= 0) {
        speed_ = std::max(0, std::min(3, stored.speed));
        session_.set_speed(speed_);
    }
    if (stored.sound >= 0) {
        session_.set_sound_enabled(stored.sound != 0);
        sound_.set_muted(!session_.sound_enabled());
    }
    if (stored.volume >= 0) {
        volume_ = std::max(0, std::min(100, stored.volume));
        sound_.set_volume(static_cast<float>(volume_) / 100.0f);
    }
    if (stored.auto_budget >= 0) {
        session_.set_auto_budget(stored.auto_budget != 0);
    }
    if (stored.auto_bulldoze >= 0) {
        session_.set_auto_bulldoze(stored.auto_bulldoze != 0);
    }
    if (stored.disasters >= 0) {
        session_.set_disasters(stored.disasters != 0);
    }
    if (stored.auto_goto >= 0) {
        session_.set_auto_goto(stored.auto_goto != 0);
    }
    if (stored.pause_unfocused >= 0) {
        pause_unfocused_ = stored.pause_unfocused != 0;
    } else if (deck_) {
        // The Steam overlay and a focus loss should hold the city on a Deck
        // unless the player has chosen otherwise.
        pause_unfocused_ = true;
    }
    if (stored.wheel_zoom >= 0) {
        wheel_zooms_ = stored.wheel_zoom != 0;
    }
    if (stored.screen_shake >= 0) {
        screen_shake_ = stored.screen_shake != 0;
    }
    set_look_preference(look_from_setting(stored.look));
    if (stored.milestone_notes >= 0) {
        milestone_notes_ = stored.milestone_notes != 0;
    }
    if (stored.autosave >= 0) {
        autosave_seconds_ = stored.autosave;
    }
    if (stored.skin >= 0) {
        slate_ = stored.skin == 0;
    }
    if (stored.night >= 0) {
        night_ = stored.night != 0;
    }
    if (stored.layout >= 0) {
        layout_pref_ = layout_mode::clamp_choice(stored.layout);
    }
    if (stored.minimap >= 0) {
        minimap_engraved_ = stored.minimap != 0;
    }
    if (stored.effects >= 0) {
        effects_ = look_fx::clamp_effects(stored.effects);
    }
    apply_effects();
    map_.set_night(night_);
    if (!stored.binds.empty()) {
        binds_ = binds_from_text(stored.binds);
    }
    map_.invalidate_all();
    // These are the global preferences. A city file must not replace them.
    pref_speed_ = speed_;
    pref_disasters_ = session_.disasters() ? 1 : 0;
    pref_auto_budget_ = session_.auto_budget() ? 1 : 0;
    pref_auto_bulldoze_ = session_.auto_bulldoze() ? 1 : 0;
    pref_auto_goto_ = session_.auto_goto() ? 1 : 0;
    pref_sound_ = session_.sound_enabled() ? 1 : 0;
    session_.accept_preferences();
}

void Shell::set_look_preference(Look look)
{
    const int which = look_to_setting(ui_scale::offered_look(look));
    const int before = drawn_look_;
    look_pref_.look = which;
    tile_atlas().set_look(which);
    drawn_look_ = tile_atlas().look();
    if (look_change_fades(look_live_, before, drawn_look_)) {
        map_.invalidate_all();
        begin_scene_fade();
    }
    look_live_ = true;
}

void Shell::clear_transient_message()
{
    if (notice_sticky_) {
        return;
    }
    shown_message_.clear();
    query_pinned_ = false;
    hint_until_ = std::chrono::steady_clock::now();
}

void Shell::note_background_hold()
{
    const bool hold = window_suspended_ || (unfocused_ && pause_unfocused_);
    if (hold) {
        if (!background_held_ && speed_ > 0) {
            background_speed_ = speed_;
            background_held_ = true;
            // Stay paused without set_speed(0), which would store Pause as
            // the preference. The resume below goes through set_speed.
            speed_ = 0;
            session_.set_speed(0);
            if (unfocused_ && pause_unfocused_ && !notice_sticky_) {
                shown_message_ = "Paused because the window is not focused.";
                shown_message_serial_ = session_.message_serial();
                hint_until_ = std::chrono::steady_clock::now() + std::chrono::seconds(6);
            }
        }
        return;
    }
    if (!background_held_) {
        return;
    }
    const bool told = shown_message_ == "Paused because the window is not focused.";
    background_held_ = false;
    const int resume = background_speed_;
    background_speed_ = 0;
    const int keep_speed = pref_speed_;
    set_speed(resume);
    if (told && resume > 0 && !notice_sticky_) {
        shown_message_ = "Window focused. Resumed.";
        shown_message_serial_ = session_.message_serial();
        hint_until_ = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    }
    // A covered load resumes at the city's speed. That is this session's
    // clock. The preference written to settings.txt stays the player's.
    if (keep_speed >= 0) {
        pref_speed_ = keep_speed;
    }
}

void Shell::release_occlusion()
{
    if (!window_suspended_) {
        return;
    }
    // Some desktops send occlusion and never an expose. Input means the
    // window is in front of the player again.
    window_suspended_ = false;
    window_exposed_ = true;
    note_background_hold();
}

void Shell::adopt_loaded_speed(int loaded)
{
    if (loaded < 0) {
        loaded = 0;
    }
    if (loaded > 3) {
        loaded = 3;
    }
    if (background_held_) {
        // Resume should run the speed this load established, not the speed
        // that was current when the window was covered.
        background_speed_ = loaded;
        speed_ = 0;
        session_.set_speed(0);
        return;
    }
    speed_ = loaded;
    session_.set_speed(loaded);
}

void Shell::restore_play_preferences()
{
    if (pref_speed_ >= 0) {
        if (background_held_) {
            background_speed_ = pref_speed_;
            speed_ = 0;
            session_.set_speed(0);
        } else {
            session_.set_speed(pref_speed_);
            speed_ = session_.speed();
        }
    }
    if (pref_disasters_ >= 0) {
        session_.set_disasters(pref_disasters_ != 0);
    }
    if (pref_auto_budget_ >= 0) {
        session_.set_auto_budget(pref_auto_budget_ != 0);
    }
    if (pref_auto_bulldoze_ >= 0) {
        session_.set_auto_bulldoze(pref_auto_bulldoze_ != 0);
    }
    if (pref_auto_goto_ >= 0) {
        session_.set_auto_goto(pref_auto_goto_ != 0);
    }
    if (pref_sound_ >= 0) {
        session_.set_sound_enabled(pref_sound_ != 0);
        sound_.set_muted(pref_sound_ == 0);
    }
    session_.accept_preferences();
}

void Shell::note_keyboard_input()
{
    gamepad_nav_ = false;
    touch_used_ = false;
    keyboard_seen_ = true;
    sync_pointer_cursor();
}

void Shell::note_background_write_failed(const char *text)
{
    if (text == nullptr || text[0] == '\0') {
        return;
    }
    // The same failure does not restart the clock. A later, different failure
    // does. Esc, B, a click, or the timeout clears it. The message line stays
    // free for hints.
    if (notice_sticky_ && notice_text_ == text) {
        return;
    }
    notice_sticky_ = true;
    autosave_warned_ = true;
    notice_text_ = text;
    notice_until_ = std::chrono::steady_clock::now() + std::chrono::seconds(20);
}

void Shell::dismiss_background_notice()
{
    if (!notice_sticky_) {
        return;
    }
    notice_sticky_ = false;
    autosave_warned_ = false;
    notice_text_.clear();
    notice_bar_x_ = -1;
    notice_bar_y_ = -1;
    notice_bar_w_ = 0;
    notice_bar_h_ = 0;
}

void Shell::note_window_geometry()
{
    if (window_ == nullptr) {
        return;
    }
    const SDL_WindowFlags flags = SDL_GetWindowFlags(window_);
    const bool fullscreen = (flags & SDL_WINDOW_FULLSCREEN) != 0;
    const bool maximized = (flags & SDL_WINDOW_MAXIMIZED) != 0;
    if (!fullscreen) {
        windowed_maximized_ = maximized;
    }
    if (fullscreen || maximized) {
        return;
    }
    int ww = 0;
    int hh = 0;
    int x = 0;
    int y = 0;
    SDL_GetWindowSize(window_, &ww, &hh);
    SDL_GetWindowPosition(window_, &x, &y);
    int pixel_w = 0;
    int pixel_h = 0;
    SDL_GetWindowSizeInPixels(window_, &pixel_w, &pixel_h);
    // A screen-sized drawable during the restore must not change the density.
    if (!restoring_windowed_ && ww >= 320 && pixel_w >= 320) {
        windowed_density_ = static_cast<float>(pixel_w) / static_cast<float>(ww);
        if (!(windowed_density_ > 0.0f)) {
            windowed_density_ = 1.0f;
        }
    }
    if (restoring_windowed_) {
        // The window manager may report the fullscreen size, or the screen
        // origin, for one event after leaving fullscreen. Keep the windowed
        // rectangle, including where it was.
        if (std::abs(ww - normal_w_) > 48 || std::abs(hh - normal_h_) > 48 ||
            fullscreen_exit_position_is_spurious(x, y, normal_x_, normal_y_)) {
            return;
        }
        restoring_windowed_ = false;
    }
    int keep_x = normal_x_;
    int keep_y = normal_y_;
    int keep_w = normal_w_;
    int keep_h = normal_h_;
    bool valid = false;
    ui_scale::choose_stored_window(false, normal_valid_, normal_x_, normal_y_, normal_w_, normal_h_, x, y, ww, hh, keep_x,
                                   keep_y, keep_w, keep_h, valid);
    if (valid) {
        normal_x_ = keep_x;
        normal_y_ = keep_y;
        normal_w_ = keep_w;
        normal_h_ = keep_h;
        normal_valid_ = true;
    }
}

bool Shell::init_video()
{
#ifdef _WIN32
    SetCurrentProcessExplicitAppUserModelID(L"Lunduke.LundukeCity2");
#endif
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
    // The game draws its own keyboard for a Deck, a pad, and a touchscreen.
    // Leaving SDL's screen keyboard on asks Steam to open a second one.
    SDL_SetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD, "0");
    // Audio is optional. SDL_Init fails the whole call when any requested
    // subsystem fails, and a machine with no playback device (the argv_open
    // test, and a sniper session without a dummy driver) must still open.
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD | SDL_INIT_EVENTS)) {
        std::cerr << "SDL_Init failed: " << SDL_GetError() << "\n";
        return false;
    }
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        SDL_ClearError();
    }
    deck_ = steam_deck_environment();
    if (const char *hint = SDL_GetHint("SteamDeck")) {
        if (hint[0] == '1') {
            deck_ = true;
        }
    }
    const char *driver = SDL_GetCurrentVideoDriver();
    headless_ = driver != nullptr && (std::strcmp(driver, "dummy") == 0 || std::strcmp(driver, "offscreen") == 0);
    if (const char *scale = std::getenv("LUNDUKE_CITY2_SCALE")) {
        char *end = nullptr;
        const float parsed = std::strtof(scale, &end);
        if (end != scale && parsed > 0.0f) {
            scale_env_ = parsed;
        }
    }
    int size_w = 0;
    int size_h = 0;
    if (const char *size = std::getenv("LUNDUKE_CITY2_SIZE")) {
        int parsed_w = 0;
        int parsed_h = 0;
        char sep = 0;
        if (std::sscanf(size, "%d%c%d", &parsed_w, &sep, &parsed_h) == 3 && (sep == 'x' || sep == 'X') && parsed_w >= 320 &&
            parsed_h >= 240) {
            size_w = parsed_w;
            size_h = parsed_h;
            size_override_ = true;
        }
    }
    load_window_settings();
    int req_w = 1280;
    int req_h = 800;
    int req_x = 0;
    int req_y = 0;
    bool place = false;
    SDL_Rect usable{};
    const SDL_DisplayID display = SDL_GetPrimaryDisplay();
    const bool have_bounds = display != 0 && SDL_GetDisplayUsableBounds(display, &usable);
    if (size_override_) {
        req_w = size_w;
        req_h = size_h;
    } else if (headless_) {
        req_w = 1280;
        req_h = 800;
    } else if (have_bounds && has_saved_window_ && !deck_) {
        const ui_scale::Placement saved =
            ui_scale::clamp_saved_window(saved_x_, saved_y_, saved_w_, saved_h_, usable.x, usable.y, usable.w, usable.h);
        req_w = saved.w;
        req_h = saved.h;
        req_x = saved.x;
        req_y = saved.y;
        place = true;
    } else if (have_bounds && !deck_) {
        const ui_scale::Placement fitted = ui_scale::fit_default_window(1280, 800, usable.x, usable.y, usable.w, usable.h);
        req_w = fitted.w;
        req_h = fitted.h;
        req_x = fitted.x;
        req_y = fitted.y;
        place = true;
    } else if (have_bounds && deck_) {
        req_w = std::max(640, usable.w);
        req_h = std::max(480, usable.h);
    }
    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE;
    if (!headless_) {
        flags |= SDL_WINDOW_HIGH_PIXEL_DENSITY;
    }
    window_ = SDL_CreateWindow(kProductName, req_w, req_h, flags);
    if (window_ == nullptr) {
        std::cerr << "SDL_CreateWindow failed: " << SDL_GetError() << "\n";
        return false;
    }
    {
        const std::string icon_path = ui_data_file("icons/hicolor/64x64/apps/lunduke-city.png");
        if (!icon_path.empty()) {
            cairo_surface_t *png = cairo_image_surface_create_from_png(icon_path.c_str());
            if (cairo_surface_status(png) == CAIRO_STATUS_SUCCESS &&
                cairo_image_surface_get_format(png) == CAIRO_FORMAT_ARGB32) {
                const int iw = cairo_image_surface_get_width(png);
                const int ih = cairo_image_surface_get_height(png);
                SDL_Surface *icon = SDL_CreateSurface(iw, ih, SDL_PIXELFORMAT_ARGB8888);
                if (icon != nullptr) {
                    const int src_stride = cairo_image_surface_get_stride(png);
                    const unsigned char *src = cairo_image_surface_get_data(png);
                    SDL_LockSurface(icon);
                    auto *dst = static_cast<unsigned char *>(icon->pixels);
                    for (int y = 0; y < ih; ++y) {
                        std::memcpy(dst + y * icon->pitch, src + y * src_stride, static_cast<std::size_t>(iw * 4));
                    }
                    SDL_UnlockSurface(icon);
                    SDL_SetWindowIcon(window_, icon);
                    SDL_DestroySurface(icon);
                }
            }
            cairo_surface_destroy(png);
        }
    }
    int min_w = 960;
    int min_h = 600;
    ui_scale::window_minimum(have_bounds ? usable.w : 0, have_bounds ? usable.h : 0, min_w, min_h);
    SDL_SetWindowMinimumSize(window_, min_w, min_h);
    if (place) {
        SDL_SetWindowPosition(window_, req_x, req_y);
    }
    normal_x_ = req_x;
    normal_y_ = req_y;
    normal_w_ = req_w;
    normal_h_ = req_h;
    normal_valid_ = true;
    // A requested size (the screenshot and test harness) stays that size.
    // A Deck session otherwise fills the display.
    if (deck_ && !size_override_) {
        SDL_SetWindowFullscreen(window_, true);
    } else if (want_maximized_) {
        SDL_MaximizeWindow(window_);
    }
    refresh_ui_scale();
    renderer_ = SDL_CreateRenderer(window_, nullptr);
    if (renderer_ == nullptr) {
        std::cerr << "SDL_CreateRenderer failed: " << SDL_GetError() << "\n";
        return false;
    }
    SDL_SetRenderVSync(renderer_, 1);
    sync_title();
    return true;
}

void Shell::demo_place_gifts(bool query_one)
{
    session_.set_disasters(false);
    session_.set_auto_bulldoze(true);
    set_speed(0);
    // The original three. Mayor's House, Casino, and Amusement Park have
    // their own shot (DEMO=landmarks) because of the town gate and the cap.
    const int want = query_one ? 1 : 3;
    int placed_x[8] = {};
    int placed_y[8] = {};
    int placed = 0;
    // Prefer one horizontal row so a single frame shows every building.
    // Centers five tiles apart keep the 3x3 footprints from touching.
    const int gap = 5;
    const int bulldozer = tool_by_index(0)->engine_id;
    for (int y = 3; y < CitySession::kWorldH - 3 && placed < want; ++y) {
        const int x_limit = CitySession::kWorldW - 3 - gap * (want - 1);
        for (int x = 3; x < x_limit && placed < want; ++x) {
            placed = 0;
            for (int i = 0; i < want; ++i) {
                if (!session_.place_special(i, x + i * gap, y)) {
                    break;
                }
                placed_x[i] = x + i * gap;
                placed_y[i] = y;
                placed = i + 1;
            }
            if (placed == want) {
                break;
            }
            for (int i = 0; i < placed; ++i) {
                session_.use_tool(bulldozer, placed_x[i], placed_y[i]);
            }
            placed = 0;
        }
    }
    if (placed < want) {
        placed = 0;
        for (int y = 2; y < CitySession::kWorldH - 2 && placed < want; ++y) {
            for (int x = 2; x < CitySession::kWorldW - 2 && placed < want; ++x) {
                bool too_close = false;
                for (int i = 0; i < placed; ++i) {
                    int dx = x - placed_x[i];
                    int dy = y - placed_y[i];
                    if (dx < 0) {
                        dx = -dx;
                    }
                    if (dy < 0) {
                        dy = -dy;
                    }
                    if ((dx > dy ? dx : dy) < 4) {
                        too_close = true;
                    }
                }
                if (too_close || !session_.place_special(placed, x, y)) {
                    continue;
                }
                placed_x[placed] = x;
                placed_y[placed] = y;
                ++placed;
            }
        }
    }
    if (placed < 1) {
        return;
    }
    map_.set_tile_size(48);
    const int mid = placed / 2;
    center_on_fraction((placed_x[mid] + 0.5) / CitySession::kWorldW, (placed_y[mid] + 0.5) / CitySession::kWorldH);
    if (query_one) {
        pointer_x_ = view_x_ + view_w_ / 2.0;
        pointer_y_ = view_y_ + view_h_ / 2.0;
        session_.use_tool(tool_by_index(kToolCount - 1)->engine_id, placed_x[0], placed_y[0]);
    }
}

void Shell::bind_session()
{
    map_.set_session(&session_);
    minimap_.set_session(&session_);
    demand_.set_session(&session_);
    overlay_.set_session(&session_);
    select_tool(kDefaultToolIndex);
    map_.on_tool_down = [this](int x, int y) {
        if (terrain_edit_) {
            terrain_history_.begin_stroke();
            paint_terrain_line(x, y, x, y);
            return;
        }
        // Review nov24 #5: the desktop tutorial hint stays while the player
        // follows it; other goal banners still step aside for the map.
        if (handheld_ || session_.scenario_id() != SC_LEARN_TO_PLAY) {
            goal_dismissed_ = true;
        }
        const ToolDef *tool = tool_by_index(tool_index_);
        const int fixed = tool_fixed_special(tool);
        if (fixed >= 0) {
            // A special button (Data Center, Micro nuclear, a landmark) is
            // the building it places.
            session_.place_special(fixed, x, y);
            return;
        }
        if (tool->engine_id == kSpecialEngineId) {
            return;
        }
        bulldoze_drag_noted_ = false;
        if (tool->engine_id == TOOL_BULLDOZER && !session_.bulldoze_blocked(x, y)) {
            // (Inside the Autonomous Zone use_tool refuses with its notice;
            // no point asking first.)
            std::string name;
            const int worth = session_.bulldoze_worth(x, y, &name);
            if (worth >= CitySession::kBulldozeConfirmCost) {
                // A5: one click used to clear a $400+ building for $1 with no
                // undo. Ask first; the drag that began here does nothing.
                bulldoze_x_ = x;
                bulldoze_y_ = y;
                bulldoze_cost_ = worth;
                bulldoze_name_ = name;
                map_.release();
                open_dialog(Dialog::BulldozeConfirm);
                return;
            }
        }
        session_.use_tool(tool->engine_id, x, y);
    };
    map_.on_tool_drag = [this](int x0, int y0, int x1, int y1) {
        if (terrain_edit_) {
            paint_terrain_line(x0, y0, x1, y1);
            return;
        }
        const ToolDef *tool = tool_by_index(tool_index_);
        if (tool->engine_id == kSpecialEngineId) {
            return;
        }
        if (tool->engine_id == TOOL_BULLDOZER) {
            // A bulldozer drag skips $400+ buildings; they need a click and a yes.
            const int steps = std::max(std::abs(x1 - x0), std::abs(y1 - y0));
            for (int i = 0; i <= steps; ++i) {
                const int tx = steps == 0 ? x1 : x0 + (x1 - x0) * i / steps;
                const int ty = steps == 0 ? y1 : y0 + (y1 - y0) * i / steps;
                std::string name;
                if (session_.bulldoze_worth(tx, ty, &name) >= CitySession::kBulldozeConfirmCost) {
                    if (!bulldoze_drag_noted_) {
                        bulldoze_drag_noted_ = true;
                        session_.tell("Click the " + name + " to bulldoze it");
                    }
                    return;
                }
            }
        }
        session_.drag_tool(tool->engine_id, x0, y0, x1, y1);
    };
    palette_.on_selected = [this](int index) { select_tool(index); };
    minimap_.set_viewport_provider([this](double &fx, double &fy, double &fw, double &fh) {
        map_viewport_fraction(scroll_x_, scroll_y_, map_.pixel_width(), map_.pixel_height(), view_w_, view_h_, fx, fy, fw,
                              fh);
    });
    minimap_.on_jump = [this](double fx, double fy) { center_on_fraction(fx, fy); };
    session_.set_listener([this] { note_message(); });
}

void Shell::shutdown()
{
    // The mixer thread uses SDL audio. Join it before SDL_Quit.
    sound_.shutdown();
    sprite_art_shutdown();
    if (terrain_preview_ != nullptr) {
        cairo_surface_destroy(terrain_preview_);
        terrain_preview_ = nullptr;
    }
    save_window_settings();
    release_text_cache();
    release_fontconfig();
    if (frame_surface_ != nullptr) {
        cairo_surface_destroy(frame_surface_);
        frame_surface_ = nullptr;
    }
    {
        const bool listed = std::find(pads_.begin(), pads_.end(), pad_) != pads_.end();
        if (pad_ != nullptr && !listed) {
            SDL_CloseGamepad(pad_);
        }
        for (SDL_Gamepad *pad : pads_) {
            if (pad != nullptr) {
                SDL_CloseGamepad(pad);
            }
        }
        pads_.clear();
        pad_ = nullptr;
    }
    if (texture_ != nullptr) {
        SDL_DestroyTexture(texture_);
        texture_ = nullptr;
    }
    if (renderer_ != nullptr) {
        SDL_DestroyRenderer(renderer_);
        renderer_ = nullptr;
    }
    if (window_ != nullptr) {
        SDL_DestroyWindow(window_);
        window_ = nullptr;
    }
    SDL_Quit();
}

std::string Shell::visual_stamp() const
{
    const auto now = std::chrono::steady_clock::now();
    const bool hint_visible = !shown_message_.empty() && hint_until_ > now;
    std::ostringstream out;
    out << win_w_ << 'x' << win_h_ << ' ' << ui_scale_ << ' ' << static_cast<int>(dialog_) << ' ' << new_page_ << ' '
        << list_index_ << ' ' << list_scroll_ << ' ' << scenario_index_ << ' ' << focus_id_ << ' ' << hover_id_ << ' '
        << menu_.open_menu << ' ' << menu_.cursor << ' ' << menu_.recent_open << ' ' << menu_.recent_cursor << ' '
        << menu_.alt_shown << ' ' << scroll_x_ << ' ' << scroll_y_ << ' ' << map_.tile_size() << ' ' << tool_index_ << ' '
        << speed_ << ' ' << volume_ << ' ' << scale_percent_ << ' ' << pause_unfocused_ << ' ' << slate_ << night_
        << layout_pref_ << handheld_ << effects_ << ' ' << session_.map_serial()
        // The terrain editor paints its own session: an undo (a key, no
        // pointer motion) or a piece or brush key has to repaint too.
        << ' ' << terrain_edit_ << ' ' << terrain_piece_ << ' ' << terrain_brush_ << ' '
        << (terrain_session_ != nullptr ? terrain_session_->map_serial() : 0u)
        << ' ' << session_.funds() << ' ' << session_.city_name() << ' '
        << session_.date_text() << ' ' << session_.scenario_years_left() << ' ' << session_.scenario_progress() << ' '
        << session_.message_serial() << ' ' << session_.message() << ' ' << welcome_gate_ << ' ' << shown_message_ << ' '
        << hint_visible << ' ' << query_pinned_ << ' ' << gamepad_nav_ << ' ' << cursor_x_ << ' ' << cursor_y_ << ' '
        << pointer_x_ << ' ' << pointer_y_ << ' ' << field_a_ << ' ' << field_b_ << ' ' << field_caret_ << ' ' << field_anchor_
        << ' ' << dialog_error_ << ' ' << dialog_note_ok_ << ' '
        << info_title_ << ' ' << info_body_ << ' ' << tax_ << ' ' << road_ << ' ' << police_ << ' ' << fire_ << ' '
        << graphs_long_ << ' ' << budget_is_tax_ << ' ' << files_dir_ << ' ' << osk_shift_ << ' ' << quake_strength_ << ' '
        << static_cast<int>(files_.size()) << ' ' << overlay_on_ << ' ' << controls_page_ << ' ' << controls_scroll_ << ' ' << license_scroll_
        << ' ' << static_cast<int>(menu_scroll_) << ' ' << menu_edge_dir_
        << ' ' << new_level_ << ' ' << new_island_ << ' ' << new_rivers_ << ' ' << new_lakes_ << ' ' << new_trees_
        << ' ' << drawn_look_ << ' ' << anim_epoch_ << ' ' << autosave_seconds_ << ' ' << notice_sticky_ << ' '
        << notice_text_ << ' ' << bind_listen_ << ' ' << wheel_zooms_
        // B1: the toolbar hint appears after a 350 ms hover; repaint then.
        << ' ' << palette_.hover() << ' ' << (palette_.hover_ms() >= 350);
    for (int i = 0; i < KeyActCount; ++i) {
        out << ' ' << binds_.key[i];
    }
    for (int i = 0; i < PadActCount; ++i) {
        out << ' ' << binds_.pad[i];
    }
    return out.str();
}

void Shell::note_animation()
{
    if (speed_ <= 0 || dialog_pauses()) {
        return;
    }
    const unsigned tiles = session_.tile_sample();
    const unsigned sprites = session_.sprite_sample();
    if (!samples_ready_) {
        tile_sample_ = tiles;
        sprite_sample_ = sprites;
        samples_ready_ = true;
        return;
    }
    bool bump = sprites != sprite_sample_;
    if (tiles != tile_sample_) {
        // Fast keeps every animated slice. Slow and Medium paint fewer of them.
        const int stride = speed_ >= 3 ? 1 : speed_ == 2 ? 2 : 4;
        if ((anim_slice_ % stride) == 0) {
            bump = true;
        }
        ++anim_slice_;
    }
    tile_sample_ = tiles;
    sprite_sample_ = sprites;
    if (bump) {
        ++anim_epoch_;
    }
}

void Shell::open_gamepad_id(SDL_JoystickID id, bool make_active)
{
    if (id == 0) {
        return;
    }
    for (SDL_Gamepad *have : pads_) {
        if (have != nullptr && SDL_GetGamepadID(have) == id) {
            if (make_active) {
                pad_ = have;
                gamepad_nav_ = true;
            }
            return;
        }
    }
    SDL_Gamepad *opened = SDL_OpenGamepad(id);
    if (opened == nullptr) {
        return;
    }
    pads_.push_back(opened);
    const bool took_over = pad_ == nullptr;
    if (make_active || pad_ == nullptr) {
        pad_ = opened;
    }
    if (took_over) {
        note_controller_connected();
    }
}

redraw::Reasons Shell::redraw_reasons() const
{
    redraw::Reasons reasons;
    reasons.forced = !presented_ || ui_test_ || smoke_ || !demo_.empty() || !shot_path_.empty();
    // A running city used to repaint the whole window on every sim slice.
    // Tile animation and sprites request a frame through the stamp instead.
    reasons.sim_running = false;
    reasons.quake = quake_strength_ > 0;
    reasons.navigating = pointer_down_ || pad_dragging_ || map_dpad_repeating() || std::fabs(stick_x_) > 0.05f ||
                         std::fabs(stick_y_) > 0.05f || std::fabs(pan_x_) > 0.05f || std::fabs(pan_y_) > 0.05f;
    reasons.blink = blink_drew_;
    reasons.stamp_changed = visual_stamp() != visual_stamp_;
    reasons.exposed = window_exposed_;
    reasons.motion = scene_fade_.active() || dialog_anim_ms_ >= 0 || reveal_ms_ >= 0 || event_pan_on_ || marker_on_ || year_stamp_.visible() ||
                     puff_on_ || pop_on_ || flash_on_ || ceremony_ms_ >= 0 || weather_frame_due() || welcome_frame_due() || map_.fx_frame_due() || map_.ui_animating() ||
                     funds_tick_.active() || demand_tick_.active();
    return reasons;
}

void Shell::loop()
{
    bool running = true;
    Uint64 last = SDL_GetTicks();
    int sim_acc = 0;
    while (running && !quitting_) {
#ifndef _WIN32
        if (g_terminate) {
            autosave(true);
            std::_Exit(0);
        }
#endif
        const bool spin = ui_test_ || smoke_ || review_ || !demo_.empty() || !shot_path_.empty();
        const bool moving = pad_dragging_ || pointer_down_ || map_dpad_repeating() || std::fabs(stick_x_) > 0.05f ||
                            std::fabs(stick_y_) > 0.05f || std::fabs(pan_x_) > 0.05f || std::fabs(pan_y_) > 0.05f;
        const bool animate = (speed_ > 0 && !dialog_pauses()) || quake_strength_ > 0 || moving;
        SDL_Event event;
        // A paused city waits for input. A running city sleeps until the
        // next sim or blink deadline (capped near 60 Hz while the pointer
        // or the earthquake is moving) so the loop does not spin. A
        // minimized or occluded window waits longer and skips painting.
        if (!spin && presented_) {
            int timeout = 16;
            if (window_suspended_) {
                timeout = 200;
            } else if (!animate) {
                timeout = 500;
                const auto now_wait = std::chrono::steady_clock::now();
                if (hint_until_ > now_wait) {
                    const int ms = static_cast<int>(
                        std::chrono::duration_cast<std::chrono::milliseconds>(hint_until_ - now_wait).count());
                    timeout = std::max(1, std::min(timeout, ms));
                }
                timeout = std::max(1, std::min(timeout, toast_wake_ms(now_wait)));
                if (palette_.hover() >= 0 && palette_.hover_ms() < 350) {
                    // Wake when the hovered button's hint is due (B1).
                    timeout = std::max(1, std::min(timeout, 360 - palette_.hover_ms()));
                }
                if (notice_sticky_ && notice_until_ > now_wait) {
                    const int ms = static_cast<int>(
                        std::chrono::duration_cast<std::chrono::milliseconds>(notice_until_ - now_wait).count());
                    timeout = std::max(1, std::min(timeout, ms));
                }
                if (next_autosave_ <= now_wait) {
                    timeout = 1;
                } else {
                    const int ms = static_cast<int>(
                        std::chrono::duration_cast<std::chrono::milliseconds>(next_autosave_ - now_wait).count());
                    timeout = std::max(1, std::min(timeout, ms));
                }
            } else if (!moving && quake_strength_ <= 0) {
                const int until_sim = std::max(1, 100 - sim_acc);
                const int until_blink = std::max(1, map_.blink_remaining_ms());
                timeout = std::max(1, std::min(until_sim, until_blink));
                if (weather_live_ || welcome_live_ || map_.fx_fast()) {
                    // Rain, snow and the disaster particles step at 20 Hz.
                    timeout = std::min(timeout, 50);
                }
            }
            if (dialog_ == Dialog::FileWait) {
                timeout = std::min(timeout, 30);
            }
            if (scene_fade_.active() || dialog_anim_ms_ >= 0 || reveal_ms_ >= 0 || event_pan_on_ || marker_on_ || year_stamp_.visible() ||
                puff_on_ || pop_on_ || flash_on_ || ceremony_ms_ >= 0 || map_.ui_animating() || funds_tick_.active() ||
                demand_tick_.active()) {
                timeout = std::min(timeout, 16);
            }
            if (menu_.open() && menu_edge_dir_ != 0) {
                timeout = std::min(timeout, 40);
            }
            if (SDL_WaitEventTimeout(&event, timeout)) {
                if (event.type == SDL_EVENT_QUIT) {
                    request_with_save(AfterSave::Quit);
                } else {
                    handle_event(event);
                }
            }
        }
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) {
                request_with_save(AfterSave::Quit);
            } else {
                handle_event(event);
            }
        }
        const Uint64 now = SDL_GetTicks();
        int elapsed = static_cast<int>(now - last);
        if (elapsed < 0) {
            elapsed = 0;
        }
        if (elapsed > 2000) {
            elapsed = 2000;
        }
        last = now;
        if (scene_fade_.active()) {
            scene_fade_.advance(elapsed);
        }
        // Simulation does not fast-forward through a long idle sleep. The
        // blink clock does, or a paused city would flash late.
        // Keep up to half a second. Fast runs several phases per slice so a
        // year does not take minutes. See sim_pace.hpp.
        sim_acc += std::min(elapsed, 500);
        // Tile blink (unpowered zones, and any frame the blink clock would
        // redraw) stays still while the city is paused, including under a
        // dialog. A burning city used to keep repainting.
        blink_drew_ = false;
        if (speed_ > 0 && !dialog_pauses()) {
            blink_drew_ = map_.tick(elapsed);
        }
        map_.advance_fx(elapsed, speed_ > 0 && !dialog_pauses(), speed_);
        // A dialog or menu that opened mid-drag (a key, a notice) ends it.
        if (mini_drag_ && (dialog_ != Dialog::None || menu_.open())) {
            end_mini_drag();
        }
        map_.advance_ui(elapsed);
        welcome_ms_ = (welcome_ms_ + std::max(0, std::min(elapsed, 500))) % 7200000;
        palette_.advance(elapsed);
        if (hover_id_ != tracked_hover_) {
            tracked_hover_ = hover_id_;
            hover_edge_ms_ = 0;
        } else {
            hover_edge_ms_ += elapsed;
            if (hover_edge_ms_ > 200) {
                hover_edge_ms_ = 200;
            }
        }
        if (receipt_on_) {
            receipt_age_ += elapsed;
            if (receipt_age_ >= receipt_life_) {
                receipt_on_ = false;
            }
        }
        {
            int hx = 0;
            int hy = 0;
            if (map_.hover_tile(hx, hy) && hx == dwell_x_ && hy == dwell_y_) {
                dwell_ms_ += elapsed;
                if (dwell_ms_ > 4000) {
                    dwell_ms_ = 4000;
                }
            } else if (map_.hover_tile(hx, hy)) {
                dwell_x_ = hx;
                dwell_y_ = hy;
                dwell_ms_ = 0;
            }
        }
        if (ceremony_ms_ >= 0) {
            ceremony_ms_ += elapsed;
            if (ceremony_ms_ >= effects_fx::kCeremonyMs) {
                ceremony_ms_ = -1;
            }
        }
        if (card_id_ >= 0 && dialog_ == Dialog::None && !map_.dragging()) {
            card_ms_ += elapsed;
            if (card_ms_ > 3200) {
                card_id_ = -1;
                card_ms_ = 0;
            }
        }
        if (card_id_ < 0 && !card_queue_.empty() && dialog_ == Dialog::None && !map_.dragging() && !pointer_down_) {
            card_id_ = card_queue_.front();
            card_queue_.erase(card_queue_.begin());
            card_ms_ = 0;
            ceremony_won_ = false;
            ceremony_ms_ = motion_on() && effects_fx::ceremony_for_milestone(card_id_, civic::Town, civic::Megalopolis) ? 0 : -1;
            play_cue(card_id_ >= civic::Town && card_id_ <= civic::Megalopolis ? ui_sounds::Milestone
                                                                               : ui_sounds::Toast);
        }
        absorb_placement_note();
        while (sim_acc >= 100) {
            sim_acc -= 100;
            const int bursts = sim_bursts_for_speed(speed_);
            for (int burst = 0; burst < bursts; ++burst) {
                tick_sim(100);
            }
        }
        note_animation();
        const auto wall = std::chrono::steady_clock::now();
        if (notice_sticky_ && wall >= notice_until_) {
            dismiss_background_notice();
        }
        if (autosave_seconds_ > 0 && wall >= next_autosave_) {
            autosave(false);
            schedule_autosave();
        }
        if (!recovery_checked_ && !city_chosen_ && pending_opens_.empty() && demo_.empty() && !smoke_ &&
            wall >= started_ + std::chrono::milliseconds(450) && dialog_ == Dialog::None) {
            recovery_checked_ = true;
            offer_recovery();
        }
        if (dialog_ == Dialog::None && !pending_opens_.empty()) {
            queued_path_ = pending_opens_.front();
            pending_opens_.erase(pending_opens_.begin());
            request_with_save(AfterSave::OpenPath);
        }
        poll_file_dialog();
        const bool skip_pause_note = smoke_ || ui_test_ || review_ || (!demo_.empty() && demo_ != "paused");
        bool resume_said = false;
        for (const Toast &toast : toasts_) {
            // A live "Controller connected. Y resumes" already says how to
            // run the city; the pause alert would stack on it (review nov25
            // #16). The pause note waits until it has gone.
            if (toast.until > wall && toast.text.compare(0, 21, "Controller connected.") == 0) {
                resume_said = true;
            }
        }
        const bool pause_due = dialog_ == Dialog::None && !welcome_gate_ && speed_ == 0 && frame_ > 1;
        if (!pause_noted_ && !skip_pause_note && pause_due && !resume_said) {
            pause_noted_ = true;
            if (deck_ || gamepad_nav_ || pad_ != nullptr) {
                shown_message_ = pause_run_hint(glyph_for(PadPause), glyph_for(PadMenu));
            } else {
                shown_message_ = "Game paused. Press Space to run the city.";
            }
            hint_until_ = std::chrono::steady_clock::now() + std::chrono::seconds(8);
        }
        if (gamepad_nav_ && dialog_ == Dialog::None && !menu_.open()) {
            // The UI test holds the stick for a fixed number of frames. Give
            // each of those frames a slice of time so the drag does not
            // depend on how fast the dummy driver spins.
            const int move_ms = (ui_test_ && elapsed < 16) ? 16 : elapsed;
            const double step = 700.0 * (move_ms / 1000.0);
            cursor_x_ = static_cast<float>(std::max(0.0, std::min<double>(win_w_ - 1, cursor_x_ + stick_x_ * step)));
            cursor_y_ = static_cast<float>(std::max(0.0, std::min<double>(win_h_ - 1, cursor_y_ + stick_y_ * step)));
            scroll_x_ += pan_x_ * step;
            scroll_y_ += pan_y_ * step;
            clamp_scroll();
            clamp_gamepad_cursor(stick_x_, stick_y_);
            if (trigger_zoom_edge(trig_r_, zoom_r_latched_)) {
                zoom_by(2);
            }
            if (trigger_zoom_edge(trig_l_, zoom_l_latched_)) {
                zoom_by(-2);
            }
        }
        if (pad_ != nullptr) {
            const int pad_ms = std::max(1, (ui_test_ && elapsed < 16) ? 16 : elapsed);
            service_gamepad(pad_ms);
        }
        if (pad_dragging_) {
            pointer_x_ = cursor_x_;
            pointer_y_ = cursor_y_;
            map_.motion(map_local_x(cursor_x_), map_local_y(cursor_y_), true);
        }
        if (pointer_down_ && pointer_on_map_ && map_.dragging()) {
            double dx = 0;
            double dy = 0;
            // Measured from the open map (map_safe_rect): on a handheld the
            // scroll starts at the top chips, the zoom buttons and the quick
            // bar, not under them (a drag cannot reach the window edge).
            double safe_x = 0;
            double safe_y = 0;
            double safe_w = 0;
            double safe_h = 0;
            map_safe_rect(safe_x, safe_y, safe_w, safe_h);
            const double local_x = pointer_x_ - safe_x;
            const double local_y = pointer_y_ - safe_y;
            if (map_.edge_scroll(local_x, local_y, static_cast<int>(safe_w), static_cast<int>(safe_h), elapsed, dx,
                                 dy)) {
                if (pad_dragging_) {
                    // A pad stroke scrolls only while the stick still pushes
                    // toward that edge (review nov28 #2). A resting cursor at
                    // the edge with A held must not keep growing the line.
                    dx = pad_edge_push(dx, stick_x_);
                    dy = pad_edge_push(dy, stick_y_);
                }
                scroll_x_ += dx;
                scroll_y_ += dy;
                clamp_scroll();
                map_.motion(map_local_x(pointer_x_), map_local_y(pointer_y_), true);
            }
        }
        if (quake_strength_ > 0) {
            const auto now_wall = std::chrono::steady_clock::now();
            if (now_wall < quake_until_) {
                const int gone = static_cast<int>(
                    std::chrono::duration_cast<std::chrono::milliseconds>(now_wall - quake_started_).count());
                const int amp = std::max(2, quake_strength_ / 80);
                const int step = gone / 50;
                // The dust still rises with shake off; only the view stays put.
                if (effects_fx::shake_allowed(screen_shake_, effects_)) {
                    map_.set_shake((step % 2 == 0) ? amp : -amp, ((step / 2) % 2 == 0) ? (amp / 2) : -(amp / 2));
                } else {
                    map_.set_shake(0, 0);
                }
            } else {
                quake_strength_ = 0;
                map_.set_shake(0, 0);
            }
        }
        for (const std::string &name : session_.take_sounds()) {
            // "UhUh" and "Sorry" are the refusal the stroke's own cue already says.
            if (!sound_.muted() && !ui_sounds::replaced_engine_sound(name)) {
                sound_.play(name);
            }
        }
        note_year_stamp();
        if (session_.take_budget_request()) {
            // Let "Jan 19xx" stay on the map before the year-in-review card.
            if (motion_on() && year_stamp_.visible() && year_stamp_.elapsed_ms < kYearStampHold) {
                session_.keep_budget_request();
            } else if (dialog_pauses() && dialog_ != Dialog::Budget) {
                session_.keep_budget_request();
            } else if (dialog_ == Dialog::None || dialog_ == Dialog::Budget) {
                budget_is_tax_ = true;
                budget_cover_ = true;
                tax_pause_hold_ = true;
                const auto book = session_.budget();
                tax_ = book.tax_percent;
                road_ = book.road_percent;
                police_ = book.police_percent;
                fire_ = book.fire_percent;
                open_tax_ = tax_;
                open_road_ = road_;
                open_police_ = police_;
                open_fire_ = fire_;
                open_dialog(Dialog::Budget, false);
                if (!sound_.muted()) {
                    sound_.play("computer");
                }
            }
        }
        if (const int outcome = session_.take_scenario_outcome()) {
            session_.update_evaluation();
            scorebook_record_file(city_config_dir(), session_.scenario_id(), outcome > 0,
                                  session_.evaluation().score, session_.city_year(),
                                  session_.city_month(), session_.generated_seed());
            // Review nov24 #1: the outcome can land while another window is
            // up (opening Budget or Inspect completes the last Learn to Play
            // step). Keep it until that window closes instead of losing the
            // announcement while the clock stays held.
            pending_outcome_ = outcome;
        }
        if (pending_outcome_ != 0 && dialog_ == Dialog::None) {
            const int outcome = pending_outcome_;
            pending_outcome_ = 0;
            // A different city loaded in the meantime clears the hold; the
            // old city's announcement no longer applies.
            if (session_.outcome_pause_pending()) {
                info_title_ = outcome > 0 ? "Scenario won" : "Scenario lost";
                play_cue(outcome > 0 ? ui_sounds::Milestone : ui_sounds::Error);
                ceremony_won_ = outcome > 0;
                ceremony_ms_ = outcome > 0 && motion_on() ? 0 : -1;
                info_body_ = session_.scenario_outcome_text(outcome > 0);
                const int resume = session_.outcome_resume_speed();
                if (resume > 0) {
                    paused_from_ = resume;
                }
                set_speed(0);
                open_dialog(Dialog::Outcome);
            }
        }
        int gx = 0;
        int gy = 0;
        if (session_.take_view_target(gx, gy) && session_.auto_goto()) {
            begin_event_pan(gx, gy);
        }
        if (const int strength = session_.take_earthquake()) {
            quake_strength_ = strength;
            quake_started_ = std::chrono::steady_clock::now();
            const int milliseconds = std::max(400, std::min(strength, 1200));
            quake_until_ = quake_started_ + std::chrono::milliseconds(milliseconds);
            map_.set_quake(milliseconds);
        }
        note_message();
        note_disaster_fx();
        if (demo_ == "learn" || demo_ == "learn_mid" || demo_ == "learn_win" || demo_ == "learn_picker") {
            // Keep the Inspect "Clear / Open land" hover card off captures
            // by parking the pointer on the NEWS bar, off the map.
            pointer_x_ = cursor_x_ = 24;
            pointer_y_ = cursor_y_ = static_cast<float>(std::max(8, win_h_ - 6));
            map_.clear_hover();
        }
        advance_presentation(elapsed);
        if (session_.query_serial() != shown_query_serial_) {
            shown_query_serial_ = session_.query_serial();
            const std::string text = session_.message();
            if (!text.empty()) {
                // The query panel already shows this. Do not copy it into
                // the message line, and do not let the notice path repeat it.
                shown_message_serial_ = session_.message_serial();
                if (!notice_sticky_) {
                    shown_message_.clear();
                    query_pinned_ = false;
                    hint_until_ = std::chrono::steady_clock::now();
                }
                info_body_ = query_body(text);
                if (dialog_ == Dialog::None || dialog_ == Dialog::Query) {
                    query_anchored_ = pointer_x_ >= view_x_ && pointer_x_ < view_x_ + view_w_ && pointer_y_ >= view_y_ &&
                                      pointer_y_ < view_y_ + view_h_;
                    query_anchor_x_ = pointer_x_;
                    query_anchor_y_ = pointer_y_;
                    open_dialog(Dialog::Query);
                }
            }
        }
        set_paused_for_dialog();
        autoscroll_menu();
        render();
        ++frame_;
        if (smoke_ && frame_ == 2) {
            arm_smoke_pad();
        }
#ifdef CITY_REVIEW_CHECKS
        if (review_ && frame_ == 2) {
            run_review_checks();
            quitting_ = true;
        }
#endif
        if (smoke_ && frame_ > 8 && smoke_phase_ == 0) {
            smoke_phase_ = 1;
            session_.set_speed(0);
            speed_ = 0;
            apply_action(Action::Slow);
            if (speed_ != 1) {
                ran_ok_ = false;
                smoke_error_ = "Ctrl+1 did not set the slow speed";
            }
            const int before = tool_index_;
            cycle_tool(1);
            if (tool_index_ == before) {
                ran_ok_ = false;
                smoke_error_ = "cycling tools did not change the tool";
            }
            if (session_.city_name().empty()) {
                ran_ok_ = false;
                smoke_error_ = "smoke city has no name";
            }
            touch_used_ = true;
            if (!save_path_env_.empty() && !session_.save_city_as(save_path_env_)) {
                ran_ok_ = false;
                smoke_error_ = "smoke save failed";
            }
            quitting_ = true;
        }
        if (!demo_.empty() && frame_ == 1) {
            auto apply_look = [&]() {
                if (const char *look = std::getenv("LUNDUKE_CITY2_LOOK")) {
                    int which = 0;
                    if (look[0] == '2' || look[0] == 'p' || look[0] == 'P' || std::strncmp(look, "spooky", 6) == 0 ||
                        std::strncmp(look, "Spooky", 6) == 0) {
                        which = 2;
                    } else if (look[0] == 's' || look[0] == 'S' || look[0] == '1') {
                        which = 1;
                    }
                    set_look_preference(look_from_setting(which));
                    map_.invalidate_all();
                }
            };
            if (demo_ == "menu" || demo_ == "gamepad") {
                menu_.open_first();
                gamepad_nav_ = demo_ == "gamepad";
                if (gamepad_nav_) {
                    cursor_x_ = static_cast<float>(view_x_ + view_w_ / 2);
                    cursor_y_ = static_cast<float>(view_y_ + view_h_ / 2);
                }
            } else if (demo_ == "yearreview") {
                apply_look();
                speed_ = 0;
                session_.set_speed(0);
                session_.begin_tax_year();
                session_.prepare_review_demo();
                budget_is_tax_ = true;
                budget_cover_ = true;
                tax_pause_hold_ = true;
                const auto year_book = session_.budget();
                tax_ = year_book.tax_percent;
                road_ = year_book.road_percent;
                police_ = year_book.police_percent;
                fire_ = year_book.fire_percent;
                open_tax_ = tax_;
                open_road_ = road_;
                open_police_ = police_;
                open_fire_ = fire_;
                open_dialog(Dialog::Budget);
                gamepad_nav_ = false;
            } else if (demo_ == "budget") {
                const auto book = session_.budget();
                tax_ = book.tax_percent;
                road_ = book.road_percent;
                police_ = book.police_percent;
                fire_ = book.fire_percent;
                open_tax_ = tax_;
                open_road_ = road_;
                open_police_ = police_;
                open_fire_ = fire_;
                budget_is_tax_ = false;
                open_dialog(Dialog::Budget);
                gamepad_nav_ = false;
            } else if (demo_ == "graphs") {
                int scenario = 0;
                if (const char *which = std::getenv("LUNDUKE_CITY2_SCENARIO")) {
                    scenario = std::atoi(which);
                }
                if (scenario < 0 || scenario >= CitySession::kScenarioCount) {
                    scenario = 0;
                }
                session_.load_scenario(CitySession::scenario_def(scenario).id);
                speed_ = 0;
                session_.set_speed(0);
                open_dialog(Dialog::Graphs);
                graph_pointer_x_ = 280;
            } else if (demo_ == "evaluation") {
                // San Francisco's goal is the long line that used to run into Close.
                session_.load_scenario(CitySession::scenario_def(1).id);
                speed_ = 0;
                session_.set_speed(0);
                session_.update_evaluation();
                open_dialog(Dialog::Evaluation);
            } else if (demo_ == "query") {
                info_body_ = query_body("Residential zone — population 120, land value 40, powered");
                open_dialog(Dialog::Query);
            } else if (demo_ == "osk") {
                gamepad_nav_ = true;
                open_dialog(Dialog::NewCity);
                focus_id_ = kOsk;
            } else if (demo_ == "options") {
                menu_.open_menu = 1;
                menu_.cursor = menu_table::column_count(1) - 1;
                menu_.alt_shown = true;
                gamepad_nav_ = deck_;
            } else if (demo_ == "scenario") {
                // Hamburg, as before Learn to Play moved to the top row.
                scenario_index_ = 3;
                list_index_ = 3;
                list_scroll_ = 0;
                open_dialog(Dialog::Scenario);
                focus_id_ = kListItem + 3;
                gamepad_nav_ = deck_;
            } else if (demo_ == "welcome") {
                apply_look();
                welcome_gate_ = true;
                open_dialog(Dialog::Welcome);
            } else if (demo_ == "quit") {
                welcome_gate_ = true;
                open_dialog(Dialog::QuitConfirm);
            } else if (demo_ == "goal") {
                session_.load_scenario(CitySession::scenario_def(0).id);
                speed_ = 0;
                session_.set_speed(0);
                close_dialog();
            } else if (demo_ == "special") {
                if (const char *look = std::getenv("LUNDUKE_CITY2_LOOK")) {
                    int which = 0;
                    if (look[0] == '2' || look[0] == 'p' || look[0] == 'P' || std::strncmp(look, "spooky", 6) == 0 ||
                        std::strncmp(look, "Spooky", 6) == 0) {
                        which = 2;
                    } else if (look[0] == 's' || look[0] == 'S' || look[0] == '1') {
                        which = 1;
                    }
                    set_look_preference(look_from_setting(which));
                    map_.invalidate_all();
                }
                // The first Special Buildings button (the Zoo), ghost on the map.
                select_tool(tool_groups::groups()[5].first);
                gamepad_nav_ = true;
                cursor_x_ = static_cast<float>(view_x_ + view_w_ / 2);
                cursor_y_ = static_cast<float>(view_y_ + view_h_ / 2);
            } else if (demo_ == "gifts") {
                demo_place_gifts(false);
                if (const char *zoom = std::getenv("LUNDUKE_CITY2_ZOOM")) {
                    map_.set_tile_size(std::atoi(zoom));
                }
                if (const char *look = std::getenv("LUNDUKE_CITY2_LOOK")) {
                    int which = 0;
                    if (look[0] == '2' || look[0] == 'p' || look[0] == 'P' || std::strncmp(look, "spooky", 6) == 0 ||
                        std::strncmp(look, "Spooky", 6) == 0) {
                        which = 2;
                    } else if (look[0] == 's' || look[0] == 'S' || look[0] == '1') {
                        which = 1;
                    }
                    set_look_preference(look_from_setting(which));
                    map_.invalidate_all();
                }
                center_on_fraction(0.07, 0.045);
            } else if (demo_ == "landmarks") {
                session_.set_disasters(false);
                session_.set_auto_bulldoze(true);
                set_speed(0);
                session_.set_census_residents(200);
                if (const char *look = std::getenv("LUNDUKE_CITY2_LOOK")) {
                    int which = 0;
                    if (look[0] == '2' || look[0] == 'p' || look[0] == 'P' || std::strncmp(look, "spooky", 6) == 0 ||
                        std::strncmp(look, "Spooky", 6) == 0) {
                        which = 2;
                    } else if (look[0] == 's' || look[0] == 'S' || look[0] == '1') {
                        which = 1;
                    }
                    set_look_preference(look_from_setting(which));
                    map_.invalidate_all();
                }
                int placed = 0;
                for (int index = 0; index < special_building_count(); ++index) {
                    const std::string name = special_building(index).name;
                    if (name != "Mayor's House" && name != "Casino" && name != "Amusement Park") {
                        continue;
                    }
                    if (session_.place_special(index, 8 + placed * 5, 8)) {
                        ++placed;
                    }
                }
                if (const char *zoom = std::getenv("LUNDUKE_CITY2_ZOOM")) {
                    map_.set_tile_size(std::atoi(zoom));
                } else {
                    map_.set_tile_size(48);
                }
                center_on_fraction(0.12, 0.1);
            } else if (demo_ == "transition") {
                apply_look();
                set_speed(0);
                session_.set_speed(0);
                close_dialog();
                scene_fade_.start();
                scene_fade_.hold = true;
                scene_fade_.step = 1;
                scene_fade_.elapsed_ms = 50;
            } else if (demo_ == "giftquery") {
                demo_place_gifts(true);
            } else if (demo_ == "giftbudget") {
                demo_place_gifts(false);
                const auto book = session_.budget();
                tax_ = book.tax_percent;
                road_ = book.road_percent;
                police_ = book.police_percent;
                fire_ = book.fire_percent;
                open_tax_ = tax_;
                open_road_ = road_;
                open_police_ = police_;
                open_fire_ = fire_;
                budget_is_tax_ = false;
                open_dialog(Dialog::Budget);
                gamepad_nav_ = true;
            } else if (demo_ == "crime" || demo_ == "zones" || demo_ == "police" || demo_ == "fire") {
                const int which = demo_ == "crime" ? 5 : 0;
                session_.load_scenario(CitySession::scenario_def(which).id);
                speed_ = 0;
                session_.set_speed(0);
                close_dialog();
                overlay_.set_layer(demo_ == "zones" ? CitySession::MapLayer::Zones
                                   : demo_ == "police" ? CitySession::MapLayer::Police
                                   : demo_ == "fire" ? CitySession::MapLayer::Fire
                                                       : CitySession::MapLayer::Crime);
                overlay_on_ = true;
                goal_dismissed_ = true;
                center_on_fraction(0.5, 0.5);
                gamepad_nav_ = deck_;
            } else if (demo_ == "messages") {
                session_.set_disasters(true);
                session_.disaster_earthquake();
                session_.disaster_flood();
                open_dialog(Dialog::Messages);
                gamepad_nav_ = deck_;
            } else if (demo_ == "newname") {
                open_dialog(Dialog::NewCity);
                new_page_ = 0;
                field_a_ = "Harbor";
                focus_id_ = kFieldName;
                gamepad_nav_ = deck_;
            } else if (demo_ == "terrain") {
                open_dialog(Dialog::NewCity);
                new_page_ = 1;
                focus_id_ = kNewTerrain;
                gamepad_nav_ = deck_;
            } else if (demo_ == "seed") {
                open_dialog(Dialog::NewCity);
                new_page_ = 1;
                field_a_ = "Harbor";
                field_b_ = "12345678901234567890";
                dialog_error_ = "Check the seed.";
                focus_id_ = kFieldSeed;
                field_caret_ = static_cast<int>(field_b_.size());
                field_anchor_ = field_caret_;
                if (const char *look = std::getenv("LUNDUKE_CITY2_LOOK")) {
                    int which = 0;
                    if (look[0] == '2' || look[0] == 'p' || look[0] == 'P' || std::strncmp(look, "spooky", 6) == 0) {
                        which = 2;
                    } else if (look[0] == 's' || look[0] == 'S' || look[0] == '1') {
                        which = 1;
                    }
                    set_look_preference(look_from_setting(which));
                }
            } else if (demo_ == "commercial") {
                session_.load_scenario(CitySession::scenario_def(0).id);
                if (const char *look = std::getenv("LUNDUKE_CITY2_LOOK")) {
                    int which = 0;
                    if (look[0] == '2' || look[0] == 'p' || look[0] == 'P' || std::strncmp(look, "spooky", 6) == 0) {
                        which = 2;
                    } else if (look[0] == 's' || look[0] == 'S' || look[0] == '1') {
                        which = 1;
                    }
                    set_look_preference(look_from_setting(which));
                    map_.invalidate_all();
                }
                speed_ = 0;
                session_.set_speed(0);
                close_dialog();
                overlay_.set_layer(CitySession::MapLayer::Commercial);
                overlay_on_ = true;
                goal_dismissed_ = true;
                center_on_fraction(0.5, 0.5);
            } else if (demo_ == "industrial") {
                session_.load_scenario(CitySession::scenario_def(0).id);
                if (const char *look = std::getenv("LUNDUKE_CITY2_LOOK")) {
                    int which = 0;
                    if (look[0] == '2' || look[0] == 'p' || look[0] == 'P' || std::strncmp(look, "spooky", 6) == 0) {
                        which = 2;
                    } else if (look[0] == 's' || look[0] == 'S' || look[0] == '1') {
                        which = 1;
                    }
                    set_look_preference(look_from_setting(which));
                    map_.invalidate_all();
                }
                speed_ = 0;
                session_.set_speed(0);
                close_dialog();
                overlay_.set_layer(CitySession::MapLayer::Industrial);
                overlay_on_ = true;
                goal_dismissed_ = true;
                center_on_fraction(0.5, 0.5);
            } else if (demo_ == "tokyowon") {
                session_.load_scenario(CitySession::scenario_def(4).id);
                speed_ = 3;
                session_.set_speed(3);
                int guard = 0;
                while (session_.scenario_clock_text() != "Time is up" && guard < 8000) {
                    session_.tick();
                    ++guard;
                }
                speed_ = 0;
                session_.set_speed(0);
                goal_dismissed_ = true;
                info_title_ = "Scenario won";
                info_body_ = session_.scenario_outcome_text(true);
                open_dialog(Dialog::Outcome);
                if (const char *look = std::getenv("LUNDUKE_CITY2_LOOK")) {
                    int which = 0;
                    if (look[0] == '2' || look[0] == 'p' || look[0] == 'P' || std::strncmp(look, "spooky", 6) == 0) {
                        which = 2;
                    } else if (look[0] == 's' || look[0] == 'S' || look[0] == '1') {
                        which = 1;
                    }
                    set_look_preference(look_from_setting(which));
                    map_.invalidate_all();
                }
            } else if (demo_ == "saveempty") {
                const auto dir = std::filesystem::temp_directory_path() / "lunduke-shot-empty";
                std::error_code ec;
                std::filesystem::remove_all(dir, ec);
                std::filesystem::create_directories(dir, ec);
                files_dir_ = dir.string();
                files_save_ = true;
                list_index_ = 0;
                list_scroll_ = 0;
                refresh_files();
                open_dialog(Dialog::Files);
                gamepad_nav_ = deck_;
            } else if (demo_ == "files" || demo_ == "savefull") {
                const auto dir = std::filesystem::temp_directory_path() / "lunduke-shot-cities";
                std::error_code ec;
                std::filesystem::create_directories(dir, ec);
                session_.save_city_as((dir / "Harbor.cty").string());
                session_.new_city("Mesa", 4);
                session_.set_speed(0);
                speed_ = 0;
                session_.save_city_as((dir / "Mesa.cty").string());
                files_dir_ = dir.string();
                files_save_ = demo_ == "savefull";
                list_index_ = 0;
                list_scroll_ = 0;
                refresh_files();
                open_dialog(Dialog::Files);
                gamepad_nav_ = deck_;
            } else if (demo_ == "won" || demo_ == "lost") {
                session_.load_scenario(CitySession::scenario_def(demo_ == "lost" ? 2 : 0).id);
                speed_ = 0;
                session_.set_speed(0);
                info_title_ = demo_ == "lost" ? "Scenario lost" : "Scenario won";
                info_body_ = session_.scenario_outcome_text(demo_ != "lost");
                open_dialog(Dialog::Outcome);
            } else if (demo_ == "controls") {
                open_dialog(Dialog::Controls);
                gamepad_nav_ = deck_;
            } else if (demo_ == "settings") {
                if (const char *look = std::getenv("LUNDUKE_CITY2_LOOK")) {
                    int which = 0;
                    if (look[0] == '2' || look[0] == 'p' || look[0] == 'P' || std::strncmp(look, "spooky", 6) == 0 ||
                        std::strncmp(look, "Spooky", 6) == 0) {
                        which = 2;
                    } else if (look[0] == 's' || look[0] == 'S' || look[0] == '1') {
                        which = 1;
                    }
                    set_look_preference(look_from_setting(which));
                }
                open_dialog(Dialog::Settings);
                gamepad_nav_ = deck_;
            } else if (demo_ == "querylive") {
                const int query = tool_by_index(kToolCount - 1)->engine_id;
                for (int y = 2; y < 30; ++y) {
                    for (int x = 2; x < 30; ++x) {
                        session_.use_tool(query, x, y);
                        if (!session_.message().empty()) {
                            y = 30;
                            break;
                        }
                    }
                }
                gamepad_nav_ = deck_;
            } else if (demo_ == "city" || demo_ == "paused") {
                int scenario = 0;
                if (const char *which = std::getenv("LUNDUKE_CITY2_SCENARIO")) {
                    scenario = std::atoi(which);
                }
                if (scenario < 0 || scenario >= CitySession::kScenarioCount) {
                    scenario = 0;
                }
                session_.load_scenario(CitySession::scenario_def(scenario).id);
                speed_ = 0;
                session_.set_speed(0);
                if (const char *zoom = std::getenv("LUNDUKE_CITY2_ZOOM")) {
                    map_.set_tile_size(std::atoi(zoom));
                }
                if (const char *look = std::getenv("LUNDUKE_CITY2_LOOK")) {
                    // "spooky" starts with s, so that prefix is checked first.
                    int which = 0;
                    if (look[0] == '2' || look[0] == 'p' || look[0] == 'P' || std::strncmp(look, "spooky", 6) == 0 ||
                        std::strncmp(look, "Spooky", 6) == 0) {
                        which = 2;
                    } else if (look[0] == 's' || look[0] == 'S' || look[0] == '1') {
                        which = 1;
                    }
                    set_look_preference(look_from_setting(which));
                    map_.invalidate_all();
                }
                center_on_fraction(0.45, 0.42);
                gamepad_nav_ = deck_;
                if (deck_) {
                    // The "Playing …" notice would hide the pad hint this
                    // shot is meant to show.
                    shown_message_serial_ = session_.message_serial();
                    shown_message_.clear();
                    hint_until_ = std::chrono::steady_clock::now();
                }
            } else if (demo_ == "tornado") {
                disaster_ = Action::Tornado;
                open_dialog(Dialog::Disaster);
                gamepad_nav_ = deck_;
            } else if (demo_ == "windows") {
                menu_.open_menu = 3;
                menu_.cursor = 6;
                menu_.alt_shown = true;
                gamepad_nav_ = deck_;
            } else if (demo_ == "residential") {
                session_.load_scenario(CitySession::scenario_def(0).id);
                if (const char *look = std::getenv("LUNDUKE_CITY2_LOOK")) {
                    int which = 0;
                    if (look[0] == '2' || look[0] == 'p' || look[0] == 'P' || std::strncmp(look, "spooky", 6) == 0) {
                        which = 2;
                    } else if (look[0] == 's' || look[0] == 'S' || look[0] == '1') {
                        which = 1;
                    }
                    set_look_preference(look_from_setting(which));
                    map_.invalidate_all();
                }
                speed_ = 0;
                session_.set_speed(0);
                close_dialog();
                overlay_.set_layer(CitySession::MapLayer::Residential);
                overlay_on_ = true;
                goal_dismissed_ = true;
                center_on_fraction(0.5, 0.5);
            } else if (demo_ == "monster") {
                int scenario = 4;
                if (const char *which = std::getenv("LUNDUKE_CITY2_SCENARIO")) {
                    scenario = std::atoi(which);
                }
                if (scenario < 0 || scenario >= CitySession::kScenarioCount) {
                    scenario = 4;
                }
                session_.load_scenario(CitySession::scenario_def(scenario).id);
                if (const char *look = std::getenv("LUNDUKE_CITY2_LOOK")) {
                    int which = 0;
                    if (look[0] == '2' || look[0] == 'p' || look[0] == 'P' || std::strncmp(look, "spooky", 6) == 0) {
                        which = 2;
                    } else if (look[0] == 's' || look[0] == 'S' || look[0] == '1') {
                        which = 1;
                    }
                    set_look_preference(look_from_setting(which));
                    map_.invalidate_all();
                }
                speed_ = 0;
                session_.set_speed(0);
                session_.disaster_monster();
                close_dialog();
                goal_dismissed_ = true;
                for (const CitySession::SpriteDot &dot : session_.sprites()) {
                    if (dot.type == SPRITE_MONSTER && dot.frame != 0) {
                        center_on_fraction((dot.tile_x + 0.5) / CitySession::kWorldW,
                                           (dot.tile_y + 0.5) / CitySession::kWorldH);
                        break;
                    }
                }
            } else if (demo_ == "about") {
                open_dialog(Dialog::About);
            } else if (demo_ == "howto") {
                open_dialog(Dialog::HowToPlay);
            } else if (demo_ == "help") {
                menu_.open_menu = 4;
                menu_.cursor = 0;
            } else if (demo_ == "learn_picker") {
                // Learn to Play is the first picker row (release nov24 #7).
                scenario_index_ = 0;
                list_index_ = scenario_index_;
                list_scroll_ = 0;
                open_dialog(Dialog::Scenario);
                focus_id_ = kListItem + scenario_index_;
                gamepad_nav_ = deck_;
            } else if (demo_ == "learn" || demo_ == "learn_mid" || demo_ == "learn_win") {
                const int id = CitySession::scenario_def(CitySession::kScenarioCount - 1).id;
                session_.load_scenario(id);
                session_.set_simulation_paused(false);
                session_.set_auto_goto(false);
                if (demo_ == "learn_mid") {
                    session_.setup_tutorial_mid();
                    session_.pump_simulation(2000);
                    int n = 0;
                    while (!session_.tutorial_mid_ready() && n < 24) {
                        session_.pump_simulation(1000);
                        ++n;
                    }
                    session_.ensure_tutorial_power();
                } else if (demo_ == "learn_win") {
                    session_.setup_tutorial_growth();
                    session_.ensure_tutorial_power();
                    session_.pump_simulation(2400);
                    int n = 0;
                    long long last_people = session_.population();
                    while (session_.population() < LEARN_TO_PLAY_POPULATION_GOAL && n < 24) {
                        if (session_.funds() < 500 && session_.population() <= last_people) {
                            break;
                        }
                        last_people = session_.population();
                        session_.pump_simulation(1200);
                        ++n;
                    }
                    session_.ensure_tutorial_power();
                    session_.ensure_tutorial_park();
                    int extra = 0;
                    while (session_.population() < LEARN_TO_PLAY_POPULATION_GOAL && extra < 8) {
                        session_.pump_simulation(600);
                        ++extra;
                    }
                    session_.ensure_tutorial_power();
                    session_.set_simulation_paused(true);
                } else {
                    session_.pump_simulation(8);
                }
                if (demo_ == "learn_win") {
                    speed_ = 0;
                    session_.set_speed(0);
                } else {
                    speed_ = 1;
                    session_.set_speed(1);
                }
                close_dialog();
                goal_dismissed_ = false;
                goal_until_ = std::chrono::steady_clock::now() + std::chrono::seconds(30);
                // Set the capture zoom first so the view centers at that zoom
                // (the handheld layout now opens at 32 px tiles).
                if (const char *zoom = std::getenv("LUNDUKE_CITY2_ZOOM")) {
                    map_.set_tile_size(std::atoi(zoom));
                } else {
                    map_.set_tile_size(16);
                }
                map_ox_ = map_letterbox_x();
                map_oy_ = map_letterbox_y();
                if (demo_ == "learn_win") {
                    center_on_fraction((tutorial::kWinViewX + 0.5) / CitySession::kWorldW,
                                       (tutorial::kWinViewY + 0.5) / CitySession::kWorldH);
                } else {
                    center_on_learn_field();
                }
                toasts_.erase(std::remove_if(toasts_.begin(), toasts_.end(),
                                             [](const Toast &t) { return notice_is_tool_feedback(t.text); }),
                              toasts_.end());
                if (notice_is_tool_feedback(shown_message_)) {
                    shown_message_.clear();
                }
            } else if (demo_ == "unsaved") {
                gamepad_nav_ = true;
                open_dialog(Dialog::Unsaved);
                // Stale map hover: before the id fix this lights the Cancel button.
                hover_id_ = kMapId;
                cursor_x_ = static_cast<float>(view_x_ + view_w_ / 2.0);
                cursor_y_ = static_cast<float>(view_y_ + view_h_ / 2.0);
            }
        }
        if (ui_test_) {
            drive_ui_test();
        }
        if (!demo_.empty() && frame_ >= 3) {
            quitting_ = true;
        }
        write_final_shot();
        if (headless_ && (spin || animate)) {
            SDL_Delay(1);
        }
    }
}

void Shell::tick_sim(int)
{
    if (dialog_pauses()) {
        return;
    }
    session_.tick();
    const int month = session_.game_month_index();
    session_.note_evaluation_month(month);
    note_civic_month();
}

void Shell::handle_event(const SDL_Event &event)
{
    if (event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
        event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || event.type == SDL_EVENT_FINGER_DOWN) {
        skip_motion();
    }
    switch (event.type) {
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        request_with_save(AfterSave::Quit);
        break;
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
    case SDL_EVENT_WINDOW_MOVED:
    case SDL_EVENT_WINDOW_MAXIMIZED:
    case SDL_EVENT_WINDOW_RESTORED:
        window_suspended_ = false;
        window_exposed_ = true;
        note_background_hold();
        note_window_geometry();
        layout();
        clamp_scroll();
        break;
    case SDL_EVENT_WINDOW_MINIMIZED:
    case SDL_EVENT_WINDOW_HIDDEN:
    case SDL_EVENT_WINDOW_OCCLUDED:
        window_suspended_ = true;
        note_background_hold();
        break;
    case SDL_EVENT_WINDOW_EXPOSED:
    case SDL_EVENT_WINDOW_SHOWN:
    case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
        // The pixels under a newly uncovered area are not ours until we paint.
        window_suspended_ = false;
        window_exposed_ = true;
        note_background_hold();
        break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        reset_touch_state();
        unfocused_ = true;
        note_background_hold();
        break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        unfocused_ = false;
        release_occlusion();
        note_background_hold();
        break;
    case SDL_EVENT_MOUSE_MOTION: {
        release_occlusion();
        if (gamepad_nav_ || key_cursor_) {
            note_keyboard_input();
            key_cursor_ = false;
            sync_pointer_cursor();
        }
        touch_used_ = false;
        int ww = 1;
        int wh = 1;
        int pw = 1;
        int ph = 1;
        SDL_GetWindowSize(window_, &ww, &wh);
        SDL_GetWindowSizeInPixels(window_, &pw, &ph);
        const LayoutPoint motion_point = window_point_to_layout(event.motion.x, event.motion.y, restoring_windowed_, ww, wh,
                                                                pw, ph, normal_w_, normal_h_, windowed_density_);
        pointer_x_ = motion_point.x;
        pointer_y_ = motion_point.y;
        // The controller cursor follows the pointer. On a Steam Deck the
        // right trackpad is a mouse; A after pointing with it must act where
        // the pointer is, not where the stick last left the cursor.
        if (!pad_dragging_) {
            cursor_x_ = static_cast<float>(pointer_x_);
            cursor_y_ = static_cast<float>(pointer_y_);
        }
        hover_id_ = hit(pointer_x_, pointer_y_);
        // The toolbar hover feeds the status line's name, price and lock
        // reason. It ends as soon as the pointer is anywhere else.
        if (hover_id_ != kPaletteId || dialog_ != Dialog::None || menu_.open()) {
            palette_.leave();
        }
        // Nothing is held. A scrollbar drag left over from a touch must not
        // follow the pointer.
        if (event.motion.state == 0) {
            list_dragging_ = false;
        }
        if (mini_drag_) {
            if (dialog_ != Dialog::None || menu_.open() || (event.motion.state & SDL_BUTTON_LMASK) == 0) {
                end_mini_drag();
            } else {
                // Recentre on the clamped point, ahead of the map hover below,
                // so a drag across the map edge does not paint a footprint.
                minimap_.drag(pointer_x_ - mini_x_, pointer_y_ - mini_y_, mini_w_, mini_h_);
                break;
            }
        }
        if (menu_.open() && dialog_ == Dialog::None) {
            // Moving onto another title switches the menu. Leaving the
            // highlight on System after the pointer has moved is the stale
            // title the review kept seeing.
            if (!menu_thumb_drag_ && hover_id_ >= kMenuTitle && hover_id_ < kMenuTitle + menu_table::kColumnCount &&
                hover_id_ != kMenuTitle + menu_.open_menu) {
                menu_.open_by_pointer(hover_id_ - kMenuTitle);
                menu_slid_open_ = true;
            }
            if (menu_thumb_drag_) {
                scroll_menu_to_pointer(pointer_y_);
            }
            break;
        }
        if (slider_drag_ != 0) {
            on_hotspot(slider_drag_, pointer_x_, pointer_y_);
        } else if (list_dragging_ &&
                   (dialog_ == Dialog::Files || dialog_ == Dialog::Scenario || dialog_ == Dialog::Bindings)) {
            on_hotspot(kListScroll, pointer_x_, pointer_y_);
        } else if (pan_pointer_ && dialog_ == Dialog::None && !menu_.open()) {
            const double dx = pointer_x_ - pan_start_x_;
            const double dy = pointer_y_ - pan_start_y_;
            if (dx * dx + dy * dy > 16.0) {
                pan_moved_ = true;
            }
            scroll_x_ = pan_scroll_x_ - dx;
            scroll_y_ = pan_scroll_y_ - dy;
            clamp_scroll();
        } else if (dialog_ == Dialog::None && !menu_.open() &&
                   (pointer_on_map_ || hover_id_ == kMapId)) {
            // Hover updates the footprint while the button is up, including
            // when the city is paused. A drag still passes the button state.
            map_.motion(map_local_x(pointer_x_), map_local_y(pointer_y_), pointer_down_ && pointer_on_map_);
        } else if (!pointer_down_ && !map_.dragging() && dialog_ == Dialog::None) {
            map_.clear_hover();
            // Off the map with nothing held: over the toolbar this is a
            // hover, which used to be swallowed here so no hint ever showed.
            if (hover_id_ == kPaletteId) {
                palette_.motion(pointer_x_ - side_x_, pointer_y_ - pal_y_);
            }
        } else if (dialog_ == Dialog::Graphs && graph_chart_w_ > 1) {
            if (pointer_x_ >= graph_chart_x_ && pointer_x_ <= graph_chart_x_ + graph_chart_w_ &&
                pointer_y_ >= graph_chart_y_ && pointer_y_ <= graph_chart_y_ + graph_chart_h_) {
                graph_pointer_x_ = static_cast<int>(pointer_x_ - graph_chart_x_);
            } else {
                graph_pointer_x_ = -1;
            }
        } else if (hover_id_ == kPaletteId && !menu_.open()) {
            palette_.motion(pointer_x_ - side_x_, pointer_y_ - pal_y_);
        }
        break;
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN: {
        release_occlusion();
        note_keyboard_input();
        int ww = 1;
        int wh = 1;
        int pw = 1;
        int ph = 1;
        SDL_GetWindowSize(window_, &ww, &wh);
        SDL_GetWindowSizeInPixels(window_, &pw, &ph);
        const LayoutPoint button_point = window_point_to_layout(event.button.x, event.button.y, restoring_windowed_, ww, wh,
                                                                pw, ph, normal_w_, normal_h_, windowed_density_);
        pointer_x_ = button_point.x;
        pointer_y_ = button_point.y;
        if (event.button.button == SDL_BUTTON_MIDDLE || event.button.button == SDL_BUTTON_RIGHT) {
            if (dialog_ != Dialog::None || menu_.open()) {
                break;
            }
            pan_pointer_ = true;
            pan_moved_ = false;
            pan_button_ = event.button.button;
            pan_start_x_ = pointer_x_;
            pan_start_y_ = pointer_y_;
            pan_scroll_x_ = scroll_x_;
            pan_scroll_y_ = scroll_y_;
            SDL_CaptureMouse(true);
            break;
        }
        if (event.button.button != SDL_BUTTON_LEFT) {
            break;
        }
        if (modal_blocks_pointer()) {
            pointer_down_ = true;
            break;
        }
        if (notice_sticky_ && notice_bar_h_ > 0 && pointer_x_ >= notice_bar_x_ &&
            pointer_x_ < notice_bar_x_ + notice_bar_w_ && pointer_y_ >= notice_bar_y_ &&
            pointer_y_ < notice_bar_y_ + notice_bar_h_) {
            dismiss_background_notice();
            break;
        }
        pointer_down_ = true;
        const int id = hit(pointer_x_, pointer_y_);
        hover_id_ = id;
        if (menu_.open() && dialog_ == Dialog::None) {
            on_hotspot(id, pointer_x_, pointer_y_);
            break;
        }
        if (id == kMapId && dialog_ == Dialog::None && !menu_.open()) {
            pointer_on_map_ = true;
            SDL_CaptureMouse(true);
            map_.press(map_local_x(pointer_x_), map_local_y(pointer_y_));
        } else if (id == kPaletteId && dialog_ == Dialog::None) {
            press_palette(pointer_x_ - side_x_, pointer_y_ - pal_y_);
        } else if (id == kMinimapId && dialog_ == Dialog::None) {
            mini_drag_ = true;
            SDL_CaptureMouse(true);
            minimap_.press(pointer_x_ - mini_x_, pointer_y_ - mini_y_, mini_w_, mini_h_);
        } else {
            on_hotspot(id, pointer_x_, pointer_y_);
        }
        break;
    }
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (event.button.button == SDL_BUTTON_MIDDLE || event.button.button == SDL_BUTTON_RIGHT) {
            if (event.button.button == SDL_BUTTON_RIGHT && pan_pointer_ && !pan_moved_) {
                if (pointer_on_map_) {
                    map_.release();
                    pointer_on_map_ = false;
                    pointer_down_ = false;
                }
                if (!terrain_edit_) {
                    select_tool(kToolCount - 1);
                }
            }
            pan_pointer_ = false;
            SDL_CaptureMouse(false);
            break;
        }
        if (event.button.button == SDL_BUTTON_LEFT) {
            end_mini_drag();
            pointer_down_ = false;
            modal_swallow_mouse_ = false;
            slider_drag_ = 0;
            list_dragging_ = false;
            menu_thumb_drag_ = false;
            if (pointer_on_map_) {
                map_.release();
                if (!terrain_edit_) {
                    session_.end_tool_stroke();
                }
                pointer_on_map_ = false;
                SDL_CaptureMouse(false);
            }
        }
        break;
    case SDL_EVENT_MOUSE_WHEEL: {
        note_keyboard_input();
        int ww = 1;
        int wh = 1;
        int pw = 1;
        int ph = 1;
        SDL_GetWindowSize(window_, &ww, &wh);
        SDL_GetWindowSizeInPixels(window_, &pw, &ph);
        const LayoutPoint wheel_point =
            window_point_to_layout(event.wheel.mouse_x, event.wheel.mouse_y, restoring_windowed_, ww, wh, pw, ph,
                                   normal_w_, normal_h_, windowed_density_);
        const double pixel_x = wheel_point.x;
        const double pixel_y = wheel_point.y;
        // Trackpads report fractions of a notch. A list used to jump a whole
        // row, and a zoom used to jump a whole step, on every event.
        wheel_acc_y_ += event.wheel.y;
        const int notches = static_cast<int>(std::trunc(wheel_acc_y_));
        if (notches != 0) {
            wheel_acc_y_ -= static_cast<float>(notches);
        }
        const bool ctrl = (SDL_GetModState() & SDL_KMOD_CTRL) != 0;
        if (menu_.open() && dialog_ == Dialog::None && !ctrl) {
            if (notches != 0) {
                scroll_menu_by(-notches);
                // The row under the pointer changed. Keeping the old hover
                // paints the highlight on a row the pointer has left.
                hover_id_ = 0;
            }
            break;
        }
        if ((dialog_ == Dialog::Files || dialog_ == Dialog::Scenario || dialog_ == Dialog::Bindings) && !ctrl) {
            if (notches != 0) {
                nudge_file_list(-notches, false, true);
                if (hover_id_ >= kListItem && hover_id_ < kListItem + 64) {
                    hover_id_ = 0;
                }
            }
            break;
        }
        if (dialog_ == Dialog::License && !ctrl) {
            if (notches != 0) {
                scroll_license(-notches * dp(60));
            }
            break;
        }
        if (dialog_ == Dialog::HowToPlay && !ctrl) {
            if (notches != 0 && howto_scroll_max_ > 0) {
                howto_scroll_ = std::max(0, std::min(howto_scroll_max_, howto_scroll_ - notches * dp(48)));
            }
            break;
        }
        if (dialog_ == Dialog::Controls && !ctrl) {
            if (notches == 0) {
                break;
            }
            const int step = std::abs(notches) * dp(28);
            controls_scroll_ += notches > 0 ? -step : step;
            if (controls_scroll_ < 0) {
                controls_scroll_ = 0;
            }
            if (controls_scroll_ > controls_scroll_max_) {
                controls_scroll_ = controls_scroll_max_;
            }
            break;
        }
        if (dialog_ != Dialog::None || menu_.open()) {
            break;
        }
        if (ctrl || wheel_zooms_) {
            if (notches == 0) {
                break;
            }
            pointer_x_ = pixel_x;
            pointer_y_ = pixel_y;
            zoom_by(2 * notches, pointer_x_, pointer_y_);
        } else if (dialog_ == Dialog::None && !menu_.open()) {
            scroll_x_ -= event.wheel.x * 48.0;
            scroll_y_ -= event.wheel.y * 48.0;
            clamp_scroll();
        }
        break;
    }
    case SDL_EVENT_KEY_DOWN: {
        release_occlusion();
        note_keyboard_input();
        const SDL_Keycode key = event.key.key;
        const int mods = mods_from_sdl(event.key.mod);
        const AccelKey accel = accel_from_key(key);
        const char letter = letter_from_key(key);
        const std::string chord = chord_token(key, mods);
        const bool alt_enter = key == SDLK_RETURN && (event.key.mod & SDL_KMOD_ALT) != 0;
        if (alt_enter || (!chord.empty() && chord == binds_.key[KeyFullscreen])) {
            toggle_fullscreen();
            break;
        }
        if (dialog_ == Dialog::Bindings) {
            const bool nav = accel == AccelKey::Up || accel == AccelKey::Down || accel == AccelKey::Left ||
                             accel == AccelKey::Right || key == SDLK_TAB;
            if (bind_listen_) {
                if (accel == AccelKey::Escape || accel == AccelKey::Return) {
                    bind_listen_ = false;
                    break;
                }
                if (key == SDLK_BACKSPACE || key == SDLK_DELETE) {
                    clear_bind_row(false);
                    break;
                }
                if (nav) {
                    bind_listen_ = false;
                } else if (!chord.empty()) {
                    offer_bind_key(chord);
                    break;
                } else {
                    dialog_error_ = "That key cannot be remapped.";
                    dialog_note_ok_ = false;
                    bind_listen_ = false;
                    break;
                }
            } else if ((key == SDLK_BACKSPACE || key == SDLK_DELETE) && focus_id_ >= kListItem &&
                       focus_id_ < kListItem + 64) {
                clear_bind_row(false);
                break;
            } else if (accel == AccelKey::Return && focus_id_ >= kListItem && focus_id_ < kListItem + 64) {
                bind_listen_ = true;
                dialog_error_.clear();
                dialog_note_ok_ = false;
                break;
            } else if (!nav && accel != AccelKey::Escape && accel != AccelKey::Return && !chord.empty() &&
                       focus_id_ >= kListItem && focus_id_ < kListItem + 64) {
                offer_bind_key(chord);
                break;
            }
        }
        if (dialog_ == Dialog::Files && accel == AccelKey::Return && (event.key.mod & SDL_KMOD_ALT) == 0) {
            const bool on_row = focus_id_ >= kListItem && focus_id_ < kListItem + 64;
            const bool on_name = files_save_ && focus_id_ == kFieldName;
            if (on_row) {
                activate_file_row();
                break;
            }
            if (!on_name) {
                activate_focus();
                break;
            }
        }
        if (active_field() != nullptr) {
            const bool ctrl = (mods & static_cast<int>(AccelMod::Ctrl)) != 0;
            const bool alt = (mods & static_cast<int>(AccelMod::Alt)) != 0;
            const bool shift = (event.key.mod & SDL_KMOD_SHIFT) != 0;
            // Letter keycodes are the Unicode values ('a' is 0x61, 'v' is 0x76).
            // The SDLK_a / SDLK_v old-name macros do not compile with this SDL.
            if (ctrl && key == static_cast<SDL_Keycode>('a')) {
                select_field();
                break;
            }
            if (ctrl && key == static_cast<SDL_Keycode>('v')) {
                paste_field();
                break;
            }
            if (!ctrl && !alt) {
                if (accel == AccelKey::Escape) {
                    cancel_dialog();
                    break;
                }
                if (accel == AccelKey::Return) {
                    activate_focus();
                    break;
                }
                if (key == SDLK_BACKSPACE) {
                    backspace_field();
                    break;
                }
                if (accel == AccelKey::Left || accel == AccelKey::Right) {
                    move_field_caret(accel == AccelKey::Left ? -1 : 1, shift, false, false);
                    break;
                }
                if (key == SDLK_HOME || key == SDLK_END) {
                    move_field_caret(0, shift, key == SDLK_HOME, key == SDLK_END);
                    break;
                }
                if (key == SDLK_PAGEUP || key == SDLK_PAGEDOWN) {
                    nudge_file_list(key == SDLK_PAGEUP ? -1 : 1, true, true);
                    break;
                }
                if (key == SDLK_TAB) {
                    move_focus((event.key.mod & SDL_KMOD_SHIFT) != 0 ? -1 : 1);
                    break;
                }
                break;
            }
        }
        if (dialog_ == Dialog::License && accel != AccelKey::Escape && accel != AccelKey::Return &&
            accel != AccelKey::Space && key != SDLK_TAB && accel != AccelKey::Left && accel != AccelKey::Right) {
            const int page = std::max(dp(40), license_view_h_ - dp(40));
            if (accel == AccelKey::Up || accel == AccelKey::Down) {
                scroll_license(accel == AccelKey::Up ? -dp(40) : dp(40));
                break;
            }
            if (key == SDLK_PAGEUP || key == SDLK_PAGEDOWN) {
                scroll_license(key == SDLK_PAGEUP ? -page : page);
                break;
            }
            if (key == SDLK_HOME || key == SDLK_END) {
                license_scroll_ = key == SDLK_HOME ? 0 : license_scroll_max_;
                break;
            }
        }
        if (dialog_ == Dialog::HowToPlay && howto_scroll_max_ > 0 && accel != AccelKey::Escape &&
            accel != AccelKey::Return && accel != AccelKey::Space && key != SDLK_TAB && accel != AccelKey::Left &&
            accel != AccelKey::Right) {
            const int page = std::max(dp(40), howto_view_h_ - dp(40));
            if (accel == AccelKey::Up || accel == AccelKey::Down) {
                howto_scroll_ = std::max(0, std::min(howto_scroll_max_, howto_scroll_ + (accel == AccelKey::Up ? -dp(40) : dp(40))));
                break;
            }
            if (key == SDLK_PAGEUP || key == SDLK_PAGEDOWN) {
                howto_scroll_ = std::max(0, std::min(howto_scroll_max_, howto_scroll_ + (key == SDLK_PAGEUP ? -page : page)));
                break;
            }
            if (key == SDLK_HOME || key == SDLK_END) {
                howto_scroll_ = key == SDLK_HOME ? 0 : howto_scroll_max_;
                break;
            }
        }
        if (dialog_ != Dialog::None && !chord.empty()) {
            // Release nov24 #10: Quit and Save reach through a read-only card
            // (Year in Review, Budget, graphs, help pages). The card closes
            // as Escape would close it, then the command runs. Dialogs with
            // a text field or their own question keep the key.
            const int act = key_act_for_token(binds_, chord);
            const bool card = dialog_ == Dialog::Budget || dialog_ == Dialog::Graphs ||
                              dialog_ == Dialog::Evaluation || dialog_ == Dialog::Info || dialog_ == Dialog::Outcome ||
                              dialog_ == Dialog::Messages || dialog_ == Dialog::Ledger || dialog_ == Dialog::Query ||
                              dialog_ == Dialog::HowToPlay || dialog_ == Dialog::About || dialog_ == Dialog::Controls ||
                              dialog_ == Dialog::Settings || dialog_ == Dialog::License || dialog_ == Dialog::Overlay;
            if (card && !welcome_gate_ && (act == KeyQuit || act == KeySave)) {
                for (int guard = 0; guard < 4 && dialog_ != Dialog::None; ++guard) {
                    cancel_dialog();
                }
                if (dialog_ == Dialog::None) {
                    apply_key_act(act);
                }
                break;
            }
        }
        if (dialog_ != Dialog::None) {
            if (accel == AccelKey::Escape) {
                cancel_dialog();
            } else if (accel == AccelKey::Return || accel == AccelKey::Space) {
                activate_focus();
            } else if (accel == AccelKey::Left || accel == AccelKey::Right) {
                const int direction = accel == AccelKey::Left ? -1 : 1;
                if (dialog_ == Dialog::Controls) {
                    controls_page_ = (controls_page_ + (direction > 0 ? 1 : 2)) % 3;
                    controls_scroll_ = 0;
                    break;
                }
                if (dialog_ == Dialog::Welcome) {
                    step_welcome_focus(accel);
                    break;
                }
                if (focus_is_flat_buttons()) {
                    move_focus(direction, false);
                    break;
                }
                if (dialog_ == Dialog::Graphs && focus_id_ == kGraphPlot) {
                    scrub_graph(direction);
                    break;
                }
                if (!adjust_focused_slider(direction)) {
                    move_focus(direction, false);
                }
            } else if (accel == AccelKey::Up) {
                if (dialog_ == Dialog::Controls && controls_scroll_max_ > 0) {
                    controls_scroll_ = std::max(0, controls_scroll_ - dp(28));
                    break;
                }
                if (dialog_ == Dialog::Welcome) {
                    step_welcome_focus(accel);
                    break;
                }
                if (focus_is_flat_buttons()) {
                    break;
                }
                if (!nudge_dialog_up_down(-1)) {
                    move_focus(-1);
                }
            } else if (accel == AccelKey::Down) {
                if (dialog_ == Dialog::Controls && controls_scroll_max_ > 0) {
                    controls_scroll_ = std::min(controls_scroll_max_, controls_scroll_ + dp(28));
                    break;
                }
                if (dialog_ == Dialog::Welcome) {
                    step_welcome_focus(accel);
                    break;
                }
                if (focus_is_flat_buttons()) {
                    break;
                }
                if (!nudge_dialog_up_down(1)) {
                    move_focus(1);
                }
            } else if (key == SDLK_PAGEUP || key == SDLK_PAGEDOWN) {
                nudge_file_list(key == SDLK_PAGEUP ? -1 : 1, true, true);
            } else if (key == SDLK_HOME || key == SDLK_END) {
                jump_list_edge(key == SDLK_END);
            } else if (key == SDLK_TAB) {
                move_focus((event.key.mod & SDL_KMOD_SHIFT) != 0 ? -1 : 1);
            }
            break;
        }
        if (terrain_edit_ && dialog_ == Dialog::None && !menu_.open()) {
            // The terrain editor has no menu, city tools or speeds. Its own
            // keys, then panning and zoom; nothing else does anything.
            const bool ctrl = (mods & static_cast<int>(AccelMod::Ctrl)) != 0;
            const bool alt = (mods & static_cast<int>(AccelMod::Alt)) != 0;
            if (accel == AccelKey::Escape) {
                if (key_cursor_) {
                    key_cursor_ = false;
                } else {
                    cancel_terrain_editor();
                }
                break;
            }
            if (accel == AccelKey::Return && !alt) {
                if (key_cursor_) {
                    gamepad_use_cursor(true);
                    release_pad_drag();
                } else {
                    complete_terrain_editor();
                }
                break;
            }
#if defined(__APPLE__)
            const bool command = ctrl || (event.key.mod & SDL_KMOD_GUI) != 0;
#else
            const bool command = ctrl;
#endif
            const bool shift = (event.key.mod & SDL_KMOD_SHIFT) != 0;
            if (command && !alt && (letter == 'z' || letter == 'y')) {
                // Undo the last stroke; Ctrl+Y or Ctrl+Shift+Z lays it again.
                step_terrain_history(letter == 'y' || shift);
                break;
            }
            if (!ctrl && !alt && key >= SDLK_1 && key < SDLK_1 + terrain_paint::kPieceCount) {
                select_terrain_piece(static_cast<int>(key - SDLK_1));
                break;
            }
            if (!ctrl && !alt && letter == 'b') {
                set_terrain_brush(terrain_brush_ >= terrain_paint::kBrushLarge ? terrain_paint::kBrushSmall
                                                                                : terrain_paint::kBrushLarge);
                break;
            }
            if (!alt) {
                const ZoomAction zoom = zoom_action(gdk_key(key), gdk_mods(event.key.mod));
                if (zoom == ZoomAction::In || zoom == ZoomAction::Out) {
                    zoom_by(zoom == ZoomAction::In ? 2 : -2);
                    break;
                }
            }
            const bool arrow =
                accel == AccelKey::Left || accel == AccelKey::Right || accel == AccelKey::Up || accel == AccelKey::Down;
            if (arrow && ctrl && !alt) {
                if (!key_cursor_) {
                    key_cursor_ = true;
                    cursor_x_ = static_cast<float>(view_x_ + view_w_ / 2.0);
                    cursor_y_ = static_cast<float>(view_y_ + view_h_ / 2.0);
                }
                step_cursor_on_map(accel == AccelKey::Left ? -1 : accel == AccelKey::Right ? 1 : 0,
                                   accel == AccelKey::Up ? -1 : accel == AccelKey::Down ? 1 : 0);
                break;
            }
            if (arrow && !alt) {
                if (accel == AccelKey::Left) {
                    scroll_x_ -= map_.tile_size() * 2;
                } else if (accel == AccelKey::Right) {
                    scroll_x_ += map_.tile_size() * 2;
                } else if (accel == AccelKey::Up) {
                    scroll_y_ -= map_.tile_size() * 2;
                } else {
                    scroll_y_ += map_.tile_size() * 2;
                }
                clamp_scroll();
            }
            break;
        }
        if (accel == AccelKey::F10 && !menu_.open()) {
            menu_.open_first();
            break;
        }
        if (menu_.handle_key(accel, mods, letter)) {
            if (menu_.activated == Action::RecentIndex && menu_.activated_recent >= 0 &&
                menu_.activated_recent < static_cast<int>(recent_.size())) {
                queued_path_ = recent_[static_cast<std::size_t>(menu_.activated_recent)];
                request_with_save(AfterSave::OpenPath);
            } else if (menu_.activated != Action::None) {
                apply_action(menu_.activated);
            }
            break;
        }
        if (!menu_.open() && take_bound_key(key, mods)) {
            break;
        }
        if (!menu_.open() && dialog_ == Dialog::None && !welcome_gate_ && !chord.empty() && chord == "ctrl+z" &&
            key_act_for_token(binds_, chord) < 0) {
            // Release nov24 #18: undo the last build or bulldoze stroke.
            apply_action(Action::Undo);
            break;
        }
        if (mods == 0 && !menu_.open() && active_field() == nullptr) {
            const int keyed = tool_index_for_key(letter);
            if (keyed >= 0) {
                select_tool(keyed);
                break;
            }
        }
        if ((mods & static_cast<int>(AccelMod::Alt)) == 0) {
            const Action action = menu_table::accel_action(accel, mods);
            if (action != Action::None) {
                apply_action(action);
                break;
            }
            const ZoomAction zoom = zoom_action(gdk_key(key), gdk_mods(event.key.mod));
            if (zoom == ZoomAction::In) {
                zoom_by(2);
                break;
            }
            if (zoom == ZoomAction::Out) {
                zoom_by(-2);
                break;
            }
        }
        if (accel == AccelKey::Escape && dialog_ == Dialog::None && !menu_.open() && overlay_on_) {
            return_from_overlay();
            break;
        }
        if (notice_sticky_ && accel == AccelKey::Escape && !menu_.open()) {
            dismiss_background_notice();
            break;
        }
        if ((mods & static_cast<int>(AccelMod::Ctrl)) != 0 && (mods & static_cast<int>(AccelMod::Alt)) == 0 &&
            (accel == AccelKey::Left || accel == AccelKey::Right || accel == AccelKey::Up || accel == AccelKey::Down)) {
            if (!key_cursor_) {
                key_cursor_ = true;
                cursor_x_ = static_cast<float>(view_x_ + view_w_ / 2.0);
                cursor_y_ = static_cast<float>(view_y_ + view_h_ / 2.0);
            }
            const int step_x = accel == AccelKey::Left ? -1 : accel == AccelKey::Right ? 1 : 0;
            const int step_y = accel == AccelKey::Up ? -1 : accel == AccelKey::Down ? 1 : 0;
            step_cursor_on_map(step_x, step_y);
            break;
        }
        if (accel == AccelKey::Return && key_cursor_) {
            gamepad_use_cursor(true);
            release_pad_drag();
            break;
        }
        if (accel == AccelKey::Escape && key_cursor_ && !overlay_on_) {
            key_cursor_ = false;
            break;
        }
        // Last in the chain: nothing else wanted Escape, so drop the tool.
        if (accel == AccelKey::Escape && dialog_ == Dialog::None && !menu_.open()) {
            escape_to_inspect();
            break;
        }
        if (accel == AccelKey::Space) {
            toggle_pause();
            break;
        }
        if (accel == AccelKey::Left) {
            scroll_x_ -= map_.tile_size() * 2;
        } else if (accel == AccelKey::Right) {
            scroll_x_ += map_.tile_size() * 2;
        } else if (accel == AccelKey::Up) {
            scroll_y_ -= map_.tile_size() * 2;
        } else if (accel == AccelKey::Down) {
            scroll_y_ += map_.tile_size() * 2;
        }
        clamp_scroll();
        break;
    }
    case SDL_EVENT_TEXT_INPUT:
        if (event.text.text != nullptr) {
            type_text(event.text.text);
        }
        break;
    case SDL_EVENT_GAMEPAD_ADDED:
        open_gamepad_id(event.gdevice.which, false);
        break;
    case SDL_EVENT_GAMEPAD_REMOVED:
        forget_gamepad(event.gdevice.which);
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: {
        open_gamepad_id(event.gbutton.which, true);
        gamepad_nav_ = true;
        sync_pointer_cursor();
        const auto button = static_cast<SDL_GamepadButton>(event.gbutton.button);
        const int pact = pad_act_for_button(binds_, static_cast<int>(button));
        if (dialog_ == Dialog::Bindings && bind_listen_ && pad_button_rebindable(static_cast<int>(button))) {
            if (pact == PadCancel || pact == PadBack) {
                bind_listen_ = false;
                break;
            }
            offer_bind_pad(static_cast<int>(button));
            break;
        }
        if (pact == PadConfirm && modal_blocks_pad()) {
            break;
        }
        if (pact == PadMenu) {
            if (dialog_ != Dialog::None && focus_id_ >= kOsk && focus_id_ < kOsk + 64) {
                if (dialog_ == Dialog::NewCity) {
                    on_dialog_button(new_page_ == 0 ? kNext : kGenerate);
                } else if (dialog_ == Dialog::Rename) {
                    on_dialog_button(kRename);
                } else if (dialog_ == Dialog::Files && files_save_) {
                    on_dialog_button(kSave);
                } else {
                    on_dialog_button(kOk);
                }
                break;
            }
            if (active_field() != nullptr &&
                (focus_id_ == kFieldName || focus_id_ == kFieldSeed || (focus_id_ >= kOsk && focus_id_ < kOsk + 64))) {
                if (dialog_ == Dialog::Files && files_save_ && focus_id_ == kFieldName) {
                    on_dialog_button(kSave);
                    break;
                }
                activate_focus();
                break;
            }
            if (dialog_ != Dialog::None) {
                activate_dialog_start();
            } else if (terrain_edit_) {
                // Start is Map Complete; the editor has no menu.
                close_terrain_editor(true);
            } else if (!menu_.open()) {
                menu_.open_first();
            } else {
                menu_.close();
            }
            break;
        }
        if (pact == PadCancel || pact == PadBack) {
            const bool typing = dialog_ != Dialog::None &&
                                (focus_id_ == kFieldName || focus_id_ == kFieldSeed ||
                                 (focus_id_ >= kOsk && focus_id_ < kOsk + 64));
            if (typing) {
                // The untouched "auto" seed is the default, not something the
                // player typed. B leaves the land page instead of erasing it.
                if (dialog_ == Dialog::NewCity && new_page_ > 0 && focus_id_ == kFieldSeed && field_b_ == "auto") {
                    cancel_dialog();
                    break;
                }
                // B deletes while there is text before the caret. When nothing
                // can be deleted, B leaves the field. The next B closes.
                std::string *field = active_field();
                if (field != nullptr && field_backspace_would_delete(*field, field_caret_, field_anchor_)) {
                    backspace_field();
                } else {
                    leave_text_field();
                }
                break;
            }
            if (notice_sticky_ && dialog_ == Dialog::None && !menu_.open()) {
                dismiss_background_notice();
                break;
            }
            if (overlay_on_ && dialog_ == Dialog::None && !menu_.open()) {
                return_from_overlay();
                break;
            }
            if (menu_.open()) {
                menu_.handle_key(AccelKey::Escape, 0, 0);
            } else if (dialog_ != Dialog::None) {
                cancel_dialog();
            } else if (terrain_edit_) {
                // B ends a held stroke first, then leaves like Cancel.
                if (pad_dragging_ || pointer_on_map_) {
                    release_pad_drag();
                } else {
                    cancel_terrain_editor();
                }
            } else if (pact == PadBack) {
                // Back's last step matches Escape: end the stroke, Inspect.
                escape_to_inspect();
            } else if (pad_dragging_ || pointer_on_map_) {
                release_pad_drag();
            } else if (tool_index_ != kToolCount - 1) {
                // B puts the build tool away, as Escape and right-click do
                // (Deck hardware notes, Nov 25). A stroke in progress ends
                // first, so the tiles already laid stay.
                shoulder_hold_dir_ = 0;
                shoulder_preview_ = -1;
                escape_to_inspect();
            }
            break;
        }
        if (pact == PadConfirm) {
            if (menu_.open()) {
                menu_.handle_key(AccelKey::Return, 0, 0);
                if (menu_.activated == Action::RecentIndex && menu_.activated_recent >= 0 &&
                    menu_.activated_recent < static_cast<int>(recent_.size())) {
                    queued_path_ = recent_[static_cast<std::size_t>(menu_.activated_recent)];
                    request_with_save(AfterSave::OpenPath);
                } else if (menu_.activated != Action::None) {
                    apply_action(menu_.activated);
                }
            } else if (dialog_ != Dialog::None) {
                activate_focus();
            } else {
                gamepad_use_cursor(true);
            }
            break;
        }
        if (pact == PadQuery) {
            if (active_field() != nullptr) {
                backspace_field();
            } else if (dialog_ == Dialog::Bindings && focus_id_ >= kListItem && focus_id_ < kListItem + 64) {
                clear_bind_row(true);
            } else if (terrain_edit_) {
                // No Inspect in the editor: X takes back the last stroke
                // (review nov25 #12; undo used to be keyboard-only).
                if (dialog_ == Dialog::None && !menu_.open() && !pad_dragging_) {
                    step_terrain_history(false);
                }
            } else if (dialog_ == Dialog::None && !menu_.open()) {
                select_tool(kToolCount - 1);
            }
            break;
        }
        if (pact == PadPause) {
            if (show_osk() && active_field() != nullptr &&
                (focus_id_ == kFieldName || focus_id_ == kFieldSeed || (focus_id_ >= kOsk && focus_id_ < kOsk + 64))) {
                type_text(" ");
            } else if (dialog_ == Dialog::NewCity && new_page_ == 1) {
                if (confirm_drop_terrain(kNewTerrain)) {
                    reroll_terrain();
                }
            } else if (terrain_edit_ && dialog_ == Dialog::None && !menu_.open()) {
                // Y switches the brush between 1x1 and 3x3.
                set_terrain_brush(terrain_brush_ >= terrain_paint::kBrushLarge ? terrain_paint::kBrushSmall
                                                                                : terrain_paint::kBrushLarge);
            } else if (dialog_ == Dialog::None && !menu_.open()) {
                y_hold_ = true;
                y_hold_fresh_ = true;
                y_hold_ms_ = 0;
                y_hold_fired_ = false;
            }
            break;
        }
        if (pact == PadOverlay && dialog_ == Dialog::None && !menu_.open() && terrain_edit_) {
            // No data map in the editor: L3 puts back a stroke X took away.
            if (!pad_dragging_) {
                step_terrain_history(true);
            }
            break;
        }
        if (pact == PadOverlay && dialog_ == Dialog::None && !menu_.open() && !terrain_edit_) {
            overlay_on_ = !overlay_on_;
            break;
        }
        if (pact == PadCenter && dialog_ == Dialog::None && !menu_.open()) {
            center_on_cursor();
            break;
        }
        if ((pact == PadPrevTool || pact == PadNextTool) && dialog_ == Dialog::License && !menu_.open()) {
            const int page = std::max(dp(40), license_view_h_ - dp(40));
            scroll_license(pact == PadPrevTool ? -page : page);
            break;
        }
        if ((pact == PadPrevTool || pact == PadNextTool) && dialog_ == Dialog::HowToPlay && howto_scroll_max_ > 0 &&
            !menu_.open()) {
            const int page = std::max(dp(40), howto_view_h_ - dp(40));
            howto_scroll_ = std::max(0, std::min(howto_scroll_max_, howto_scroll_ + (pact == PadPrevTool ? -page : page)));
            break;
        }
        if (pact == PadPrevTool || pact == PadNextTool) {
            const int dir = pact == PadPrevTool ? -1 : 1;
            if (!menu_.open() && dialog_ != Dialog::None && adjust_focused_slider(dir, 5)) {
                break;
            }
            if (!menu_.open() && dialog_ == Dialog::None) {
                if (terrain_edit_) {
                    cycle_tool(dir);
                } else {
                    int preview = tool_index_ + dir;
                    if (preview < 0) {
                        preview = kToolCount - 1;
                    }
                    if (preview >= kToolCount) {
                        preview = 0;
                    }
                    shoulder_preview_ = preview;
                    shoulder_hold_dir_ = dir;
                    shoulder_hold_fresh_ = true;
                    shoulder_hold_ms_ = 0;
                    shoulder_hold_steps_ = 0;
                }
            }
            break;
        }
        if (button == SDL_GAMEPAD_BUTTON_DPAD_UP || button == SDL_GAMEPAD_BUTTON_DPAD_DOWN ||
            button == SDL_GAMEPAD_BUTTON_DPAD_LEFT || button == SDL_GAMEPAD_BUTTON_DPAD_RIGHT) {
            if (!pad_dragging_) {
                apply_pad_direction(button);
                nav_repeat_button_ = button;
                nav_repeat_fresh_ = true;
                pad_feel::repeat_arm(nav_repeat_);
            }
            break;
        }
        break;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_UP: {
        const auto button = static_cast<SDL_GamepadButton>(event.gbutton.button);
        if (pad_act_for_button(binds_, static_cast<int>(button)) == PadConfirm) {
            modal_swallow_pad_ = false;
            release_pad_drag();
        }
        if (button == nav_repeat_button_) {
            nav_repeat_button_ = SDL_GAMEPAD_BUTTON_INVALID;
            pad_feel::repeat_clear(nav_repeat_);
        }
        {
            const int up_act = pad_act_for_button(binds_, static_cast<int>(button));
            if ((up_act == PadPrevTool && shoulder_hold_dir_ < 0) || (up_act == PadNextTool && shoulder_hold_dir_ > 0)) {
                if (shoulder_preview_ >= 0 && dialog_ == Dialog::None && !menu_.open() && !terrain_edit_) {
                    select_tool(shoulder_preview_);
                }
                shoulder_hold_dir_ = 0;
                shoulder_hold_fresh_ = false;
                shoulder_hold_ms_ = 0;
                shoulder_hold_steps_ = 0;
                shoulder_preview_ = -1;
            }
        }
        if (pad_act_for_button(binds_, static_cast<int>(button)) == PadPause) {
            if (y_hold_ && !y_hold_fired_ && dialog_ == Dialog::None && !menu_.open()) {
                toggle_pause();
                note_speed_feedback();
            }
            y_hold_ = false;
            y_hold_fresh_ = false;
            y_hold_ms_ = 0;
            y_hold_fired_ = false;
        }
        break;
    }
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        const float norm = std::max(-1.0f, std::min(1.0f, event.gaxis.value / 32767.0f));
        {
            // Only a real push takes over from the mouse or trackpad. Noise
            // under the dead zone, or a light trigger touch, used to hide the
            // pointer and move the hover to the pad cursor (Deck review #5).
            const SDL_GamepadAxis axis = static_cast<SDL_GamepadAxis>(event.gaxis.axis);
            const bool trigger = axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
            const bool active = pad_ != nullptr && SDL_GetGamepadID(pad_) == event.gaxis.which;
            float pair = 0.0f;
            if (active) {
                if (axis == SDL_GAMEPAD_AXIS_LEFTX) {
                    pair = raw_ly_;
                } else if (axis == SDL_GAMEPAD_AXIS_LEFTY) {
                    pair = raw_lx_;
                } else if (axis == SDL_GAMEPAD_AXIS_RIGHTX) {
                    pair = raw_ry_;
                } else if (axis == SDL_GAMEPAD_AXIS_RIGHTY) {
                    pair = raw_rx_;
                }
            }
            const bool wakes = pad_feel::axis_wakes(trigger, norm, pair);
            open_gamepad_id(event.gaxis.which, wakes);
            if (!wakes && !active) {
                // Another pad's resting noise must not move this one's values.
                break;
            }
        }
        if (event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX) {
            raw_lx_ = norm;
        } else if (event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY) {
            raw_ly_ = norm;
        } else if (event.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHTX) {
            raw_rx_ = norm;
        } else if (event.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHTY) {
            raw_ry_ = norm;
        } else if (event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER) {
            trig_l_ = std::max(0.0f, norm);
        } else if (event.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) {
            trig_r_ = std::max(0.0f, norm);
        }
        pad_feel::stick_axes(raw_lx_, raw_ly_, stick_x_, stick_y_);
        pad_feel::stick_axes(raw_rx_, raw_ry_, pan_x_, pan_y_);
        if (stick_x_ != 0.0f || stick_y_ != 0.0f || pan_x_ != 0.0f || pan_y_ != 0.0f) {
            gamepad_nav_ = true;
        }
        break;
    }
    case SDL_EVENT_FINGER_DOWN:
    case SDL_EVENT_FINGER_MOTION:
    case SDL_EVENT_FINGER_UP:
    case SDL_EVENT_FINGER_CANCELED: {
        touch_used_ = true;
        const float x = event.tfinger.x * static_cast<float>(win_w_);
        const float y = event.tfinger.y * static_cast<float>(win_h_);
        if (event.type == SDL_EVENT_FINGER_DOWN && notice_sticky_ && notice_bar_h_ > 0 && x >= notice_bar_x_ &&
            x < notice_bar_x_ + notice_bar_w_ && y >= notice_bar_y_ && y < notice_bar_y_ + notice_bar_h_) {
            dismiss_background_notice();
            break;
        }
        const bool down = event.type == SDL_EVENT_FINGER_DOWN;
        const bool cancel = event.type == SDL_EVENT_FINGER_CANCELED;
        const bool up = event.type == SDL_EVENT_FINGER_UP || cancel;
        if (down) {
            fingers_.push_back(Finger{event.tfinger.fingerID, x, y});
        } else if (up) {
            fingers_.erase(std::remove_if(fingers_.begin(), fingers_.end(),
                                          [&](const Finger &finger) { return finger.id == event.tfinger.fingerID; }),
                           fingers_.end());
            // Touch does not send a mouse-up. Drop the scrollbar drag here.
            list_dragging_ = false;
        } else {
            for (Finger &finger : fingers_) {
                if (finger.id == event.tfinger.fingerID) {
                    finger.x = x;
                    finger.y = y;
                }
            }
        }
        if (menu_.open() && dialog_ == Dialog::None) {
            pointer_x_ = x;
            pointer_y_ = y;
            if (down) {
                on_hotspot(hit(pointer_x_, pointer_y_), pointer_x_, pointer_y_);
            }
            if (up && fingers_.empty()) {
                reset_touch_state();
            }
            break;
        }
        // 8px. A shorter move is still a tap. Past that, the drag builds.
        constexpr float kTouchArm2 = 8.0f * 8.0f;
        if (fingers_.size() >= 2) {
            // A second finger is not a tap on the list row under the first.
            if (list_touch_row_) {
                list_touch_dragged_ = true;
            }
            // Pending: nothing was built, so cancel. Armed: end the stroke
            // and keep the tiles. Never restore a map or the treasury.
            if (touch_armed_) {
                map_.release();
                pointer_on_map_ = false;
                pointer_down_ = false;
            }
            touch_pending_ = false;
            touch_armed_ = false;
            touch_minimap_ = false;
            touch_panning_ = false;
            touch_slider_id_ = 0;
            const float dx = fingers_[0].x - fingers_[1].x;
            const float dy = fingers_[0].y - fingers_[1].y;
            const float dist = std::sqrt(dx * dx + dy * dy);
            const float cx = (fingers_[0].x + fingers_[1].x) * 0.5f;
            const float cy = (fingers_[0].y + fingers_[1].y) * 0.5f;
            if (!(pinch_dist_ > 1.0f)) {
                pinch_dist_ = dist;
            } else if (event.type == SDL_EVENT_FINGER_MOTION && dialog_ == Dialog::None) {
                scroll_x_ -= (cx - pointer_x_);
                scroll_y_ -= (cy - pointer_y_);
                clamp_scroll();
                const int pinch = pinch_zoom_step(dist, pinch_dist_);
                if (pinch > 0) {
                    zoom_by(2, cx, cy);
                } else if (pinch < 0) {
                    zoom_by(-2, cx, cy);
                }
            }
            pointer_x_ = cx;
            pointer_y_ = cy;
        } else if (up && fingers_.empty()) {
            // The finger is already gone, so this must not look at fingers_.
            pointer_x_ = x;
            pointer_y_ = y;
            // A list row selects on lift. Crossing 8px is a drag: it only scrolled.
            if (!cancel && list_touch_row_ && !list_touch_dragged_) {
                const float dx = x - list_touch_origin_x_;
                const float dy = y - list_touch_origin_y_;
                if (dx * dx + dy * dy <= kTouchArm2 &&
                    (dialog_ == Dialog::Files || dialog_ == Dialog::Scenario || dialog_ == Dialog::Messages)) {
                    const int id = hit(x, y);
                    if (id >= kListItem && id < kListItem + 64) {
                        on_hotspot(id, x, y);
                    }
                }
            }
            if (!cancel && touch_pending_ && !touch_armed_) {
                const float dx = x - touch_down_x_;
                const float dy = y - touch_down_y_;
                if (dx * dx + dy * dy <= kTouchArm2 && dialog_ == Dialog::None && !menu_.open()) {
                    map_.press(map_local_x(touch_down_x_), map_local_y(touch_down_y_));
                    map_.release();
                }
            } else if (touch_armed_) {
                map_.release();
                pointer_on_map_ = false;
                pointer_down_ = false;
            }
            reset_touch_state();
        } else if (up) {
            // One finger of a pinch lifted. The one still down is not a tap.
            list_touch_dragged_ = true;
            pinch_dist_ = 0;
            touch_pending_ = false;
            touch_armed_ = false;
            touch_minimap_ = false;
            pointer_down_ = false;
            if (pointer_on_map_) {
                map_.release();
                if (!terrain_edit_) {
                    session_.end_tool_stroke();
                }
                pointer_on_map_ = false;
            }
        } else if (fingers_.size() == 1) {
            pinch_dist_ = 0;
            pointer_x_ = fingers_[0].x;
            pointer_y_ = fingers_[0].y;
            if (down) {
                pointer_down_ = true;
                list_touch_row_ = false;
                list_touch_dragged_ = false;
                const int id = hit(pointer_x_, pointer_y_);
                const bool list_dialog =
                    dialog_ == Dialog::Files || dialog_ == Dialog::Scenario || dialog_ == Dialog::Messages;
                if (id == kPaletteId && dialog_ == Dialog::None) {
                    press_palette(pointer_x_ - side_x_, pointer_y_ - pal_y_);
                } else if (id == kMinimapId && dialog_ == Dialog::None) {
                    touch_pending_ = false;
                    touch_armed_ = false;
                    touch_minimap_ = true;
                    minimap_.press(pointer_x_ - mini_x_, pointer_y_ - mini_y_, mini_w_, mini_h_);
                } else if (id == kMapId && dialog_ == Dialog::None) {
                    touch_minimap_ = false;
                    touch_pending_ = true;
                    touch_armed_ = false;
                    touch_panning_ = false;
                    touch_slider_id_ = 0;
                    touch_down_x_ = pointer_x_;
                    touch_down_y_ = pointer_y_;
                    touch_down_ticks_ = SDL_GetTicks();
                } else if (id >= kSlider && id < kSlider + 8) {
                    touch_slider_id_ = id;
                    focus_id_ = id;
                    on_hotspot(id, pointer_x_, pointer_y_);
                } else if (list_dialog && id >= kListItem && id < kListItem + 64) {
                    // Selection waits for the lift, so a drag cannot change it.
                    list_touch_row_ = true;
                    list_touch_origin_x_ = x;
                    list_touch_origin_y_ = y;
                } else {
                    on_hotspot(id, pointer_x_, pointer_y_);
                }
                if (list_dialog) {
                    list_touch_y_ = y;
                }
                // A finger on the License text drags it; buttons still tap.
                license_touch_y_ = -1.0f;
                if (dialog_ == Dialog::License && !is_dialog_button(id) && x >= license_view_x_ &&
                    x < license_view_x_ + license_view_w_ && y >= license_view_y_ &&
                    y < license_view_y_ + license_view_h_) {
                    license_touch_y_ = y;
                }
            } else if (event.type == SDL_EVENT_FINGER_MOTION && dialog_ == Dialog::License &&
                       license_touch_y_ >= 0.0f) {
                // Finger up moves the text up, like a phone.
                const int moved = static_cast<int>(license_touch_y_ - y);
                if (moved != 0) {
                    scroll_license(moved);
                    license_touch_y_ = y;
                }
            } else if (event.type == SDL_EVENT_FINGER_MOTION && touch_slider_id_ != 0) {
                on_hotspot(touch_slider_id_, pointer_x_, pointer_y_);
            } else if (event.type == SDL_EVENT_FINGER_MOTION && touch_panning_) {
                scroll_x_ -= pointer_x_ - touch_pan_x_;
                scroll_y_ -= pointer_y_ - touch_pan_y_;
                touch_pan_x_ = pointer_x_;
                touch_pan_y_ = pointer_y_;
                clamp_scroll();
            } else if (event.type == SDL_EVENT_FINGER_MOTION && touch_minimap_) {
                minimap_.drag(pointer_x_ - mini_x_, pointer_y_ - mini_y_, mini_w_, mini_h_);
            } else if (event.type == SDL_EVENT_FINGER_MOTION &&
                       (dialog_ == Dialog::Files || dialog_ == Dialog::Scenario || dialog_ == Dialog::Messages) &&
                       list_touch_y_ >= 0.0f) {
                const float row_step =
                    static_cast<float>(std::max(1, (deck_ || touch_used_) ? std::max(dp(48), 48) : dp(32)));
                const int rows = static_cast<int>((y - list_touch_y_) / row_step);
                if (list_dragging_) {
                    // The thumb follows the finger, the same as a mouse drag
                    // on the track. Finger down moves the list down.
                    on_hotspot(kListScroll, pointer_x_, pointer_y_);
                } else {
                    if (list_touch_row_) {
                        const float dx = x - list_touch_origin_x_;
                        const float dy = y - list_touch_origin_y_;
                        if (dx * dx + dy * dy > kTouchArm2) {
                            list_touch_dragged_ = true;
                        }
                    }
                    // A row that has not crossed 8px is still a tap. Anything
                    // else only scrolls; the highlighted city stays put.
                    if ((!list_touch_row_ || list_touch_dragged_) && rows != 0) {
                        scroll_open_list(-rows);
                        list_touch_y_ += static_cast<float>(rows) * row_step;
                    }
                }
            } else if (event.type == SDL_EVENT_FINGER_MOTION && touch_pending_ && !touch_armed_) {
                const float dx = pointer_x_ - touch_down_x_;
                const float dy = pointer_y_ - touch_down_y_;
                if (dx * dx + dy * dy > kTouchArm2) {
                    const ToolDef *tool = tool_by_index(tool_index_);
                    // The terrain brush paints like any tool; Inspect pans.
                    const bool query = !terrain_edit_ && (tool == nullptr || tool->engine_id == TOOL_QUERY);
                    const Uint32 held = SDL_GetTicks() - touch_down_ticks_;
                    // A plain drag pans. Holding still, then dragging, lays tiles.
                    if (!query && held >= 350) {
                        arm_touch_tool();
                    } else {
                        touch_pending_ = false;
                        touch_panning_ = true;
                        scroll_x_ -= pointer_x_ - touch_down_x_;
                        scroll_y_ -= pointer_y_ - touch_down_y_;
                        touch_pan_x_ = pointer_x_;
                        touch_pan_y_ = pointer_y_;
                        clamp_scroll();
                    }
                }
            } else if (event.type == SDL_EVENT_FINGER_MOTION && touch_armed_) {
                map_.motion(map_local_x(pointer_x_), map_local_y(pointer_y_), true);
            }
        }
        break;
    }
    default:
        break;
    }
}
