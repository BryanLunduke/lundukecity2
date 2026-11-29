// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Bryan Lunduke
// See COPYING and NOTICE.

#include "shell_state.hpp"
#include "layout_mode.hpp"

#include "city_tail.hpp"
#include "view_math.hpp"
#include "osk_layout.hpp"
#include "dialog_layout.hpp"
#include "file_list.hpp"
#include "text_edit.hpp"
#include "list_scroll.hpp"
#include "redraw.hpp"
#include "text_paint.hpp"
#include "tile_atlas.hpp"
#include "version.hpp"
#include "ui_scale.hpp"
#include "placement_hint.hpp"
#include "theme.hpp"
#include "tools.hpp"

#include "micropolis.h"

#include <cmath>
#include <csignal>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

void Shell::run_review_checks()
{
    auto fail = [&](const std::string &message) {
        ran_ok_ = false;
        smoke_error_ = message;
    };

    // C1: rows past the first screen are selectable, and the scroll offset
    // follows the selection. D-pad, wheel and Page Down share this path.
    files_.clear();
    for (int i = 0; i < 40; ++i) {
        files_.push_back("city-" + std::to_string(i) + ".cty");
    }
    files_save_ = false;
    dialog_ = Dialog::Files;
    list_index_ = 0;
    list_scroll_ = 0;
    files_visible_ = 10;
    focus_id_ = kListItem;
    if (!nudge_file_list(1, true, true) || list_index_ != 9) {
        fail("page down should move a full screen, index " + std::to_string(list_index_));
        return;
    }
    if (!nudge_file_list(30, false, true)) {
        fail("forced nudge did not move the file list");
        return;
    }
    reveal_file_list();
    if (list_index_ < 20 || list_scroll_ > list_index_ || list_index_ >= list_scroll_ + files_visible_) {
        fail("row " + std::to_string(list_index_) + " is not inside the scrolled window starting at " +
             std::to_string(list_scroll_));
        return;
    }
    const int before = list_index_;
    focus_id_ = kListItem + (list_index_ - list_scroll_);
    if (!nudge_file_list(-1, false, false) || list_index_ != before - 1) {
        fail("d-pad up on the list should move the selection");
        return;
    }
    // A click on the last visible row selects that file, not the row number.
    list_scroll_ = 21;
    list_index_ = 21;
    on_hotspot(kListItem + 4, 0, 0);
    if (list_index_ != 25) {
        fail("clicking visible row 4 while scrolled to 21 should select file 25, got " + std::to_string(list_index_));
        return;
    }
    // The Load footer follows the focused control. Cancel must not keep
    // saying that Enter opens a city.
    focus_id_ = kCancel;
    const std::string load_cancel = dialog_title_hint();
    if (load_cancel.find("cancels") == std::string::npos || load_cancel.find("opens") != std::string::npos) {
        fail("Load hint while Cancel is focused: " + load_cancel);
        return;
    }
    focus_id_ = kListItem;
    const std::string load_row_hint = dialog_title_hint();
    if (load_row_hint.find("opens") == std::string::npos) {
        fail("Load hint while a file is focused: " + load_row_hint);
        return;
    }
    dialog_ = Dialog::None;

    // Backspace clears a focused remap row before it is listening, and the
    // Query button clears the pad column. A swap note is not an error.
    {
        const std::string saved_pause = binds_.key[KeyPause];
        const int saved_confirm = binds_.pad[PadConfirm];
        const bool saved_pad = gamepad_nav_;
        dialog_ = Dialog::Bindings;
        list_index_ = 0;
        focus_id_ = kListItem;
        bind_listen_ = false;
        gamepad_nav_ = false;
        binds_.key[KeyPause] = "k";
        clear_bind_row(false);
        if (!binds_.key[KeyPause].empty() || !dialog_note_ok_ || dialog_error_ != "Binding cleared.") {
            fail("Backspace on a focused row did not clear Pause");
            binds_.key[KeyPause] = saved_pause;
            binds_.pad[PadConfirm] = saved_confirm;
            gamepad_nav_ = saved_pad;
            dialog_ = Dialog::None;
            return;
        }
        const std::string key_hint = dialog_title_hint();
        if (key_hint.find("Backspace") == std::string::npos || key_hint.find("listens") == std::string::npos) {
            fail("remap hint for a focused row: " + key_hint);
            binds_.key[KeyPause] = saved_pause;
            binds_.pad[PadConfirm] = saved_confirm;
            gamepad_nav_ = saved_pad;
            dialog_ = Dialog::None;
            return;
        }
        gamepad_nav_ = true;
        focus_id_ = kListItem;
        const std::string pad_hint = dialog_title_hint();
        if (pad_hint.find("clears") == std::string::npos || pad_hint.find("  ") != std::string::npos) {
            fail("pad remap hint: " + pad_hint);
            binds_.key[KeyPause] = saved_pause;
            binds_.pad[PadConfirm] = saved_confirm;
            gamepad_nav_ = saved_pad;
            dialog_ = Dialog::None;
            return;
        }
        focus_id_ = kOk;
        const std::string keep_hint = dialog_title_hint();
        if (keep_hint.find("keeps these") == std::string::npos || keep_hint.find("  ") != std::string::npos ||
            keep_hint.find(". ") == std::string::npos) {
            fail("remap hint while OK is focused: " + keep_hint);
            binds_.key[KeyPause] = saved_pause;
            binds_.pad[PadConfirm] = saved_confirm;
            gamepad_nav_ = saved_pad;
            dialog_ = Dialog::None;
            return;
        }
        list_index_ = kBindRowCount - 1; // Inspect, the last row
        const int saved_query = binds_.pad[PadQuery];
        clear_bind_row(true);
        if (binds_.pad[PadQuery] != -1 || !dialog_note_ok_) {
            fail("the Query button did not clear Query");
            binds_.key[KeyPause] = saved_pause;
            binds_.pad[PadConfirm] = saved_confirm;
            binds_.pad[PadQuery] = saved_query;
            gamepad_nav_ = saved_pad;
            dialog_ = Dialog::None;
            return;
        }
        focus_id_ = kListItem;
        const std::string cleared_hint = dialog_title_hint();
        if (cleared_hint.find("clears") != std::string::npos || cleared_hint.find("  ") != std::string::npos) {
            fail("a cleared Query button was still named: " + cleared_hint);
            binds_.key[KeyPause] = saved_pause;
            binds_.pad[PadConfirm] = saved_confirm;
            binds_.pad[PadQuery] = saved_query;
            gamepad_nav_ = saved_pad;
            dialog_ = Dialog::None;
            return;
        }
        list_index_ = 1;
        const int confirm_before = binds_.pad[PadConfirm];
        clear_bind_row(true);
        if (binds_.pad[PadConfirm] != confirm_before || dialog_note_ok_ ||
            dialog_error_.find("stay bound") == std::string::npos) {
            fail("Confirm was cleared");
            binds_.key[KeyPause] = saved_pause;
            binds_.pad[PadConfirm] = saved_confirm;
            binds_.pad[PadQuery] = saved_query;
            gamepad_nav_ = saved_pad;
            dialog_ = Dialog::None;
            return;
        }
        list_index_ = 2;
        clear_bind_row(true);
        list_index_ = 3;
        clear_bind_row(true);
        if (binds_.pad[PadCancel] < 0 || binds_.pad[PadBack] < 0) {
            fail("Cancel or Back was cleared");
            binds_.key[KeyPause] = saved_pause;
            binds_.pad[PadConfirm] = saved_confirm;
            binds_.pad[PadQuery] = saved_query;
            gamepad_nav_ = saved_pad;
            dialog_ = Dialog::None;
            return;
        }
        focus_id_ = kListItem;
        binds_.key[KeyPause] = saved_pause;
        binds_.pad[PadConfirm] = saved_confirm;
        binds_.pad[PadQuery] = saved_query;
        gamepad_nav_ = saved_pad;
        bind_listen_ = false;
        dialog_error_.clear();
        dialog_note_ok_ = false;
        dialog_ = Dialog::None;
    }

    // H1: Budget Cancel restores the rates from when the window opened,
    // including outside a tax year where the sliders apply live.
    apply_action(Action::Budget);
    if (dialog_ != Dialog::Budget || budget_is_tax_) {
        fail("budget did not open for an ordinary year");
        return;
    }
    const int opened_tax = open_tax_;
    const bool dirty_before = session_.dirty();
    tax_ = opened_tax + 5 > 20 ? 20 : opened_tax + 5;
    session_.set_tax(tax_);
    on_dialog_button(kCancel);
    if (dialog_ != Dialog::None || session_.tax() != opened_tax) {
        fail("budget cancel kept tax " + std::to_string(session_.tax()) + " opened at " + std::to_string(opened_tax));
        return;
    }
    if (session_.dirty() != dirty_before) {
        fail("cancelling Budget changed whether the city is unsaved");
        return;
    }
    files_save_ = true;
    dialog_ = Dialog::Files;
    field_a_ = ".cty";
    field_caret_ = 0;
    field_anchor_ = 0;
    focus_id_ = kFieldName;
    {
        SDL_Event back{};
        back.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        back.gbutton.button = SDL_GAMEPAD_BUTTON_EAST;
        back.gbutton.down = true;
        handle_event(back);
    }
    if (dialog_ != Dialog::Files || field_a_ != ".cty") {
        fail("B on a Save name that cannot be deleted closed the dialog");
        return;
    }
    if (focus_id_ == kFieldName || (focus_id_ >= kOsk && focus_id_ < kOsk + 64)) {
        fail("B on a Save name that cannot be deleted left the caret trapped");
        return;
    }
    dialog_ = Dialog::None;

    // Extending a road from its last tile must not keep "Cannot build here."
    {
        int rx = -1;
        int ry = -1;
        for (int y = 2; y < CitySession::kWorldH - 2 && rx < 0; ++y) {
            for (int x = 2; x < CitySession::kWorldW - 6; ++x) {
                bool open = true;
                for (int i = 0; i < 5; ++i) {
                    if ((session_.map_value(x + i, y) & 0x03ff) != 0) {
                        open = false;
                        break;
                    }
                }
                if (open) {
                    rx = x;
                    ry = y;
                    break;
                }
            }
        }
        if (rx < 0) {
            fail("no clear land for the road-end drag");
            return;
        }
        const int road = tool_by_index(1)->engine_id;
        session_.use_tool(road, rx + 3, ry);
        session_.end_tool_stroke();
        const auto before = session_.funds();
        session_.use_tool(road, rx + 3, ry);
        if (session_.message() != "Cannot build here.") {
            fail("starting on an existing road did not report the block");
            return;
        }
        session_.drag_tool(road, rx + 3, ry, rx, ry);
        session_.end_tool_stroke();
        if (session_.funds() != before - 30) {
            fail("dragging off the end of a road did not lay three tiles");
            return;
        }
        if (session_.message() == "Cannot build here.") {
            fail("a road that was built still says Cannot build here");
            return;
        }
        render();
        if (shown_message_ == "Cannot build here.") {
            fail("the status line kept Cannot build here after the road was built");
            return;
        }
        session_.use_tool(road, rx + 3, ry);
        if (session_.message() != "Cannot build here.") {
            fail("a blocked tile with nothing new built stayed silent");
            return;
        }
        session_.end_tool_stroke();
    }

    const bool pause_was = pause_unfocused_;
    open_dialog(Dialog::Settings);
    focus_id_ = kReset;
    {
        SDL_Event start{};
        start.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        start.gbutton.button = SDL_GAMEPAD_BUTTON_START;
        start.gbutton.down = true;
        handle_event(start);
    }
    if (pause_unfocused_ != pause_was) {
        fail("Start toggled the focused Pause when unfocused switch");
        return;
    }
    if (dialog_ != Dialog::None) {
        fail("Start did not confirm Settings");
        return;
    }
    open_dialog(Dialog::Graphs);
    {
        SDL_Event start{};
        start.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        start.gbutton.button = SDL_GAMEPAD_BUTTON_START;
        start.gbutton.down = true;
        handle_event(start);
    }
    if (dialog_ != Dialog::Graphs) {
        fail("Start closed a dialog that has no OK");
        return;
    }
    if (dialog_title_hint().find("confirms") != std::string::npos) {
        fail("a close-only dialog promises Start or A confirms");
        return;
    }
    close_dialog();

    // H2: Save from the unsaved prompt on a city with no file must keep the
    // action that was waiting (Quit, New City, Load, ...).
    after_save_ = AfterSave::Quit;
    apply_action(Action::Save);
    if (after_save_ != AfterSave::Quit || (dialog_ != Dialog::Files && dialog_ != Dialog::FileWait)) {
        fail("save-as from the quit prompt dropped the pending quit");
        return;
    }
    after_save_ = AfterSave::Nothing;
    close_dialog();

    // H3: a failed save from the quit prompt must not make the next save quit.
    after_save_ = AfterSave::Quit;
    save_generation_ = city_generation_;
    finish_save("/no/such/lunduke-city-dir/city.cty");
    if (after_save_ != AfterSave::Nothing || dialog_ != Dialog::SaveError || quitting_) {
        fail("failed quit-save left the game armed to quit");
        return;
    }
    on_dialog_button(kOk);
    if (quitting_ || after_save_ != AfterSave::Nothing) {
        fail("dismissing the save error quit the game");
        return;
    }

    // H4: a missing tile sheet is reported once, not every frame.
    const int attempts = tile_atlas().load_attempts();
    tile_atlas().ensure_loaded();
    tile_atlas().ensure_loaded();
    if (tile_atlas().load_attempts() != attempts) {
        fail("map tiles were opened more than once");
        return;
    }
    if (!tile_atlas().loaded() && tile_atlas().load_error().find("tiles.png") == std::string::npos) {
        fail("missing tiles did not name tiles.png");
        return;
    }

    // The look toggle repaints the map from the other sheet and round-trips
    // through the settings text. Classic pixels come back unchanged. A fresh
    // settings file now opens in SVGA, so force Classic before sampling.
    {
        if (!tile_atlas().set_look(0)) {
            fail("Classic tiles did not load");
            return;
        }
        drawn_look_ = 0;
        map_.invalidate_all();
        unsigned char classic_px[16 * 16 * 4];
        tile_atlas().blit(0, classic_px, 16 * 4);
        map_.sync();
        const int before_blits = map_.last_sync_blits();
        if (!tile_atlas().svga_available() || !tile_atlas().set_look(true)) {
            fail("SVGA tiles did not load");
            return;
        }
        drawn_look_ = 1;
        unsigned char svga_px[16 * 16 * 4];
        tile_atlas().blit(0, svga_px, 16 * 4);
        if (std::memcmp(classic_px, svga_px, sizeof(classic_px)) == 0) {
            fail("SVGA look did not change the ground tile");
            return;
        }
        map_.invalidate_all();
        map_.sync();
        if (map_.last_sync_blits() < 1 || map_.last_sync_blits() < before_blits) {
            fail("switching look did not redraw the map");
            return;
        }
        minimap_.sync();
        ui_scale::StoredSettings saved;
        saved.look = 1;
        const ui_scale::StoredSettings restored = ui_scale::settings_parse(ui_scale::settings_text(saved));
        if (restored.look != 1) {
            fail("SVGA look did not persist");
            return;
        }
        const ui_scale::StoredSettings absent = ui_scale::settings_parse("ui_scale=1\n");
        if (absent.look != -1) {
            fail("a settings file without look should stay unset");
            return;
        }
        tile_atlas().set_look(0);
        drawn_look_ = 0;
        unsigned char back[16 * 16 * 4];
        tile_atlas().blit(0, back, 16 * 4);
        if (std::memcmp(classic_px, back, sizeof(classic_px)) != 0) {
            fail("Classic look did not restore the ground tile");
            return;
        }
        map_.invalidate_all();
        map_.sync();
    }

    // A missing SVGA sheet is Classic on screen. Picking SVGA, or quitting,
    // must not write that fallback over a stored SVGA choice.
    {
        if (!tile_atlas().svga_available()) {
            fail("SVGA sheet was already missing");
            return;
        }
        tile_atlas().forget_svga();
        const int stored_look = loaded_.look;
        loaded_.look = 1;
        set_look_preference(loaded_.look == 1 ? Look::Svga : Look::Classic);
        if (drawn_look_ != 0 || tile_atlas().use_svga() || look_pref_.setting() != 1) {
            fail("loading SVGA with no sheet stored Classic");
            return;
        }
        apply_action(Action::SvgaLook);
        if (drawn_look_ != 0 || tile_atlas().use_svga() || look_pref_.setting() != 1) {
            fail("picking SVGA with no sheet stored Classic");
            return;
        }
        apply_action(Action::ClassicLook);
        if (drawn_look_ != 0 || tile_atlas().use_svga() || look_pref_.setting() != 0) {
            fail("picking Classic did not store Classic");
            return;
        }
        set_look_preference(Look::Svga);
        if (drawn_look_ != 0 || look_pref_.setting() != 1) {
            fail("quitting would replace a stored SVGA choice with Classic");
            return;
        }
        if (!tile_atlas().recall_svga() || !tile_atlas().svga_available()) {
            fail("SVGA sheet could not be restored");
            return;
        }
        set_look_preference(Look::Classic);
        loaded_.look = stored_look;
        if (drawn_look_ != 0 || tile_atlas().use_svga()) {
            fail("Classic did not come back after the missing-sheet check");
            return;
        }
    }

    // The Spooky sheet still builds and still changes the park tile and the
    // night ground (blank tile 955 matches; 956 up is church art), but the
    // player can no longer pick it: Spooky is SVGA on screen and in settings.
    {
        if (!tile_atlas().spooky_available() || !tile_atlas().set_look(1)) {
            fail("SVGA sheet was not ready for the Spooky compare");
            return;
        }
        unsigned char svga_park[16 * 16 * 4];
        unsigned char svga_dirt[16 * 16 * 4];
        unsigned char svga_blank[16 * 16 * 4];
        tile_atlas().blit(40, svga_park, 16 * 4);
        tile_atlas().blit(0, svga_dirt, 16 * 4);
        tile_atlas().blit(955, svga_blank, 16 * 4);
        if (!tile_atlas().set_look(2) || !tile_atlas().use_spooky()) {
            fail("Spooky tiles did not load");
            return;
        }
        drawn_look_ = 2;
        unsigned char spooky_park[16 * 16 * 4];
        unsigned char spooky_dirt[16 * 16 * 4];
        unsigned char spooky_blank[16 * 16 * 4];
        tile_atlas().blit(40, spooky_park, 16 * 4);
        tile_atlas().blit(0, spooky_dirt, 16 * 4);
        tile_atlas().blit(955, spooky_blank, 16 * 4);
        if (std::memcmp(svga_park, spooky_park, sizeof(svga_park)) == 0) {
            fail("Spooky look did not change the park tile");
            return;
        }
        if (std::memcmp(svga_dirt, spooky_dirt, sizeof(svga_dirt)) == 0) {
            fail("Spooky look did not change the ground tile");
            return;
        }
        if (std::memcmp(svga_blank, spooky_blank, sizeof(svga_blank)) != 0) {
            fail("Spooky look changed the blank tile");
            return;
        }
        map_.invalidate_all();
        map_.sync();
        minimap_.sync();
        ui_scale::StoredSettings saved;
        saved.look = 2;
        const ui_scale::StoredSettings restored = ui_scale::settings_parse(ui_scale::settings_text(saved));
        if (restored.look != 2) {
            fail("Spooky look did not persist");
            return;
        }
        // Spooky is no longer offered. A saved or requested Spooky look is
        // SVGA on screen and in settings.txt. The art stays on disk.
        set_look_preference(Look::Spooky);
        if (drawn_look_ != 1 || tile_atlas().use_spooky() || look_pref_.setting() != 1) {
            fail("a requested Spooky look did not become SVGA");
            return;
        }
        apply_action(Action::SpookyLook);
        if (drawn_look_ != 1 || tile_atlas().use_spooky() || look_pref_.setting() != 1) {
            fail("the old Spooky action did not become SVGA");
            return;
        }
        if (look_from_setting(2) != Look::Svga) {
            fail("a saved Spooky look did not load as SVGA");
            return;
        }
        set_look_preference(Look::Classic);
        if (drawn_look_ != 0 || tile_atlas().use_svga() || tile_atlas().use_spooky()) {
            fail("Classic did not come back after the Spooky check");
            return;
        }
    }

    // H5: headless play stays at the classic size and a 1x scale. A saved
    // window must not be written from the test, and a short laptop work area
    // must shrink the default window.
    if (std::abs(ui_scale_ - 1.0f) > 0.01f || font_ui_ != "Sans 13") {
        fail("headless UI scale should stay 1, got " + font_ui_);
        return;
    }
    if (win_w_ != 1280 || win_h_ != 800) {
        fail("headless window should stay 1280x800");
        return;
    }
    // Leaving fullscreen lays the UI out to the windowed size on that frame.
    {
        note_window_geometry();
        const int remembered_w = normal_w_;
        const int remembered_h = normal_h_;
        toggle_fullscreen();
        toggle_fullscreen();
        render();
        if (win_w_ != 1280 || win_h_ != 800 || normal_w_ != remembered_w || normal_h_ != remembered_h) {
            fail("leaving fullscreen did not lay out at the windowed size");
            return;
        }
        if (view_y_ != menu_h_ + band_h_ || view_y_ + view_h_ > win_h_ || view_x_ + view_w_ > win_w_) {
            fail("leaving fullscreen left the view outside the window");
            return;
        }
        bool menu_in_window = false;
        for (const Hotspot &hot : hot_) {
            if (hot.id == kMenuTitle && hot.y >= 0 && hot.y + hot.h <= menu_h_ && hot.x >= 0 && hot.x + hot.w <= win_w_) {
                menu_in_window = true;
            }
        }
        if (!menu_in_window) {
            fail("the menu bar is outside the restored window");
            return;
        }
    }
    if (allow_saved_settings()) {
        fail("review run would persist window settings");
        return;
    }
    // Slate is the default desktop look; Light keeps the classic layout; the
    // handheld layout gives the map the whole screen with a quick bar.
    {
        auto find_hot = [](const std::vector<Hotspot> &hots, int id, double) -> const Hotspot * {
            for (auto it = hots.rbegin(); it != hots.rend(); ++it) {
                if (it->id == id) {
                    return &*it;
                }
            }
            return nullptr;
        };
        const int tool_before = tool_index_;
        if (!slate_ || band_h_ <= 0 || palette_.header() <= 0 || handheld_) {
            fail("the Slate desktop layout is not the default");
            return;
        }
        {
            // The desktop minimap sits over the map's top-right corner, as in
            // the handheld layout, and the toolbar ends above the status line.
            const Hotspot *mini = find_hot(hot_, kMinimapId, 0);
            if (mini == nullptr || mini->x < view_x_ + view_w_ / 2.0 || mini->x + mini->w > view_x_ + view_w_ ||
                mini->y < view_y_ || mini->y > view_y_ + dp(24) ||
                hit(mini->x + mini->w / 2.0, mini->y + mini->h / 2.0) != kMinimapId) {
                fail("the desktop minimap is not over the top-right corner of the map");
                return;
            }
            if (mini_x_ < view_x_ || pal_y_ + palette_.height() > win_h_ - status_h_) {
                fail("the desktop toolbar runs into the status line, or the minimap left the map");
                return;
            }
        }
        slate_ = false;
        apply_skin();
        render();
        if (band_h_ != 0 || view_y_ != menu_h_ || palette_.header() != 0 || status_h_ <= 0 || demand_h_ <= 0) {
            fail("the Light skin did not keep the classic layout");
            return;
        }
        slate_ = true;
        layout_pref_ = static_cast<int>(layout_mode::Handheld);
        apply_skin();
        render();
        if (!handheld_ || view_x_ != 0 || view_y_ != 0 || view_w_ != win_w_ || view_h_ != win_h_ || side_w_ != 0 ||
            status_h_ != 0) {
            fail("the handheld layout does not give the map the whole screen");
            return;
        }
        int quick = 0;
        bool hud = true;
        for (const int id : {kHudMenu, kHudZoomIn, kHudZoomOut, kHudCenter}) {
            if (find_hot(hot_, id, 0) == nullptr) {
                hud = false;
            }
        }
        for (const Hotspot &hot : hot_) {
            if (hot.id >= kQuickTool && hot.id < kQuickTool + kToolCount) {
                ++quick;
                if (hot.x < 0 || hot.x + hot.w > win_w_ || hot.y + hot.h > win_h_ - hint_h_ + 1) {
                    fail("a quick bar button is outside the screen");
                    return;
                }
            }
        }
        if (quick != kToolCount || !hud) {
            fail("the handheld quick bar or touch buttons are missing");
            return;
        }
        const Hotspot *roads = find_hot(hot_, kQuickTool + 1, 0);
        if (roads == nullptr || hit(roads->x + roads->w / 2.0, roads->y + roads->h / 2.0) != kQuickTool + 1) {
            fail("the quick bar Roads button is covered");
            return;
        }
        on_hotspot(kQuickTool + 1, roads->x + roads->w / 2.0, roads->y + roads->h / 2.0);
        if (tool_index_ != 1) {
            fail("tapping Roads on the quick bar did not pick Roads");
            return;
        }
        layout_pref_ = static_cast<int>(layout_mode::Auto);
        apply_skin();
        render();
        if (handheld_ || band_h_ <= 0) {
            fail("Auto picked the handheld layout on a desktop");
            return;
        }
        select_tool(tool_before);
    }
    const ui_scale::Placement laptop = ui_scale::fit_default_window(1280, 800, 0, 0, 1366, 768);
    if (laptop.h + window_fit::kFrameTop + window_fit::kFrameBottom > 768 || laptop.w + 2 * window_fit::kFrameSide > 1366) {
        fail("default window does not fit a 1366x768 work area");
        return;
    }
    const ui_scale::Placement desktop = ui_scale::fit_default_window(1280, 800, 0, 0, 1920, 1080);
    if (desktop.w < 1280 || desktop.h < 800) {
        fail("a 1080p display should not shrink the classic window");
        return;
    }

    // H6: a paused city reuses its frame and does not repaint when nothing changed.
    if (skipped_redraws_ < 1) {
        fail("paused city repainted every frame (" + std::to_string(redraws_) + " draws)");
        return;
    }
    if (surface_builds_ != 1) {
        fail("cairo surface was rebuilt for an unchanged window");
        return;
    }
    if (text_cache_entries() < 1) {
        fail("text layouts were not cached");
        return;
    }
    redraw::Reasons idle;
    if (redraw::needed(idle)) {
        fail("an idle frame asked for a redraw");
        return;
    }
    redraw::Reasons running;
    running.sim_running = true;
    if (!redraw::needed(running)) {
        fail("a running simulation did not ask for a redraw");
        return;
    }
    redraw::Reasons exposed;
    exposed.exposed = true;
    if (!redraw::needed(exposed)) {
        fail("an exposed window did not ask for a redraw");
        return;
    }

    // M1: content-sized dialogs stay inside a Steam Deck and a short laptop window.
    dialog_ = Dialog::NewCity;
    new_page_ = 0;
    focus_id_ = kFieldName;
    field_a_ = "caf\xc3\xa9";
    field_caret_ = static_cast<int>(field_a_.size());
    field_anchor_ = field_caret_;
    backspace_field();
    if (field_a_ != "caf") {
        fail("field backspace split a UTF-8 character");
        return;
    }
    type_text("/");
    if (field_a_ != "caf" || dialog_error_.find("/") == std::string::npos) {
        fail("a slash was accepted in a city name");
        return;
    }
    dialog_error_.clear();
    close_dialog();
    files_.clear();
    files_.push_back("..");
    files_.push_back(".git/");
    files_.push_back("city10.cty");
    std::sort(files_.begin(), files_.end(), file_row_less);
    if (files_.empty() || files_[0] != ".." || file_name_hidden("city.cty")) {
        fail("file list lost the parent row");
        return;
    }
    // M4: Replace-file Cancel keeps the typed name and the folder being browsed.
    field_a_ = "Other";
    files_dir_ = "/tmp";
    after_save_ = AfterSave::Quit;
    dialog_ = Dialog::Overwrite;
    on_dialog_button(kCancel);
    if (field_a_ != "Other" || dialog_ != Dialog::Files || files_dir_ != "/tmp" || after_save_ != AfterSave::Quit) {
        fail("replace-file cancel dropped the typed name");
        return;
    }
    close_dialog();
    after_save_ = AfterSave::Nothing;

    // M5: unplugging clears stick drift, adopts another pad, then pauses.
    if (!attach_test_pad()) {
        return;
    }
    SDL_VirtualJoystickDesc spare;
    SDL_INIT_INTERFACE(&spare);
    spare.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    spare.naxes = SDL_GAMEPAD_AXIS_COUNT;
    spare.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    spare.name = "Lunduke City 2 Spare";
    const SDL_JoystickID spare_id = SDL_AttachVirtualJoystick(&spare);
    const SDL_JoystickID first_id = SDL_GetGamepadID(pad_);
    stick_x_ = 0.9f;
    pan_y_ = -0.6f;
    trig_r_ = 0.5f;
    pad_dragging_ = true;
    speed_ = 2;
    forget_gamepad(first_id);
    if (spare_id == 0 || pad_ == nullptr || SDL_GetGamepadID(pad_) != spare_id || stick_x_ != 0.0f || pan_y_ != 0.0f ||
        trig_r_ != 0.0f || pad_dragging_ || speed_ != 2) {
        fail("unplug did not adopt the spare controller");
        return;
    }
    SDL_DetachVirtualJoystick(first_id);
    forget_gamepad(spare_id);
    if (pad_ != nullptr || speed_ != 0 || stick_x_ != 0.0f || shown_message_ != "Controller disconnected") {
        fail("the last controller unplug did not pause");
        return;
    }
    SDL_DetachVirtualJoystick(spare_id);

    // M7: a closer zoom is kept, the 16px zoom still covers, and the 8px
    // overview is allowed to letterbox so the whole city stays on screen.
    map_.set_tile_size(kMaxMapTile);
    layout();
    if (map_.tile_size() != kMaxMapTile) {
        fail("fitting the map shrank a closer zoom");
        return;
    }
    map_.set_tile_size(kMapTileSource);
    layout();
    if (map_.pixel_width() < view_w_ && map_.tile_size() < kMaxMapTile) {
        fail("the map left an empty band beside the city");
        return;
    }
    map_.set_tile_size(kMapTileOverview);
    layout();
    if (map_.tile_size() != kMapTileOverview || map_.pixel_width() != CitySession::kWorldW * kMapTileOverview) {
        fail("the overview zoom was snapped away from 8px");
        return;
    }
    if (demand_h_ > dp(kMaxDemandPx)) {
        fail("demand gauges stretched with the window");
        return;
    }

    // M8: scenarios past the first screen are reachable.
    dialog_ = Dialog::Scenario;
    scenario_index_ = 0;
    list_index_ = 0;
    list_scroll_ = 0;
    files_visible_ = 3;
    focus_id_ = kListItem;
    if (!nudge_file_list(1, true, true) || scenario_index_ != 2) {
        fail("scenario list did not page");
        return;
    }
    nudge_file_list(20, false, true);
    if (scenario_index_ != CitySession::kScenarioCount - 1 || scenario_index_ < list_scroll_ ||
        scenario_index_ >= list_scroll_ + files_visible_) {
        fail("the last scenario is not on screen");
        return;
    }
    close_dialog();

    // M9: settings cancel restores volume, and a key clears gamepad glyphs.
    volume_ = 40;
    open_volume_ = 80;
    scale_percent_ = 0;
    open_scale_percent_ = 0;
    dialog_ = Dialog::Settings;
    on_dialog_button(kCancel);
    if (volume_ != 80 || dialog_ != Dialog::None) {
        fail("settings cancel did not restore the volume");
        return;
    }
    // Settings names the scale Auto picked: it must match the scale in use
    // when nothing overrides it (review nov18b #14).
    const int auto_percent = auto_scale_percent();
    if (auto_percent < 50 || auto_percent > 400 ||
        (user_scale_ <= 0.05f && scale_env_ <= 0.05f &&
         auto_percent != static_cast<int>(std::lround(ui_scale_ * 100.0f)))) {
        fail("Settings would label Auto with a scale it does not use");
        return;
    }
    const int tax_before = session_.tax();
    session_.set_tax(tax_before == 20 ? 19 : 20);
    recovery_.path = "/no/such/lunduke-recovery.cty";
    dialog_ = Dialog::Recovery;
    on_dialog_button(kRecover);
    if (!session_.needs_save_prompt() || dialog_ != Dialog::Unsaved || after_save_ != AfterSave::Recover) {
        fail("recover replaced an unsaved city without asking");
        return;
    }
    close_dialog();
    after_save_ = AfterSave::Nothing;
    session_.set_tax(tax_before);
    session_.accept_preferences();

    const int zoom_before = map_.tile_size();
    dialog_ = Dialog::About;
    SDL_SetModState(SDL_KMOD_CTRL);
    SDL_Event wheel{};
    wheel.type = SDL_EVENT_MOUSE_WHEEL;
    wheel.wheel.y = 1;
    handle_event(wheel);
    SDL_SetModState(SDL_KMOD_NONE);
    if (map_.tile_size() != zoom_before) {
        fail("ctrl+wheel zoomed behind a dialog");
        return;
    }
    close_dialog();

    dialog_ = Dialog::LoadError;
    sync_title();
    const char *title = SDL_GetWindowTitle(window_);
    if (title == nullptr || std::string(title).find(kProductName) == std::string::npos) {
        fail("the load error dropped the product name from the title");
        return;
    }
    dialog_ = Dialog::None;
    sync_title();

    gamepad_nav_ = true;
    note_keyboard_input();
    if (gamepad_nav_) {
        fail("keyboard input left gamepad hints up");
        return;
    }

    dialog_ = Dialog::None;
    menu_.open_menu = 0;
    menu_.cursor = 2;
    menu_.recent_open = true;
    recent_.clear();
    recent_.push_back(std::string("/home/player/Cities/") + std::string(48, 'W') + ".cty");
    menu_.recent_count = static_cast<int>(recent_.size());
    render();
    const Hotspot *recent_row = nullptr;
    const Hotspot *flyout = nullptr;
    for (const Hotspot &spot : hot_) {
        if (spot.id == kMenuItem + 2) {
            recent_row = &spot;
        }
        if (spot.id == kRecentItem) {
            flyout = &spot;
        }
    }
    // The row hotspot is the menu line. The flyout's first city sits on that
    // line, inset by the panel's 4px padding, and grows past the old 340px cap.
    if (recent_row == nullptr || flyout == nullptr || std::abs(flyout->y - (recent_row->y + 4.0)) > 1.0 ||
        flyout->w < 360 || flyout->w > 1100 || flyout->x < 40) {
        fail("the recent submenu did not follow its row or widen for a long name");
        return;
    }
    menu_.close();
    recent_.clear();

    const auto saved_city = std::filesystem::temp_directory_path() / "lunduke-city2-l6.cty";
    std::filesystem::remove(saved_city);
    if (!session_.save_city_as(saved_city.string()) ||
        !session_.load_city(saved_city.string()) || session_.message() != "Loaded a saved city.") {
        fail("a complete save did not load cleanly");
        return;
    }
    std::ifstream saved_in(saved_city, std::ios::binary);
    std::vector<char> saved_bytes((std::istreambuf_iterator<char>(saved_in)), std::istreambuf_iterator<char>());
    saved_in.close();
    if (saved_bytes.size() <= 27120 || classify_city_path(saved_city.string()) != CityFileKind::Complete) {
        fail("a City 2 save was not recognised as complete");
        return;
    }
    {
        std::ofstream trimmed(saved_city, std::ios::binary | std::ios::trunc);
        trimmed.write(saved_bytes.data(), static_cast<std::streamsize>(saved_bytes.size() - 10));
    }
    if (!session_.load_city(saved_city.string()) || session_.message() == "Loaded a saved city." ||
        session_.message().find("missing") == std::string::npos) {
        fail("a short City 2 tail loaded without a warning");
        return;
    }
    {
        std::ofstream classic(saved_city, std::ios::binary | std::ios::trunc);
        classic.write(saved_bytes.data(), 27120);
    }
    if (!session_.load_city(saved_city.string()) || session_.message() != "Loaded a saved city.") {
        fail("a classic 27120-byte city warned about a missing tail");
        return;
    }
    {
        std::ofstream blank(saved_city, std::ios::binary | std::ios::trunc);
        const std::vector<char> zeros(27120, 0);
        blank.write(zeros.data(), static_cast<std::streamsize>(zeros.size()));
    }
    if (session_.load_city(saved_city.string()) || session_.message().find("Loaded a saved city.") != std::string::npos) {
        fail("an all-zero file loaded as a city");
        return;
    }
    std::filesystem::remove(saved_city);

    // M1: wrapped lines keep their measured height, so headings, fund labels,
    // and the Close button do not share pixels. Checked at 1x and at a scale
    // that wraps the evaluation sentences.
    {
        auto boxes_overlap = [](const TextSpan &a, double bx, double by, double bw, double bh) {
            return a.x < bx + bw - 0.5 && bx < a.x + a.w - 0.5 && a.y < by + bh - 0.5 && by < a.y + a.h - 0.5;
        };
        auto spans_clash = [&]() {
            for (std::size_t i = 0; i < text_spans_.size(); ++i) {
                for (std::size_t j = i + 1; j < text_spans_.size(); ++j) {
                    const TextSpan &b = text_spans_[j];
                    if (boxes_overlap(text_spans_[i], b.x, b.y, b.w, b.h)) {
                        return true;
                    }
                }
            }
            return false;
        };
        auto button_clash = [&]() {
            for (const Hotspot &hot : hot_) {
                const bool button = hot.id == kClose || hot.id == kOk || hot.id == kCancel || hot.id == kCollect;
                if (!button) {
                    continue;
                }
                for (const TextSpan &span : text_spans_) {
                    if (boxes_overlap(span, hot.x, hot.y, hot.w, hot.h)) {
                        return true;
                    }
                }
            }
            return false;
        };
        auto bar_clash = [&]() {
            for (const SliderGeom &slider : sliders_) {
                const double bar_y = slider.y + dp(6);
                const double bar_h = static_cast<double>(dp(16));
                for (const TextSpan &span : text_spans_) {
                    if (boxes_overlap(span, slider.x, bar_y, slider.w, bar_h)) {
                        return true;
                    }
                }
            }
            return false;
        };
        auto apply_scale = [&](float scale) {
            ui_scale_ = scale;
            font_ui_ = ui_scale::scaled_font("Sans", 13, ui_scale_);
            font_body_ = ui_scale::scaled_font("Sans", 14, ui_scale_);
            font_title_ = ui_scale::scaled_font("Sans Bold", 18, ui_scale_);
            font_menu_ = ui_scale::scaled_font("Sans", 13, ui_scale_);
            font_bold_ = ui_scale::scaled_font("Sans Bold", 13, ui_scale_);
        };
        const Dialog checks[] = {Dialog::Evaluation, Dialog::Budget, Dialog::About};
        const char *names[] = {"evaluation", "budget", "about"};
        const float scales[] = {1.0f, 1.77f};
        for (float scale : scales) {
            apply_scale(scale);
            for (int i = 0; i < 3; ++i) {
                dialog_ = checks[i];
                presented_ = false;
                render();
                if (text_spans_.empty()) {
                    fail(std::string(names[i]) + " recorded no text");
                    return;
                }
                if (spans_clash()) {
                    fail(std::string(names[i]) + " text overlaps at scale " + std::to_string(scale));
                    return;
                }
                if (button_clash()) {
                    fail(std::string(names[i]) + " text overlaps a button at scale " + std::to_string(scale));
                    return;
                }
                if (bar_clash()) {
                    fail(std::string(names[i]) + " text overlaps a slider at scale " + std::to_string(scale));
                    return;
                }
            }
        }
        apply_scale(1.0f);
        dialog_ = Dialog::None;
        presented_ = false;
    }

    // Enter opens the highlighted folder or file in the in-window browser.
    {
        const auto root = std::filesystem::temp_directory_path() / "lunduke-city2-enter";
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root / "towns");
        {
            std::ofstream city(root / "Alpha.cty", std::ios::binary);
            city << "not-a-city";
        }
        files_save_ = false;
        files_dir_ = root.string();
        refresh_files();
        dialog_ = Dialog::Files;
        int folder = -1;
        int file = -1;
        for (int i = 0; i < static_cast<int>(files_.size()); ++i) {
            if (files_[static_cast<std::size_t>(i)] == "towns/") {
                folder = i;
            }
            if (files_[static_cast<std::size_t>(i)] == "Alpha.cty") {
                file = i;
            }
        }
        if (folder < 0 || file < 0) {
            std::filesystem::remove_all(root);
            fail("file browser did not list the folder and the city");
            return;
        }
        list_index_ = folder;
        focus_id_ = kListItem;
        activate_file_row();
        if (files_dir_.find("towns") == std::string::npos) {
            std::filesystem::remove_all(root);
            fail("Enter did not open the selected folder");
            return;
        }
        files_dir_ = root.string();
        refresh_files();
        list_index_ = file;
        focus_id_ = kListItem;
        activate_file_row();
        if (dialog_ == Dialog::Files) {
            std::filesystem::remove_all(root);
            fail("Enter did not open the selected file");
            return;
        }
        close_dialog();
        std::filesystem::remove_all(root);
    }

    // The save question is one line at 1280, or a balanced break. "city?" is
    // not left on a line by itself.
    {
        dialog_ = Dialog::Unsaved;
        after_save_ = AfterSave::Load;
        presented_ = false;
        render();
        if (text_spans_.empty() || text_spans_[0].h > static_cast<double>(dp(36))) {
            fail("save prompt left \"city?\" on its own line");
            return;
        }
        close_dialog();
        after_save_ = AfterSave::Nothing;
    }

    // M10: an autosave or recent-list failure stays until the player dismisses it,
    // and the next failure after that is shown again.
    note_background_write_failed("Autosave failed. This city will not be recovered if the game closes.");
    if (!notice_sticky_ || notice_text_.find("Autosave failed") == std::string::npos) {
        fail("autosave failure was not shown");
        return;
    }
    const auto held = notice_until_;
    if (held > std::chrono::steady_clock::now() + std::chrono::seconds(30) ||
        held < std::chrono::steady_clock::now()) {
        fail("autosave failure notice has no short timeout");
        return;
    }
    note_background_write_failed("Autosave failed. This city will not be recovered if the game closes.");
    if (notice_until_ != held) {
        fail("repeating the same failure restarted the notice");
        return;
    }
    dismiss_background_notice();
    if (notice_sticky_ || !notice_text_.empty()) {
        fail("dismiss did not clear the failure notice");
        return;
    }
    note_background_write_failed("Could not update the recent-cities list.");
    if (!notice_sticky_ || notice_text_.find("recent-cities") == std::string::npos) {
        fail("a later failure was not shown again");
        return;
    }
    dismiss_background_notice();

    // M9: a loaded city's speed and disasters do not become the global preferences.
    pref_speed_ = 1;
    pref_disasters_ = 0;
    session_.set_speed(3);
    session_.set_disasters(true);
    restore_play_preferences();
    if (session_.speed() != 1 || session_.disasters() || pref_speed_ != 1 || pref_disasters_ != 0) {
        fail("loading a city replaced the global speed or disasters preference");
        return;
    }
    pref_auto_budget_ = 1;
    pref_auto_bulldoze_ = 1;
    pref_auto_goto_ = 1;
    session_.set_auto_budget(false);
    session_.set_auto_bulldoze(false);
    session_.set_auto_goto(false);
    restore_play_preferences();
    if (!session_.auto_budget() || !session_.auto_bulldoze() || !session_.auto_goto() || pref_auto_budget_ != 1) {
        fail("loading a city replaced the global auto budget, bulldoze, or goto preference");
        return;
    }
    {
        const int old_volume = volume_;
        const bool old_wheel = wheel_zooms_;
        const bool old_pause = pause_unfocused_;
        const int old_look = look_pref_.setting();
        const auto sound_path = std::filesystem::temp_directory_path() / "lunduke-review-sound.cty";
        session_.set_sound_enabled(true);
        session_.set_disasters(true);
        session_.set_auto_budget(false);
        session_.set_auto_bulldoze(false);
        session_.set_auto_goto(false);
        session_.set_speed(3);
        if (!session_.save_city_as(sound_path.string())) {
            fail("could not save a city to check preferences");
            return;
        }
        volume_ = 37;
        wheel_zooms_ = true;
        pause_unfocused_ = true;
        pref_sound_ = 0;
        session_.set_sound_enabled(false);
        sound_.set_muted(true);
        pref_speed_ = 1;
        pref_disasters_ = 0;
        pref_auto_budget_ = 1;
        pref_auto_bulldoze_ = 1;
        pref_auto_goto_ = 1;
        if (!session_.load_city(sound_path.string()) || session_.sound_enabled()) {
            std::filesystem::remove(sound_path);
            fail("loading a city overwrote Mute");
            return;
        }
        restore_play_preferences();
        ui_scale::StoredSettings written;
        written.sound = pref_sound_ >= 0 ? (pref_sound_ != 0 ? 1 : 0) : (session_.sound_enabled() ? 1 : 0);
        written.speed = pref_speed_;
        written.auto_budget = pref_auto_budget_;
        written.disasters = pref_disasters_;
        written.volume = volume_;
        written.wheel_zoom = wheel_zooms_ ? 1 : 0;
        written.pause_unfocused = pause_unfocused_ ? 1 : 0;
        written.look = look_pref_.setting();
        const std::string text = ui_scale::settings_text(written);
        if (session_.sound_enabled() || !sound_.muted() || session_.speed() != 1 || session_.disasters() ||
            !session_.auto_budget() || !session_.auto_bulldoze() || !session_.auto_goto() || volume_ != 37 ||
            !wheel_zooms_ || !pause_unfocused_ || look_pref_.setting() != old_look || pref_sound_ != 0 ||
            text.find("sound=0") == std::string::npos || text.find("sound=1") != std::string::npos ||
            text.find("speed=1") == std::string::npos || text.find("auto_budget=1") == std::string::npos ||
            text.find("disasters=0") == std::string::npos || text.find("volume=37") == std::string::npos) {
            std::filesystem::remove(sound_path);
            fail("a loaded city changed a settings.txt preference: " + text);
            return;
        }
        std::filesystem::remove(sound_path);
        volume_ = old_volume;
        wheel_zooms_ = old_wheel;
        pause_unfocused_ = old_pause;
        pref_sound_ = 1;
        session_.set_sound_enabled(true);
        sound_.set_muted(false);
    }
    files_.clear();
    for (int i = 0; i < 20; ++i) {
        files_.push_back("row-" + std::to_string(i) + ".cty");
    }
    files_save_ = false;
    dialog_ = Dialog::Files;
    list_index_ = 4;
    list_scroll_ = 0;
    files_visible_ = 8;
    focus_id_ = kListItem;
    align_list_focus();
    if (focus_id_ != kListItem + 4) {
        fail("the load list focus is not on the selected row");
        return;
    }
    if (!nudge_file_list(-1, false, false) || list_index_ != 3 || focus_id_ != kListItem + 3) {
        fail("Up moved the orange box off the blue selection");
        return;
    }
    list_index_ = 0;
    list_scroll_ = 0;
    focus_id_ = kListItem;
    if (!nudge_file_list(-1, false, false) || list_index_ != 0 || focus_id_ != kListItem) {
        fail("Up on the first load row left the selection");
        return;
    }
    focus_id_ = kUp;
    if (!nudge_dialog_up_down(1) || focus_id_ != kListItem) {
        fail("Down from Up went to Cancel");
        return;
    }
    dialog_ = Dialog::None;
    session_.set_speed(0);

#ifndef _WIN32
    const auto previous_sigint = std::signal(SIGINT, SIG_DFL);
    std::signal(SIGINT, previous_sigint);
    if (previous_sigint == SIG_ERR || previous_sigint == SIG_DFL || previous_sigint == SIG_IGN) {
        fail("SIGINT is not hooked for autosave");
        return;
    }
#endif

    const auto shot = std::filesystem::temp_directory_path() / "lunduke-city2-l10.png";
    std::filesystem::remove(shot);
    shot_path_ = shot.string();
    render();
    render();
    if (std::filesystem::exists(shot)) {
        std::filesystem::remove(shot);
        fail("a screenshot was written before the last frame");
        return;
    }
    quitting_ = true;
    write_final_shot();
    const bool wrote_shot = std::filesystem::exists(shot);
    std::filesystem::remove(shot);
    quitting_ = false;
    if (!wrote_shot) {
        fail("the last frame was not written to the screenshot");
        return;
    }

    const DialogRect eval_deck = place_dialog(1280, 800, 700, 420, 16);
    const DialogRect budget_short = place_dialog(1024, 640, 640, 470, 16);
    if (eval_deck.y + eval_deck.h > 800 || budget_short.y + budget_short.h > 640 || budget_short.w > 1024 - 32) {
        fail("a content-sized dialog does not fit the small window");
        return;
    }

    // Touch builds like the mouse, and a second finger never restores a map.
    close_dialog();
    session_.set_speed(0);
    speed_ = 0;
    select_tool(1);
    map_.set_tile_size(16);
    center_on_fraction(0.5, 0.5);
    render();
    auto stamp = [&]() {
        unsigned long long hash = 1469598103934665603ull;
        for (int ty = 0; ty < CitySession::kWorldH; ++ty) {
            for (int tx = 0; tx < CitySession::kWorldW; ++tx) {
                hash ^= static_cast<unsigned long long>(static_cast<unsigned>(session_.map_value(tx, ty)));
                hash *= 1099511628211ull;
            }
        }
        return hash;
    };
    auto place = [&](int tx, int ty, float &wx, float &wy) {
        const double ox = snapped_map_origin(view_x_, map_ox_, scroll_x_);
        const double oy = snapped_map_origin(view_y_, map_oy_, scroll_y_);
        wx = static_cast<float>(ox + (tx + 0.5) * map_.tile_size());
        wy = static_cast<float>(oy + (ty + 0.5) * map_.tile_size());
        return wx >= view_x_ + 2 && wx < view_x_ + view_w_ - 2 && wy >= view_y_ + 2 && wy < view_y_ + view_h_ - 2;
    };
    auto finger = [&](Uint32 type, SDL_FingerID id, float wx, float wy) {
        SDL_Event event{};
        event.type = type;
        event.tfinger.type = static_cast<SDL_EventType>(type);
        event.tfinger.fingerID = id;
        event.tfinger.x = wx / static_cast<float>(std::max(1, win_w_));
        event.tfinger.y = wy / static_cast<float>(std::max(1, win_h_));
        event.tfinger.pressure = 1.0f;
        handle_event(event);
    };
    // A rest does not arm. The second finger lands before any 8px move, which
    // is the 0.2s, 0.5s, and 1s cases: time is not part of the decision.
    int rested = 0;
    for (int ty = 8; ty < 70 && rested < 3; ty += 2) {
        for (int tx = 8; tx < 90 && rested < 3; tx += 2) {
            float wx = 0;
            float wy = 0;
            if (!place(tx, ty, wx, wy)) {
                continue;
            }
            const auto funds_before = session_.funds();
            const auto map_before = stamp();
            finger(SDL_EVENT_FINGER_DOWN, 1, wx, wy);
            finger(SDL_EVENT_FINGER_MOTION, 1, wx + 3.0f, wy + 1.0f);
            finger(SDL_EVENT_FINGER_DOWN, 2, wx + 36.0f, wy + 8.0f);
            finger(SDL_EVENT_FINGER_MOTION, 1, wx + 7.0f, wy + 4.0f);
            finger(SDL_EVENT_FINGER_MOTION, 2, wx + 40.0f, wy + 11.0f);
            finger(SDL_EVENT_FINGER_UP, 2, wx + 40.0f, wy + 11.0f);
            finger(SDL_EVENT_FINGER_UP, 1, wx + 7.0f, wy + 4.0f);
            if (session_.funds() != funds_before || stamp() != map_before) {
                fail("a two-finger pan built or changed funds");
                return;
            }
            finger(SDL_EVENT_FINGER_DOWN, 1, wx, wy);
            if (session_.funds() != funds_before) {
                fail("a tap built before the finger lifted");
                return;
            }
            finger(SDL_EVENT_FINGER_UP, 1, wx, wy);
            if (session_.funds() < funds_before) {
                ++rested;
            }
        }
    }
    if (rested < 3) {
        fail("a tap did not build, or a rested second finger could not be checked on real land");
        return;
    }

    int prior_x = -1;
    int prior_y = -1;
    int prior_tile = 0;
    std::int64_t after_prior = 0;
    for (int ty = 8; ty < 70 && prior_x < 0; ty += 3) {
        for (int tx = 8; tx < 90 && prior_x < 0; tx += 3) {
            float wx = 0;
            float wy = 0;
            if (!place(tx, ty, wx, wy)) {
                continue;
            }
            const auto funds_before = session_.funds();
            map_.press(map_local_x(wx), map_local_y(wy));
            map_.release();
            if (session_.funds() < funds_before) {
                prior_x = tx;
                prior_y = ty;
                prior_tile = session_.map_value(tx, ty);
                after_prior = session_.funds();
            }
        }
    }
    if (prior_x < 0) {
        fail("a mouse click did not build a prior stroke");
        return;
    }
    bool kept = false;
    for (int ty = 12; ty < 70 && !kept; ty += 4) {
        for (int tx = 12; tx < 80 && !kept; tx += 4) {
            if (tx == prior_x && ty == prior_y) {
                continue;
            }
            float wx = 0;
            float wy = 0;
            if (!place(tx, ty, wx, wy)) {
                continue;
            }
            const float far_x = wx + static_cast<float>(map_.tile_size() * 2);
            const float far_y = wy;
            if (far_x >= view_x_ + view_w_ - 2) {
                continue;
            }
            finger(SDL_EVENT_FINGER_DOWN, 1, wx, wy);
            // A plain drag pans. Holding still, then dragging, lays the line.
            touch_down_ticks_ = SDL_GetTicks() - 400;
            finger(SDL_EVENT_FINGER_MOTION, 1, far_x, far_y);
            if (session_.funds() >= after_prior) {
                finger(SDL_EVENT_FINGER_UP, 1, far_x, far_y);
                continue;
            }
            const auto after_drag = session_.funds();
            const auto after_map = stamp();
            finger(SDL_EVENT_FINGER_DOWN, 2, far_x - 30.0f, far_y + 24.0f);
            if (session_.funds() != after_drag || stamp() != after_map || session_.map_value(prior_x, prior_y) != prior_tile) {
                fail("a second finger refunded an earlier stroke");
                return;
            }
            finger(SDL_EVENT_FINGER_UP, 1, far_x, far_y);
            finger(SDL_EVENT_FINGER_UP, 2, far_x - 30.0f, far_y + 24.0f);
            if (session_.funds() != after_drag || session_.map_value(prior_x, prior_y) != prior_tile) {
                fail("lifting the fingers changed a finished stroke");
                return;
            }
            kept = true;
        }
    }
    if (!kept) {
        fail("a touch drag did not build before the second finger");
        return;
    }

    const Hotspot *mini = nullptr;
    for (const Hotspot &spot : hot_) {
        if (spot.id == kMinimapId) {
            mini = &spot;
        }
    }
    if (mini == nullptr) {
        fail("the minimap has no hotspot");
        return;
    }
    const float mini_x = static_cast<float>(mini->x + mini->w * 0.5);
    const float mini_y = static_cast<float>(mini->y + mini->h * 0.5);
    finger(SDL_EVENT_FINGER_DOWN, 1, mini_x, mini_y);
    finger(SDL_EVENT_FINGER_UP, 1, mini_x, mini_y);
    const double scroll_after_mini = scroll_x_;
    const float map_x = static_cast<float>(view_x_ + view_w_ * 0.45);
    const float map_y = static_cast<float>(view_y_ + view_h_ * 0.45);
    finger(SDL_EVENT_FINGER_DOWN, 1, map_x, map_y);
    finger(SDL_EVENT_FINGER_MOTION, 1, map_x + 24.0f, map_y);
    const double scroll_jump = scroll_x_ - scroll_after_mini;
    finger(SDL_EVENT_FINGER_UP, 1, map_x + 24.0f, map_y);
    if (scroll_jump > 80.0 || scroll_jump < -80.0) {
        fail("a minimap tap left the next map drag panning the view");
        return;
    }

    const auto previous_map = stamp();
    const auto previous_funds = session_.funds();
    reset_touch_state();
    if (!session_.load_scenario(CitySession::scenario_def(0).id)) {
        fail("could not load a city after the touch session");
        return;
    }
    if (!session_.needs_save_prompt()) {
        fail("a scenario with no save file quit without asking");
        return;
    }
    const bool welcome_was = welcome_gate_;
    welcome_gate_ = false;
    request_with_save(AfterSave::Quit);
    if (dialog_ != Dialog::Unsaved || after_save_ != AfterSave::Quit) {
        fail("quitting a scenario did not ask to save");
        return;
    }
    on_dialog_button(kCancel);
    welcome_gate_ = welcome_was;
    if (quitting_ || dialog_ != Dialog::None) {
        fail("cancel on the scenario save prompt did not stay in the city");
        return;
    }
    render();
    const auto loaded_funds = session_.funds();
    const auto loaded_map = stamp();
    if (loaded_map == previous_map && loaded_funds == previous_funds) {
        fail("the loaded city matches the touch session");
        return;
    }
    const float pinch_x = static_cast<float>(view_x_ + view_w_ * 0.5);
    const float pinch_y = static_cast<float>(view_y_ + view_h_ * 0.5);
    finger(SDL_EVENT_FINGER_DOWN, 1, pinch_x, pinch_y);
    finger(SDL_EVENT_FINGER_DOWN, 2, pinch_x + 48.0f, pinch_y + 12.0f);
    finger(SDL_EVENT_FINGER_MOTION, 1, pinch_x - 10.0f, pinch_y + 6.0f);
    finger(SDL_EVENT_FINGER_MOTION, 2, pinch_x + 70.0f, pinch_y - 16.0f);
    finger(SDL_EVENT_FINGER_UP, 2, pinch_x + 70.0f, pinch_y - 16.0f);
    finger(SDL_EVENT_FINGER_UP, 1, pinch_x - 10.0f, pinch_y + 6.0f);
    if (session_.funds() != loaded_funds || stamp() != loaded_map) {
        fail("a pinch after load changed the loaded city");
        return;
    }
    const std::string meter = session_.scenario_meter();
    const auto pop_at = meter.find("Population ");
    if (pop_at == std::string::npos) {
        fail("the scenario meter has no population");
        return;
    }
    const auto arrow = meter.find(" →", pop_at);
    const std::string number = meter.substr(pop_at + 11, arrow == std::string::npos ? std::string::npos : arrow - (pop_at + 11));
    int digits = 0;
    for (char letter : number) {
        if (letter >= '0' && letter <= '9') {
            ++digits;
        }
    }
    if (digits >= 4 && number.find(',') == std::string::npos) {
        fail("population " + number + " has no thousands separator");
        return;
    }
    if (meter.find('$') != std::string::npos) {
        fail("population goal shows a dollar sign: " + meter);
        return;
    }
    const std::string outcome = session_.scenario_outcome_text(false);
    if (outcome.find("Population ") == std::string::npos || outcome.find('$') != std::string::npos) {
        fail("the scenario result shows population as money: " + outcome);
        return;
    }

    // A touch drag scrolls the Scenario and Load lists. The highlight stays
    // on the row that was already chosen. A short lift is the tap that changes it.
    auto find_row = [&](int id) -> const Hotspot * {
        for (const Hotspot &hot : hot_) {
            if (hot.id == id) {
                return &hot;
            }
        }
        return nullptr;
    };
    dialog_ = Dialog::Scenario;
    scenario_index_ = 6;
    list_index_ = 6;
    list_scroll_ = 0;
    list_scroll_free_ = false;
    focus_id_ = kListItem;
    render();
    const int boston_row = scenario_index_ - list_scroll_;
    const Hotspot *boston = find_row(kListItem + boston_row);
    if (boston == nullptr) {
        fail("Boston is not on the scenario list");
        return;
    }
    const int boston_index = scenario_index_;
    const float boston_x = static_cast<float>(boston->x + boston->w * 0.5);
    const float boston_y = static_cast<float>(boston->y + boston->h * 0.5);
    finger(SDL_EVENT_FINGER_DOWN, 1, boston_x, boston_y);
    finger(SDL_EVENT_FINGER_MOTION, 1, boston_x, boston_y - 96.0f);
    finger(SDL_EVENT_FINGER_UP, 1, boston_x, boston_y - 96.0f);
    if (scenario_index_ != boston_index) {
        fail("a touch drag moved the scenario selection from Boston to " +
             std::string(CitySession::scenario_def(scenario_index_).name));
        return;
    }
    render();
    const int rio_row = 7 - list_scroll_;
    const Hotspot *rio = rio_row >= 0 ? find_row(kListItem + rio_row) : nullptr;
    if (rio == nullptr) {
        fail("Rio is not on the scenario list");
        return;
    }
    const float rio_x = static_cast<float>(rio->x + rio->w * 0.5);
    const float rio_y = static_cast<float>(rio->y + rio->h * 0.5);
    finger(SDL_EVENT_FINGER_DOWN, 1, rio_x, rio_y);
    finger(SDL_EVENT_FINGER_MOTION, 1, rio_x, rio_y + 4.0f);
    finger(SDL_EVENT_FINGER_UP, 1, rio_x, rio_y + 4.0f);
    if (scenario_index_ != 7) {
        fail("a tap did not select Rio");
        return;
    }

    files_.clear();
    for (int i = 0; i < 40; ++i) {
        files_.push_back("city-" + std::to_string(i) + ".cty");
    }
    files_save_ = false;
    dialog_ = Dialog::Files;
    list_index_ = 4;
    list_scroll_ = 0;
    list_scroll_free_ = false;
    focus_id_ = kListItem;
    render();
    if (list_max_scroll(static_cast<int>(files_.size()), std::max(1, files_visible_)) < 1) {
        fail("the load list does not scroll");
        return;
    }
    const int load_row = list_index_ - list_scroll_;
    const Hotspot *load_hot = find_row(kListItem + load_row);
    if (load_hot == nullptr) {
        fail("the load list row is missing");
        return;
    }
    const float load_x = static_cast<float>(load_hot->x + load_hot->w * 0.5);
    const float load_y = static_cast<float>(load_hot->y + load_hot->h * 0.5);
    finger(SDL_EVENT_FINGER_DOWN, 1, load_x, load_y);
    finger(SDL_EVENT_FINGER_MOTION, 1, load_x, load_y - 96.0f);
    finger(SDL_EVENT_FINGER_UP, 1, load_x, load_y - 96.0f);
    if (list_index_ != 4) {
        fail("a touch drag moved the load selection");
        return;
    }
    if (list_scroll_ < 1) {
        fail("a touch drag did not scroll the load list");
        return;
    }
    const Hotspot *other = nullptr;
    int other_index = -1;
    for (const Hotspot &hot : hot_) {
        if (hot.id < kListItem || hot.id >= kListItem + 64) {
            continue;
        }
        const int index = list_scroll_ + (hot.id - kListItem);
        if (index != list_index_ && index >= 0 && index < static_cast<int>(files_.size())) {
            other = &hot;
            other_index = index;
            break;
        }
    }
    if (other == nullptr) {
        fail("the load list has no other row to tap");
        return;
    }
    const float other_x = static_cast<float>(other->x + other->w * 0.5);
    const float other_y = static_cast<float>(other->y + other->h * 0.5);
    finger(SDL_EVENT_FINGER_DOWN, 1, other_x, other_y);
    finger(SDL_EVENT_FINGER_MOTION, 1, other_x + 3.0f, other_y + 3.0f);
    finger(SDL_EVENT_FINGER_UP, 1, other_x + 3.0f, other_y + 3.0f);
    if (list_index_ != other_index) {
        fail("a tap did not select the load row under the finger");
        return;
    }

    // A touch on the scrollbar used to leave the drag flag set. Later drags
    // then moved the highlight, and a mouse move with no button dragged too.
    // The thumb itself follows the finger the same way a mouse drag does.
    files_.clear();
    for (int i = 0; i < 40; ++i) {
        files_.push_back("City" + std::to_string(i) + ".cty");
    }
    files_save_ = false;
    dialog_ = Dialog::Files;
    list_index_ = 4;
    list_scroll_ = 0;
    list_scroll_free_ = false;
    list_dragging_ = false;
    focus_id_ = kListItem;
    render();
    if (list_max_scroll(static_cast<int>(files_.size()), std::max(1, files_visible_)) < 1) {
        fail("the load list does not scroll");
        return;
    }
    const Hotspot *bar = find_row(kListScroll);
    if (bar == nullptr || bar->h < 40.0) {
        fail("the load list has no scrollbar");
        return;
    }
    const float bar_x = static_cast<float>(bar->x + bar->w * 0.5);
    const float bar_top = static_cast<float>(bar->y + 4.0);
    finger(SDL_EVENT_FINGER_DOWN, 1, bar_x, bar_top);
    finger(SDL_EVENT_FINGER_UP, 1, bar_x, bar_top);
    if (list_dragging_) {
        fail("lifting off the scrollbar left the drag flag set");
        return;
    }
    const int held_index = list_index_;
    render();
    const Hotspot *body = find_row(kListItem);
    if (body == nullptr) {
        fail("the load list has no row after a scrollbar touch");
        return;
    }
    const float body_x = static_cast<float>(body->x + body->w * 0.5);
    const float body_y = static_cast<float>(body->y + body->h * 0.5);
    finger(SDL_EVENT_FINGER_DOWN, 1, body_x, body_y);
    finger(SDL_EVENT_FINGER_MOTION, 1, body_x, body_y - 96.0f);
    finger(SDL_EVENT_FINGER_UP, 1, body_x, body_y - 96.0f);
    if (list_index_ != held_index) {
        fail("a touch drag after the scrollbar moved the highlight");
        return;
    }

    // The finger is still down, so only buttonless mouse motion can clear it.
    render();
    const Hotspot *bar_held = find_row(kListScroll);
    if (bar_held == nullptr) {
        fail("the load list scrollbar disappeared");
        return;
    }
    const float held_x = static_cast<float>(bar_held->x + bar_held->w * 0.5);
    const float held_top = static_cast<float>(bar_held->y + 4.0);
    const float held_bottom = static_cast<float>(bar_held->y + bar_held->h - 4.0);
    finger(SDL_EVENT_FINGER_DOWN, 1, held_x, held_top);
    if (!list_dragging_) {
        fail("touching the scrollbar did not start a drag");
        return;
    }
    const int mouse_index = list_index_;
    const int mouse_scroll = list_scroll_;
    int ww = 1;
    int wh = 1;
    int pw = 1;
    int ph = 1;
    SDL_GetWindowSize(window_, &ww, &wh);
    SDL_GetWindowSizeInPixels(window_, &pw, &ph);
    SDL_Event motion{};
    motion.type = SDL_EVENT_MOUSE_MOTION;
    motion.motion.state = 0;
    motion.motion.x = held_x * static_cast<float>(ww) / static_cast<float>(std::max(pw, 1));
    motion.motion.y = held_bottom * static_cast<float>(wh) / static_cast<float>(std::max(ph, 1));
    handle_event(motion);
    if (list_index_ != mouse_index || list_scroll_ != mouse_scroll) {
        fail("mouse motion with no button dragged the list");
        return;
    }
    if (list_dragging_) {
        fail("mouse motion with no button left the scrollbar drag set");
        return;
    }
    finger(SDL_EVENT_FINGER_UP, 1, held_x, held_top);

    // A canceled touch is not a mouse-up either.
    finger(SDL_EVENT_FINGER_DOWN, 1, held_x, held_top);
    finger(SDL_EVENT_FINGER_CANCELED, 1, held_x, held_top);
    if (list_dragging_) {
        fail("a canceled scrollbar touch left the drag flag set");
        return;
    }
    const int cancel_index = list_index_;
    render();
    const Hotspot *after_cancel = find_row(kListItem);
    if (after_cancel == nullptr) {
        fail("the load list has no row after a canceled scrollbar touch");
        return;
    }
    const float cancel_x = static_cast<float>(after_cancel->x + after_cancel->w * 0.5);
    const float cancel_y = static_cast<float>(after_cancel->y + after_cancel->h * 0.5);
    finger(SDL_EVENT_FINGER_DOWN, 1, cancel_x, cancel_y);
    finger(SDL_EVENT_FINGER_MOTION, 1, cancel_x, cancel_y - 96.0f);
    finger(SDL_EVENT_FINGER_UP, 1, cancel_x, cancel_y - 96.0f);
    if (list_index_ != cancel_index) {
        fail("a touch drag after a canceled scrollbar touch moved the highlight");
        return;
    }

    list_index_ = 0;
    list_scroll_ = 0;
    list_scroll_free_ = false;
    list_dragging_ = false;
    focus_id_ = kListItem;
    render();
    const Hotspot *thumb = find_row(kListScroll);
    if (thumb == nullptr || thumb->h < 40.0) {
        fail("the load list scrollbar is missing for the thumb drag");
        return;
    }
    const float thumb_x = static_cast<float>(thumb->x + thumb->w * 0.5);
    const float thumb_top = static_cast<float>(thumb->y + 4.0);
    const float thumb_bottom = static_cast<float>(thumb->y + thumb->h - 4.0);
    finger(SDL_EVENT_FINGER_DOWN, 1, thumb_x, thumb_top);
    const int scroll_at_top = list_scroll_;
    const int index_at_top = list_index_;
    finger(SDL_EVENT_FINGER_MOTION, 1, thumb_x, thumb_bottom);
    finger(SDL_EVENT_FINGER_UP, 1, thumb_x, thumb_bottom);
    if (list_scroll_ <= scroll_at_top || list_index_ <= index_at_top) {
        fail("dragging the scrollbar thumb down did not scroll the list down");
        return;
    }
    if (list_dragging_) {
        fail("lifting after a thumb drag left the drag flag set");
        return;
    }

    dialog_ = Dialog::None;
    list_scroll_free_ = false;
    list_dragging_ = false;

    map_.set_tile_size(kMapTileOverview);
    layout();
    clamp_scroll();
    gamepad_nav_ = true;
    cursor_x_ = static_cast<float>(win_w_ - 1);
    cursor_y_ = static_cast<float>(view_y_ + view_h_ * 0.5);
    clamp_gamepad_cursor(1.0f, 0.0f);
    const double map_right = snapped_map_origin(view_x_, map_ox_, scroll_x_) + map_.pixel_width();
    if (cursor_y_ >= view_y_ && cursor_y_ < view_y_ + view_h_ && cursor_x_ >= map_right - 0.5) {
        fail("the gamepad cursor rests in the right grey band");
        return;
    }
    auto stick_down_stays_on_map = [&](const char *zoom) {
        const double map_bottom = snapped_map_origin(view_y_, map_oy_, scroll_y_) + map_.pixel_height();
        const double limit = std::min(static_cast<double>(view_y_) + view_h_, map_bottom);
        cursor_x_ = static_cast<float>(view_x_ + view_w_ * 0.5);
        cursor_y_ = static_cast<float>(win_h_ - 2);
        clamp_gamepad_cursor(0.0f, 1.0f);
        if (!(cursor_y_ < limit - 0.5)) {
            fail(std::string("the gamepad cursor starts in the hint bar at ") + zoom);
            return false;
        }
        for (int frame = 0; frame < 40; ++frame) {
            const double step = 700.0 * (16.0 / 1000.0);
            cursor_y_ = static_cast<float>(std::min<double>(win_h_ - 1, cursor_y_ + step));
            clamp_gamepad_cursor(0.0f, 1.0f);
        }
        if (!(cursor_y_ < limit - 0.5) || cursor_y_ >= static_cast<float>(view_y_ + view_h_)) {
            fail(std::string("holding the stick down left the map at ") + zoom);
            return false;
        }
        return true;
    };
    if (!stick_down_stays_on_map("8px")) {
        return;
    }
    map_.set_tile_size(32);
    layout();
    clamp_scroll();
    if (!stick_down_stays_on_map("32px")) {
        return;
    }
    gamepad_nav_ = false;

    touch_used_ = true;
    deck_ = false;
    if (context_hint().find("Click builds") != std::string::npos) {
        fail("touch kept the keyboard hint");
        return;
    }
    note_keyboard_input();
    const int hint_tool = tool_index_;
    tool_index_ = 1;
    if (context_hint().find("click to") == std::string::npos) {
        fail("a key did not restore the keyboard hint");
        return;
    }
    // Query (no tool picked) shows no hint at all on the status line.
    tool_index_ = kToolCount - 1;
    if (!context_hint().empty()) {
        fail("Query still shows a status hint: " + context_hint());
        return;
    }
    tool_index_ = hint_tool;
    int key_count = 0;
    const OskKey *keys = osk_keys(key_count);
    int random_key = -1;
    for (int i = 0; i < key_count; ++i) {
        if (keys[i].kind == OskKind::Auto) {
            random_key = i;
        }
    }
    dialog_ = Dialog::NewCity;
    gamepad_nav_ = true;
    focus_id_ = kOsk + random_key;
    if (random_key < 0 || dialog_title_hint().find("types") != std::string::npos) {
        fail("the Random key says it types");
        return;
    }
    dialog_ = Dialog::None;
    gamepad_nav_ = false;

    const std::string stamped = visual_stamp();
    overlay_on_ = !overlay_on_;
    const bool overlay_redraws = visual_stamp() != stamped;
    overlay_on_ = !overlay_on_;
    controls_page_ = 1;
    controls_scroll_ = 40;
    const bool controls_redraw = visual_stamp() != stamped;
    controls_page_ = 0;
    controls_scroll_ = 0;
    const int island_was = new_island_;
    new_island_ = CitySession::kIslandAlways;
    const bool land_redraws = visual_stamp() != stamped;
    new_island_ = island_was;
    if (!overlay_redraws || !controls_redraw || !land_redraws) {
        fail("a paused window change did not ask for a redraw");
        return;
    }

    // Every menu, at the short window heights, can show its first row and
    // its last row, and the keyboard highlight stays on screen.
    {
        const int saved_w = win_w_;
        const int saved_h = win_h_;
        const int sizes[][2] = {{960, 600}, {1011, 601}, {1024, 640}};
        auto row_visible = [&](int column, int index) {
            const int id = kMenuItem + column * 40 + index;
            for (const Hotspot &hot : hot_) {
                if (hot.id != id) {
                    continue;
                }
                if (hot.y + 0.5 < static_cast<double>(menu_h_)) {
                    return false;
                }
                if (hot.y + hot.h > static_cast<double>(menu_h_) + menu_drop_h_ + 1.0) {
                    return false;
                }
                return hot.h >= 8.0;
            }
            return false;
        };
        for (const auto &size : sizes) {
            SDL_SetWindowSize(window_, size[0], size[1]);
            dialog_ = Dialog::None;
            menu_.close();
            render();
            if (win_w_ != size[0] || win_h_ != size[1]) {
                fail("the window did not resize to " + std::to_string(size[0]) + "x" + std::to_string(size[1]));
                SDL_SetWindowSize(window_, saved_w, saved_h);
                render();
                return;
            }
            for (int column = 0; column < menu_table::kColumnCount; ++column) {
                const MenuEntry *items = menu_table::column_items(column);
                const int count = menu_table::column_count(column);
                int first = -1;
                int last = -1;
                for (int i = 0; i < count; ++i) {
                    if (items[i].kind == ItemKind::Separator) {
                        continue;
                    }
                    if (first < 0) {
                        first = i;
                    }
                    last = i;
                }
                menu_.open_menu = column;
                menu_.cursor = first;
                menu_.recent_open = false;
                menu_scroll_ = 0;
                menu_scroll_menu_ = -3;
                menu_scroll_cursor_ = -3;
                render();
                if (!row_visible(column, first)) {
                    fail("the first row of menu " + std::to_string(column) + " is hidden at " +
                         std::to_string(size[0]) + "x" + std::to_string(size[1]));
                    menu_.close();
                    SDL_SetWindowSize(window_, saved_w, saved_h);
                    render();
                    return;
                }
                if (menu_h_ + menu_drop_h_ > static_cast<double>(win_h_) + 1.0) {
                    fail("menu " + std::to_string(column) + " runs off the window at " + std::to_string(size[0]) +
                         "x" + std::to_string(size[1]));
                    menu_.close();
                    SDL_SetWindowSize(window_, saved_w, saved_h);
                    render();
                    return;
                }
                if (column == 1 && size[0] == 1024 && size[1] == 640 && !row_visible(column, last)) {
                    fail("SVGA Look is off the Options menu at 1024x640");
                    menu_.close();
                    SDL_SetWindowSize(window_, saved_w, saved_h);
                    render();
                    return;
                }
                for (int i = 0; i < count; ++i) {
                    if (items[i].kind == ItemKind::Separator) {
                        continue;
                    }
                    menu_.cursor = i;
                    menu_scroll_cursor_ = -3;
                    render();
                    if (!row_visible(column, i)) {
                        fail("menu " + std::to_string(column) + " row " + std::to_string(i) +
                             " is off screen at " + std::to_string(size[0]) + "x" + std::to_string(size[1]));
                        menu_.close();
                        SDL_SetWindowSize(window_, saved_w, saved_h);
                        render();
                        return;
                    }
                }
                menu_.cursor = first;
                menu_scroll_cursor_ = first;
                menu_scroll_menu_ = column;
                menu_scroll_ = 0;
                render();
                for (int step = 0; step < 80; ++step) {
                    scroll_menu_by(1);
                }
                render();
                if (!row_visible(column, last)) {
                    fail("the wheel cannot bring the last row of menu " + std::to_string(column) + " on screen at " +
                         std::to_string(size[0]) + "x" + std::to_string(size[1]));
                    menu_.close();
                    SDL_SetWindowSize(window_, saved_w, saved_h);
                    render();
                    return;
                }
                for (int step = 0; step < 80; ++step) {
                    scroll_menu_by(-1);
                }
                render();
                if (!row_visible(column, first)) {
                    fail("the wheel cannot bring the first row of menu " + std::to_string(column) + " on screen at " +
                         std::to_string(size[0]) + "x" + std::to_string(size[1]));
                    menu_.close();
                    SDL_SetWindowSize(window_, saved_w, saved_h);
                    render();
                    return;
                }
            }
        }
        menu_.close();
        SDL_SetWindowSize(window_, saved_w, saved_h);
        render();
    }

    // Escape on the year-end budget closes the year. Taxes are collected.
    // A budget opened from the menu still restores its sliders instead.
    {
        if (!session_.load_scenario(CitySession::scenario_def(0).id)) {
            fail("Dullsville did not load for the year-end budget");
            return;
        }
        session_.set_auto_budget(false);
        session_.set_simulation_paused(false);
        session_.set_speed(3);
        speed_ = 3;
        int guard = 0;
        while (!session_.budget_pending() && guard < 2000) {
            session_.tick();
            ++guard;
        }
        if (!session_.budget_pending()) {
            fail("a year passed without opening the budget");
            return;
        }
        const auto before = session_.funds();
        const auto flow = session_.budget().cash_flow;
        dialog_ = Dialog::Budget;
        budget_is_tax_ = true;
        open_tax_ = session_.tax();
        open_road_ = session_.budget().road_percent;
        open_police_ = session_.budget().police_percent;
        open_fire_ = session_.budget().fire_percent;
        tax_ = open_tax_;
        road_ = open_road_;
        police_ = open_police_;
        fire_ = open_fire_;
        on_dialog_button(kCancel);
        if (dialog_ != Dialog::None || session_.budget_pending() || session_.funds() != before + flow) {
            fail("Escape on the year-end budget left the taxes uncollected");
            return;
        }
        session_.set_speed(0);
        speed_ = 0;
    }

    // New City land page: Up and Down stay in the column. Left and Right
    // still walk the row. The same rule covers the rows under the grid.
    {
        close_dialog();
        dialog_ = Dialog::NewCity;
        new_page_ = 1;
        field_a_ = "Harbor";
        field_b_ = "auto";
        field_caret_ = static_cast<int>(field_b_.size());
        field_anchor_ = field_caret_;
        focus_id_ = kChoice;
        render();
        auto press_key = [&](SDL_Keycode key) {
            SDL_Event event{};
            event.type = SDL_EVENT_KEY_DOWN;
            event.key.key = key;
            event.key.down = true;
            event.key.mod = SDL_KMOD_NONE;
            handle_event(event);
        };
        auto press_pad = [&](SDL_GamepadButton button) {
            SDL_Event event{};
            event.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
            event.gbutton.button = button;
            event.gbutton.down = true;
            handle_event(event);
        };
        for (int option = 0; option < 3; ++option) {
            focus_id_ = kChoice + option;
            for (int group = 0; group < 4; ++group) {
                const bool use_key = option == 1;
                if (use_key) {
                    press_key(SDLK_DOWN);
                } else {
                    press_pad(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
                }
                const int expect = kChoice + (group + 1) * 10 + option;
                if (focus_id_ != expect) {
                    fail("Down from column " + std::to_string(option) + " row " + std::to_string(group) +
                         " landed on " + std::to_string(focus_id_));
                    return;
                }
            }
            for (int group = 4; group > 0; --group) {
                if (option == 2) {
                    press_key(SDLK_UP);
                } else {
                    press_pad(SDL_GAMEPAD_BUTTON_DPAD_UP);
                }
                const int expect = kChoice + (group - 1) * 10 + option;
                if (focus_id_ != expect) {
                    fail("Up from column " + std::to_string(option) + " row " + std::to_string(group) +
                         " landed on " + std::to_string(focus_id_));
                    return;
                }
            }
        }
        focus_id_ = kChoice;
        press_pad(SDL_GAMEPAD_BUTTON_DPAD_UP);
        if (focus_id_ != kChoice) {
            fail("Up from the first land row left the column");
            return;
        }
        press_key(SDLK_RIGHT);
        if (focus_id_ != kChoice + 1) {
            fail("Right did not step along the land row");
            return;
        }
        press_pad(SDL_GAMEPAD_BUTTON_DPAD_LEFT);
        if (focus_id_ != kChoice) {
            fail("Left did not step back along the land row");
            return;
        }
        focus_id_ = kChoice + 2;
        press_pad(SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
        if (focus_id_ != kChoice + 10) {
            fail("Right at the end of a land row did not step to the next row");
            return;
        }
        focus_id_ = kChoice + 42;
        press_pad(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
        if (focus_id_ == kChoice + 40 || focus_id_ == kChoice + 41 || focus_id_ == kChoice + 42) {
            fail("Down from the last land row walked across the row");
            return;
        }
        focus_id_ = kGenerate;
        press_key(SDLK_UP);
        if (focus_id_ == kBack) {
            fail("Up from Generate stepped sideways to Back");
            return;
        }
        focus_id_ = kBack;
        press_pad(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
        if (focus_id_ != kBack) {
            fail("Down from Back stepped to " + std::to_string(focus_id_));
            return;
        }
        press_pad(SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
        if (focus_id_ != kGenerate) {
            fail("Right did not step from Back to Generate");
            return;
        }
        close_dialog();
    }

    // A name that is only spaces keeps its message until the field becomes
    // a real name. The same clear applies to the other field checks.
    {
        open_dialog(Dialog::Rename);
        field_a_ = "   ";
        field_caret_ = static_cast<int>(field_a_.size());
        field_anchor_ = 0;
        on_dialog_button(kRename);
        if (dialog_ != Dialog::Rename || dialog_error_ != "Enter a name that is not only spaces.") {
            fail("rename did not ask for a name that is not only spaces");
            return;
        }
        type_text(" ");
        if (dialog_error_ != "Enter a name that is not only spaces.") {
            fail("a space cleared the rename message");
            return;
        }
        type_text("A");
        if (!dialog_error_.empty() || !CitySession::name_is_usable(field_a_)) {
            fail("a letter left the rename message up");
            return;
        }
        field_a_ = "   Q";
        field_caret_ = static_cast<int>(field_a_.size());
        field_anchor_ = field_caret_;
        dialog_error_ = "Enter a name that is not only spaces.";
        backspace_field();
        if (dialog_error_.empty() || CitySession::name_is_usable(field_a_)) {
            fail("backspace to spaces cleared the rename message");
            return;
        }
        type_text("Z");
        if (!dialog_error_.empty()) {
            fail("typing after backspace left the rename message up");
            return;
        }
        close_dialog();

        open_dialog(Dialog::NewCity);
        field_a_ = "   ";
        field_caret_ = static_cast<int>(field_a_.size());
        field_anchor_ = field_caret_;
        focus_id_ = kFieldName;
        on_dialog_button(kNext);
        if (new_page_ != 0 || dialog_error_ != "Enter a name that is not only spaces.") {
            fail("New City Next accepted a name that is only spaces");
            return;
        }
        type_text("N");
        if (!dialog_error_.empty() || new_page_ != 0) {
            fail("the New City name message stayed after a letter");
            return;
        }
        field_a_ = "Harbor";
        field_b_ = "nope";
        new_page_ = 1;
        focus_id_ = kFieldSeed;
        field_caret_ = static_cast<int>(field_b_.size());
        field_anchor_ = field_caret_;
        on_dialog_button(kGenerate);
        if (dialog_error_ != "Check the seed.") {
            fail("a bad seed did not say to check the seed");
            return;
        }
        field_anchor_ = 0;
        type_text("15");
        if (!dialog_error_.empty() || field_b_ != "15") {
            fail("a valid seed left Check the seed up");
            return;
        }
        field_a_ = "   ";
        field_b_ = "zz";
        field_caret_ = static_cast<int>(field_b_.size());
        field_anchor_ = field_caret_;
        focus_id_ = kFieldSeed;
        on_dialog_button(kGenerate);
        if (dialog_error_ != "Check the name and the seed.") {
            fail("a bad name and seed did not name both");
            return;
        }
        field_anchor_ = 0;
        type_text("4");
        if (dialog_error_ != "Check the name.") {
            fail("fixing the seed left the combined message up");
            return;
        }
        focus_id_ = kFieldName;
        field_a_ = "   ";
        field_caret_ = static_cast<int>(field_a_.size());
        field_anchor_ = 0;
        type_text("Ada");
        if (!dialog_error_.empty()) {
            fail("a valid New City name left Check the name up");
            return;
        }
        close_dialog();

        dialog_ = Dialog::Files;
        files_save_ = true;
        focus_id_ = kFieldName;
        field_a_ = ".secret";
        field_caret_ = static_cast<int>(field_a_.size());
        field_anchor_ = field_caret_;
        on_dialog_button(kSave);
        if (dialog_error_ != "Names cannot start with a dot.") {
            fail("a dotted save name did not warn");
            return;
        }
        field_anchor_ = 0;
        type_text("Town");
        if (!dialog_error_.empty() || field_a_ != "Town") {
            fail("a normal file name left the dot message up");
            return;
        }
        field_a_ = ".cty";
        field_caret_ = static_cast<int>(field_a_.size());
        field_anchor_ = field_caret_;
        on_dialog_button(kSave);
        if (dialog_error_ != "Enter a file name. The name cannot be only .cty.") {
            fail("a bare .cty name did not warn");
            return;
        }
        type_text("a");
        if (!dialog_error_.empty()) {
            fail("adding a letter left the .cty message up");
            return;
        }
        field_a_ = std::string(48, 'a');
        field_caret_ = static_cast<int>(field_a_.size());
        field_anchor_ = field_caret_;
        dialog_ = Dialog::Rename;
        focus_id_ = kFieldName;
        type_text("b");
        if (dialog_error_ != "That name is too long." || field_a_.size() != 48) {
            fail("a too-long name was accepted");
            return;
        }
        backspace_field();
        if (!dialog_error_.empty()) {
            fail("backspace left the too-long message up");
            return;
        }
        field_a_ = "Town";
        field_caret_ = static_cast<int>(field_a_.size());
        field_anchor_ = field_caret_;
        type_text("/");
        if (field_a_ != "Town" || dialog_error_.find("/") == std::string::npos) {
            fail("a slash was accepted in a city name");
            return;
        }
        backspace_field();
        if (!dialog_error_.empty()) {
            fail("editing after a rejected slash left the slash message up");
            return;
        }
        close_dialog();
        files_save_ = false;
    }

    // D-pad pans while the city still extends off screen. At the map edge
    // the same press, and a hold-repeat, steps the cursor onto the next tile.
    {
        close_dialog();
        menu_.close();
        pad_dragging_ = false;
        if (!attach_test_pad()) {
            fail("the map D-pad check had no controller");
            return;
        }
        gamepad_nav_ = true;
        map_.set_tile_size(32);
        layout();
        scroll_x_ = 0;
        scroll_y_ = 0;
        clamp_scroll();
        cursor_x_ = static_cast<float>(view_x_ + view_w_ * 0.5);
        cursor_y_ = static_cast<float>(view_y_ + view_h_ * 0.5);
        clamp_gamepad_cursor(0.0f, 0.0f);
        auto tile_at = [&](int &tx, int &ty) {
            return map_tile_at(map_local_x(cursor_x_), map_local_y(cursor_y_), map_.shake_x(), map_.shake_y(),
                               map_.tile_size(), CitySession::kWorldW, CitySession::kWorldH, tx, ty);
        };
        int tx = 0;
        int ty = 0;
        if (!tile_at(tx, ty) || tx < 1 || ty < 1) {
            fail("the map cursor did not start on an interior tile");
            return;
        }
        const float cursor_before = cursor_x_;
        const double scroll_before = scroll_x_;
        apply_pad_direction(SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
        if (!(scroll_x_ > scroll_before + 1.0) || cursor_x_ != cursor_before) {
            fail("D-pad Right panned while the cursor was free to stay put");
            return;
        }
        scroll_x_ = 0;
        scroll_y_ = 0;
        clamp_scroll();
        cursor_x_ = static_cast<float>(view_x_ + view_w_ * 0.5);
        cursor_y_ = static_cast<float>(view_y_ + view_h_ * 0.5);
        clamp_gamepad_cursor(0.0f, 0.0f);
        if (!tile_at(tx, ty)) {
            fail("the cursor left the map before the edge step");
            return;
        }
        const int left_from = tx;
        const double scroll_at_left = scroll_x_;
        apply_pad_direction(SDL_GAMEPAD_BUTTON_DPAD_LEFT);
        int left_tx = 0;
        int left_ty = 0;
        if (scroll_x_ != scroll_at_left || !tile_at(left_tx, left_ty) || left_tx != left_from - 1 || left_ty != ty) {
            fail("D-pad Left at the map edge did not step the cursor");
            return;
        }
        // The virtual pad packs buttons in mapping order, not enum order.
        int dpad_index = -1;
        if (virtual_joy_ != nullptr && pad_ != nullptr) {
            for (int i = 0; i < SDL_GAMEPAD_BUTTON_COUNT; ++i) {
                SDL_SetJoystickVirtualButton(virtual_joy_, i, true);
                SDL_UpdateJoysticks();
                if (SDL_GetGamepadButton(pad_, SDL_GAMEPAD_BUTTON_DPAD_LEFT)) {
                    dpad_index = i;
                    break;
                }
                SDL_SetJoystickVirtualButton(virtual_joy_, i, false);
                SDL_UpdateJoysticks();
            }
        }
        if (dpad_index < 0) {
            fail("the virtual pad did not report D-pad Left");
            return;
        }
        nav_repeat_button_ = SDL_GAMEPAD_BUTTON_DPAD_LEFT;
        nav_repeat_fresh_ = true;
        pad_feel::repeat_arm(nav_repeat_);
        service_gamepad(16);
        const int held_from = left_tx;
        service_gamepad(pad_feel::kRepeatDelayMs);
        int held_tx = 0;
        int held_ty = 0;
        if (scroll_x_ != scroll_at_left || !tile_at(held_tx, held_ty) || held_tx != held_from - 1) {
            fail("holding D-pad Left did not repeat the edge step");
            return;
        }
        SDL_SetJoystickVirtualButton(virtual_joy_, dpad_index, false);
        SDL_UpdateJoysticks();
        pad_feel::repeat_clear(nav_repeat_);
        nav_repeat_button_ = SDL_GAMEPAD_BUTTON_INVALID;

        scroll_x_ = 1.0e9;
        scroll_y_ = 1.0e9;
        clamp_scroll();
        const double edge_x = scroll_x_;
        const double edge_y = scroll_y_;
        cursor_x_ = static_cast<float>(view_x_ + view_w_ * 0.5);
        cursor_y_ = static_cast<float>(view_y_ + view_h_ * 0.5);
        clamp_gamepad_cursor(0.0f, 0.0f);
        if (!tile_at(tx, ty) || tx >= CitySession::kWorldW - 1 || ty >= CitySession::kWorldH - 1) {
            fail("the cursor started on the corner tile");
            return;
        }
        for (int step = 0; step < CitySession::kWorldW + 2 && tx < CitySession::kWorldW - 1; ++step) {
            const int prev = tx;
            apply_pad_direction(SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
            if (scroll_x_ != edge_x || !tile_at(tx, ty) || tx != prev + 1) {
                fail("walking right at the map edge skipped a tile");
                return;
            }
        }
        for (int step = 0; step < CitySession::kWorldH + 2 && ty < CitySession::kWorldH - 1; ++step) {
            const int prev = ty;
            const int keep_x = tx;
            apply_pad_direction(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
            if (scroll_y_ != edge_y || !tile_at(tx, ty) || ty != prev + 1 || tx != keep_x) {
                fail("walking down at the map edge skipped a tile");
                return;
            }
        }
        if (tx != CitySession::kWorldW - 1 || ty != CitySession::kWorldH - 1) {
            fail("the D-pad did not reach the corner tile");
            return;
        }
        apply_pad_direction(SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
        apply_pad_direction(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
        int end_x = 0;
        int end_y = 0;
        if (scroll_x_ != edge_x || scroll_y_ != edge_y || !tile_at(end_x, end_y) || end_x != tx || end_y != ty) {
            fail("the D-pad walked off the corner tile");
            return;
        }

        map_.set_tile_size(kMapTileOverview);
        layout();
        scroll_x_ = 0;
        scroll_y_ = 0;
        clamp_scroll();
        const double map_left = snapped_map_origin(view_x_, map_ox_, scroll_x_);
        const double map_top = snapped_map_origin(view_y_, map_oy_, scroll_y_);
        cursor_x_ = static_cast<float>(map_left + map_.tile_size() * 0.5);
        cursor_y_ = static_cast<float>(map_top + map_.tile_size() * 0.5);
        clamp_gamepad_cursor(0.0f, 0.0f);
        if (!tile_at(tx, ty)) {
            fail("the overview cursor missed tile 0");
            return;
        }
        const double overview_scroll_x = scroll_x_;
        for (int step = 0; step < CitySession::kWorldW + 8 && tx < CitySession::kWorldW - 1; ++step) {
            apply_pad_direction(SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
            if (!tile_at(tx, ty)) {
                fail("the overview cursor left the map");
                return;
            }
        }
        for (int step = 0; step < CitySession::kWorldH + 8 && ty < CitySession::kWorldH - 1; ++step) {
            apply_pad_direction(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
            if (!tile_at(tx, ty)) {
                fail("the overview cursor left the map on the way down");
                return;
            }
        }
        if (tx != CitySession::kWorldW - 1 || ty != CitySession::kWorldH - 1) {
            fail("the overview D-pad did not reach the corner");
            return;
        }
        // B2: the view may scroll past the right edge by the minimap's
        // width, so the corner tile can be walked out from under it.
        const double overview_max_x = scroll_max_x();
        if (overview_max_x < 0.5 && (scroll_x_ != overview_scroll_x || overview_scroll_x != 0.0)) {
            fail("the overview panned a map that already fit");
            return;
        }
        if (scroll_x_ > overview_max_x + 0.5) {
            fail("the overview scrolled past the minimap margin");
            return;
        }
        gamepad_nav_ = false;
        pad_feel::repeat_clear(nav_repeat_);
    }

    {
        auto dirt = [](int, int) { return 0; };
        const PlaceForecast road = forecast_tile(TOOL_ROAD, 3, 3, -1, 20000, true, dirt);
        if (road.mark != PlaceMark::Ready || road.cost != 10 || road.tag != "Road $10") {
            fail("the road preview did not say Road $10");
            return;
        }
        auto bridged = [](int x, int y) {
            if (x == 3 && y == 3) {
                return static_cast<int>(RIVER);
            }
            if (x == 4 && y == 3) {
                return static_cast<int>(ROADS);
            }
            return 0;
        };
        const PlaceForecast bridge = forecast_tile(TOOL_ROAD, 3, 3, -1, 20000, true, bridged);
        if (bridge.mark != PlaceMark::Caution || bridge.tag != "Water: bridge cost" || bridge.cost != 50) {
            fail("water with a landing did not show the bridge cost");
            return;
        }
        const PlaceForecast poor = forecast_tile(TOOL_ROAD, 3, 3, -1, 10, true, bridged);
        if (poor.mark != PlaceMark::Short) {
            fail("a bridge without the funds was not marked short");
            return;
        }
        if (theme::chrome_select_b() != theme::kSelectB) {
            fail("the interface chrome follows the tile look");
            return;
        }
        const civic::Advice crime = civic::advice_for(0);
        if (crime.layer != static_cast<int>(CitySession::MapLayer::Crime) ||
            std::string(crime.body).find("does not prove") == std::string::npos) {
            fail("crime advice lost its map or its uncertainty");
            return;
        }
        const double kept_x = scroll_x_;
        const double kept_y = scroll_y_;
        show_problem_on_map(0, false);
        if (!overlay_on_ || overlay_.layer() != CitySession::MapLayer::Crime || scroll_x_ != kept_x || scroll_y_ != kept_y) {
            fail("show me moved the map or did not open crime");
            return;
        }
        return_from_overlay();
        if (overlay_on_ || dialog_ != Dialog::Evaluation) {
            fail("back from the crime map did not return to evaluation");
            return;
        }
        close_dialog();
        const CitySession::TileInspect inspected = session_.inspect_tile(2, 2);
        if (!inspected.valid || inspected.name.empty() || inspected.power.empty()) {
            fail("the query card had nothing to say");
            return;
        }
        civic::Ledger sample;
        if (civic::note_population(sample, 2000, 1902, 0, true).size() != 1) {
            fail("the ledger missed the town milestone");
            return;
        }
    }

    // An empty city still opens the year-end cover. Mouse hover draws the
    // road footprint, and a road that touches water previews the bridge.
    {
        session_.new_city("Empty Year", 21);
        session_.set_auto_budget(true);
        session_.set_simulation_paused(false);
        session_.set_speed(3);
        speed_ = 3;
        int guard = 0;
        while (!session_.budget_pending() && guard < 4000) {
            session_.tick();
            ++guard;
        }
        if (!session_.budget_pending() || session_.evaluation().population != 0) {
            fail("an empty city closed a year without a tax-year budget");
            return;
        }
        budget_is_tax_ = true;
        budget_cover_ = true;
        tax_pause_hold_ = true;
        open_dialog(Dialog::Budget);
        render();
        if (dialog_ != Dialog::Budget || !budget_cover_ || !budget_is_tax_) {
            fail("the year-end cover did not open");
            return;
        }
        bool saw_close = false;
        for (const Hotspot &spot : hot_) {
            if (spot.id == kClose) {
                saw_close = true;
            }
        }
        if (!saw_close) {
            fail("the year-end cover has no Close button");
            return;
        }
        double button_top = -1;
        double button_bottom = -1;
        for (const Hotspot &spot : hot_) {
            if (spot.id == kClose) {
                button_top = spot.y;
                button_bottom = spot.y + spot.h;
            }
        }
        const double status_top = static_cast<double>(win_h_ - status_h_);
        // An empty year is short. The row follows that text, and it stays
        // above the status bar: within 0.8 of the band above it. The old
        // limit, 0.72 of the window, was that same fraction while a message
        // bar sat under the status line. A panel pinned near 720 px put the
        // row much lower on this 800 px window.
        if (button_top < 0 || button_bottom >= status_top - 8.0 || button_top > status_top * 0.8) {
            fail("the year card clipped the buttons or left a tall empty band (button at " +
                 std::to_string(static_cast<int>(button_top)) + ")");
            return;
        }
        {
            const int saved_w = win_w_;
            const int saved_h = win_h_;
            SDL_SetWindowSize(window_, 1024, 640);
            render();
            double short_top = -1;
            double short_bottom = -1;
            for (const Hotspot &spot : hot_) {
                if (spot.id == kClose) {
                    short_top = spot.y;
                    short_bottom = spot.y + spot.h;
                }
            }
            const double above_status = static_cast<double>(win_h_ - status_h_);
            if (win_w_ != 1024 || win_h_ != 640 || year_box_shortfall_ > 0.5 || short_top < menu_h_ ||
                short_bottom > above_status - 1.0) {
                fail("the year card dropped a line or left the window at 1024x640 (shortfall " +
                     std::to_string(static_cast<int>(year_box_shortfall_)) + ")");
                SDL_SetWindowSize(window_, saved_w, saved_h);
                render();
                return;
            }
            SDL_SetWindowSize(window_, saved_w, saved_h);
            render();
        }
        if (year_digest().locate) {
            const int tile_x = year_digest().locate_x;
            const int tile_y = year_digest().locate_y;
            marker_on_ = false;
            on_dialog_button(kYearLocate);
            if (!marker_on_ || marker_tx_ != tile_x || marker_ty_ != tile_y || dialog_ != Dialog::None) {
                fail("Map did not mark the highlight and close the year");
                return;
            }
            budget_is_tax_ = true;
            budget_cover_ = true;
            tax_pause_hold_ = true;
            open_dialog(Dialog::Budget);
        }
        on_dialog_button(kCancel);
        if (dialog_ != Dialog::None || budget_cover_ || session_.budget_pending()) {
            fail("escape on the year-end cover did not dismiss the year");
            return;
        }
        session_.begin_tax_year();
        budget_is_tax_ = true;
        budget_cover_ = true;
        tax_pause_hold_ = true;
        open_dialog(Dialog::Budget);
        on_dialog_button(kCollect);
        if (dialog_ != Dialog::None || session_.budget_pending()) {
            fail("collecting the empty year did not close the budget");
            return;
        }
        apply_action(Action::Budget);
        if (dialog_ != Dialog::Budget || budget_cover_ || budget_is_tax_) {
            fail("a budget opened from the menu showed the year-end cover");
            return;
        }
        close_dialog();

        welcome_gate_ = true;
        open_dialog(Dialog::Welcome);
        render();
        auto has_hot = [&](int id) {
            for (const Hotspot &spot : hot_) {
                if (spot.id == id) {
                    return true;
                }
            }
            return false;
        };
        if (!has_hot(kWelcomeNew) || !has_hot(kWelcomeLoad) || !has_hot(kWelcomeScenario) || !has_hot(kWelcomeHowTo) ||
            !has_hot(kWelcomeQuit)) {
            fail("the welcome screen dropped one of the five choices");
            return;
        }
        begin_scene_fade();
        if (scene_fade_.active()) {
            fail("a headless review started a dither");
            return;
        }
        SceneFade skipped;
        skipped.start();
        skipped.skip();
        if (skipped.active()) {
            fail("the dither could not be skipped");
            return;
        }
        close_dialog();

        select_tool(1);
        int hx = -1;
        int hy = -1;
        for (int y = 2; y < CitySession::kWorldH - 2 && hx < 0; ++y) {
            for (int x = 2; x < CitySession::kWorldW - 2; ++x) {
                if ((session_.map_value(x, y) & 0x03ff) == 0) {
                    hx = x;
                    hy = y;
                    break;
                }
            }
        }
        if (hx < 0) {
            fail("no dirt for the hover footprint");
            return;
        }
        map_.set_hover_tile(hx, hy);
        refresh_place_cue();
        const MapCue &road_cue = map_.cue();
        if (!road_cue.active || road_cue.mark != 1 || road_cue.tag != "Road $10") {
            fail("mouse hover did not draw Road $10 on dirt");
            return;
        }
        int wx = -1;
        int wy = -1;
        for (int y = 1; y < CitySession::kWorldH - 1 && wx < 0; ++y) {
            for (int x = 1; x < CitySession::kWorldW - 1 && wx < 0; ++x) {
                const int tile = session_.map_value(x, y) & 0x03ff;
                if (tile != RIVER && tile != REDGE && tile != CHANNEL) {
                    continue;
                }
                const int neighbors[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
                for (int n = 0; n < 4; ++n) {
                    const int nx = x + neighbors[n][0];
                    const int ny = y + neighbors[n][1];
                    const auto before = session_.funds();
                    session_.use_tool(TOOL_ROAD, nx, ny);
                    session_.end_tool_stroke();
                    if (session_.funds() < before) {
                        wx = x;
                        wy = y;
                        break;
                    }
                }
            }
        }
        if (wx < 0) {
            fail("no shoreline for the bridge preview");
            return;
        }
        map_.set_hover_tile(wx, wy);
        refresh_place_cue();
        if (!map_.cue().active || map_.cue().mark != 2 || map_.cue().tag.rfind("Water: bridge cost", 0) != 0) {
            fail("a road touching water did not preview the bridge cost, tag " + map_.cue().tag);
            return;
        }
    }

    // Enter on a focused Cancel must not save. A focused name still accepts.
    {
        close_dialog();
        files_.clear();
        files_.push_back("kept.cty");
        files_save_ = true;
        dialog_ = Dialog::Files;
        field_a_ = "kept.cty";
        focus_id_ = kCancel;
        SDL_Event enter{};
        enter.type = SDL_EVENT_KEY_DOWN;
        enter.key.key = SDLK_RETURN;
        enter.key.down = true;
        enter.key.mod = SDL_KMOD_NONE;
        handle_event(enter);
        if (dialog_ == Dialog::Files) {
            fail("Enter on Cancel left the save dialog open");
            return;
        }
        if (dialog_ == Dialog::None && session_.save_path().find("kept.cty") != std::string::npos) {
            fail("Enter on Cancel saved the city");
            return;
        }
        close_dialog();
        dialog_ = Dialog::NewCity;
        new_page_ = 0;
        field_a_ = "Harbor";
        focus_id_ = kCancel;
        if (active_field() != nullptr) {
            fail("a focused Cancel still owns the name field");
            return;
        }
        type_text("Z");
        if (field_a_ != "Harbor") {
            fail("typing reached the name while Cancel was focused");
            return;
        }
        close_dialog();
    }

    // A zone edge reports the centre's power, not "Power: line".
    {
        bool compared = false;
        for (int y = 1; y < CitySession::kWorldH - 1 && !compared; ++y) {
            for (int x = 1; x < CitySession::kWorldW - 1; ++x) {
                const auto centre = session_.inspect_tile(x, y);
                if (!centre.zone || centre.power == "Power: line" || centre.power == "Power: —") {
                    continue;
                }
                for (int dy = -centre.height; dy <= centre.height; ++dy) {
                    for (int dx = -centre.width; dx <= centre.width; ++dx) {
                        const int nx = x + dx;
                        const int ny = y + dy;
                        if (nx == x && ny == y) {
                            continue;
                        }
                        if (nx < centre.left || ny < centre.top || nx >= centre.left + centre.width ||
                            ny >= centre.top + centre.height) {
                            continue;
                        }
                        const auto edge = session_.inspect_tile(nx, ny);
                        if (edge.name == centre.name && edge.power != centre.power) {
                            fail("zone edge power was " + edge.power + " and the centre was " + centre.power);
                            return;
                        }
                        compared = true;
                    }
                }
            }
        }
    }

    // Review nov28 #1: on the on-screen keyboard, D-pad Right from the
    // focused key goes to the next key, not to the dialog buttons.
    {
        close_dialog();
        dialog_ = Dialog::NewCity;
        new_page_ = 0;
        field_a_.clear();
        osk_latched_ = true;
        focus_id_ = kOsk + 0; // q
        render();
        apply_pad_direction(SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
        if (focus_id_ != kOsk + 1) {
            fail("D-pad Right from q on the keyboard went to focus " + std::to_string(focus_id_) + ", not w");
            return;
        }
        render();
        apply_pad_direction(SDL_GAMEPAD_BUTTON_DPAD_LEFT);
        if (focus_id_ != kOsk + 0) {
            fail("D-pad Left from w on the keyboard went to focus " + std::to_string(focus_id_) + ", not q");
            return;
        }
        osk_latched_ = false;
        close_dialog();
    }

    // Review nov28 #15: a new speed note replaces the last one.
    {
        toasts_.clear();
        const auto now = std::chrono::steady_clock::now();
        shown_message_ = "Speed: Medium";
        hint_until_ = now + std::chrono::seconds(3);
        sync_toasts(now);
        shown_message_ = "Speed: Fast";
        hint_until_ = now + std::chrono::seconds(4);
        sync_toasts(now);
        int speed_toasts = 0;
        for (const Toast &toast : toasts_) {
            speed_toasts += toast.text.rfind("Speed: ", 0) == 0 ? 1 : 0;
        }
        if (speed_toasts != 1 || toasts_.empty() || toasts_.back().text != "Speed: Fast") {
            fail("speed notes stacked: " + std::to_string(speed_toasts) + " speed toasts");
            return;
        }
        toasts_.clear();
    }

    // Review nov28 #6: a disaster that cannot start only closes, and its
    // hint does not offer "A cancels".
    if (!session_.meltdown_unavailable().empty()) {
        dialog_ = Dialog::Disaster;
        disaster_ = Action::Meltdown;
        focus_id_ = kCancel;
        if (!dialog_only_closes() || dialog_title_hint().find("cancels") != std::string::npos) {
            fail("the blocked Meltdown dialog still says it cancels: " + dialog_title_hint());
            return;
        }
        close_dialog();
    }

    // Review2 nov28 #3: after a pad button, the first finger tap on a tool
    // in another section of the handheld bar opens that section where the
    // player can see it; the second tap picks the tool.
    {
        auto find_hot = [](const std::vector<Hotspot> &hots, int id, double) -> const Hotspot * {
            for (auto it = hots.rbegin(); it != hots.rend(); ++it) {
                if (it->id == id) {
                    return &*it;
                }
            }
            return nullptr;
        };
        const bool slate_before = slate_;
        const int layout_before = layout_pref_;
        const int tool_before = tool_index_;
        int residential = -1;
        for (int i = 0; i < kToolCount; ++i) {
            if (std::string(kTools[i].name) == "Residential") {
                residential = i;
            }
        }
        close_dialog();
        slate_ = true;
        layout_pref_ = static_cast<int>(layout_mode::Handheld);
        apply_skin();
        select_tool(kToolCount - 1); // Inspect
        gamepad_nav_ = true;
        touch_used_ = true;
        palette_.set_focus(-1);
        render();
        const Hotspot *narrow = residential >= 0 ? find_hot(hot_, kQuickTool + residential, 0) : nullptr;
        if (narrow == nullptr) {
            fail("the handheld bar has no Residential button");
            return;
        }
        const double narrow_w = narrow->w;
        on_hotspot(kQuickTool + residential, narrow->x + narrow->w / 2.0, narrow->y + narrow->h / 2.0);
        render();
        const Hotspot *opened = find_hot(hot_, kQuickTool + residential, 0);
        if (opened == nullptr || opened->w <= narrow_w + 0.5 || tool_index_ == residential) {
            fail("after a pad button, a first tap on Residential did not open its section");
            return;
        }
        on_hotspot(kQuickTool + residential, opened->x + opened->w / 2.0, opened->y + opened->h / 2.0);
        if (tool_index_ != residential) {
            fail("a second tap on the opened Residential button did not pick it");
            return;
        }
        gamepad_nav_ = false;
        touch_used_ = false;
        select_tool(tool_before);
        slate_ = slate_before;
        layout_pref_ = layout_before;
        apply_skin();
        render();
    }

    // Review2 nov28 #4: after a finger drag on a Deck, the line cue says
    // drag, not the pad's "Hold A".
    {
        const bool deck_before = deck_;
        const bool pad_before = gamepad_nav_;
        const bool touch_before = touch_used_;
        deck_ = true;
        gamepad_nav_ = false;
        touch_used_ = true;
        const std::string finger = line_extend_tag();
        touch_used_ = false;
        const std::string deck_pad = line_extend_tag();
        deck_ = deck_before;
        gamepad_nav_ = pad_before;
        touch_used_ = touch_before;
        if (finger != "Drag to extend" || deck_pad.rfind("Hold ", 0) != 0) {
            fail("the Deck line cue reads \"" + finger + "\" after a finger drag and \"" + deck_pad + "\" on the pad");
            return;
        }
    }

    // Review2 nov28 (queued): on a Deck the Controls window opens on its
    // first page (Gamepad) with the first dot lit, and each dot opens the
    // page at that place in the Prev/Next order.
    {
        const bool deck_before = deck_;
        const bool pad_before = gamepad_nav_;
        deck_ = true;
        gamepad_nav_ = true;
        open_dialog(Dialog::Controls);
        if (controls_page_position(controls_page_) != 0 || !controls_dot_lit(controls_page_, 0) ||
            controls_dot_lit(controls_page_, 1) || std::string(controls_page_title(controls_page_, deck_)) != "Gamepad") {
            fail("the Deck Controls window did not open on its first page with the first dot lit");
            return;
        }
        on_hotspot(kPageDot1, 0, 0);
        const std::string second = controls_page_title(controls_page_, deck_);
        on_hotspot(kPageDot2, 0, 0);
        const std::string third = controls_page_title(controls_page_, deck_);
        on_hotspot(kControlsPrev, 0, 0);
        const bool back_to_second = controls_dot_lit(controls_page_, 1);
        if (second != "Keyboard and mouse" || third != "Touch" || !back_to_second) {
            fail("Deck Controls dots: " + second + ", " + third + (back_to_second ? "" : ", Prev went elsewhere"));
            return;
        }
        close_dialog();
        deck_ = deck_before;
        gamepad_nav_ = pad_before;
    }

    // Review2 nov28 (queued): the hover card's Show power button is a dark
    // slate pill in the Slate HUD and the Classic chrome button in Classic.
    {
        const bool slate_before = slate_;
        auto face = [&](bool slate) {
            slate_ = slate;
            cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 120, 40);
            cairo_t *cr = cairo_create(surface);
            cairo_set_source_rgb(cr, 0.5, 0.0, 0.5);
            cairo_paint(cr);
            hover_card_button(cr, 4, 4, 112, 32, "Show _power", kInspectPower);
            cairo_destroy(cr);
            cairo_surface_flush(surface);
            // A spot inside the face, clear of the label.
            const unsigned char *px = cairo_image_surface_get_data(surface) +
                                      8 * cairo_image_surface_get_stride(surface) + 10 * 4;
            const int light = (px[0] + px[1] + px[2]) / 3;
            cairo_surface_destroy(surface);
            return light;
        };
        const int slate_face = face(true);
        const int classic_face = face(false);
        slate_ = slate_before;
        if (slate_face > 90 || classic_face < 150) {
            fail("the hover card's Show power button: Slate face " + std::to_string(slate_face) + ", Classic face " +
                 std::to_string(classic_face));
            return;
        }
    }
}
