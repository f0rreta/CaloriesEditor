// CaloriesEditor.asi: a VISE Menu page (Extensions & Custom Menus) that puts the
// character's calories in deficit or surplus, so that the game itself takes off
// or adds weight (GTA VI 1.0.2.1).

#include "calories.hpp"
#include "menu_ext.hpp"

#include <vise.hpp>
#include <vise_natives.hpp>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <string_view>

namespace {

namespace tr = calories::tr;
using calories::Direction;
using calories::Outcome;

constexpr uint32_t kGameTimestamp = 0x6AF783D4u; // 1.0.2.1
constexpr std::size_t kYoungSize = 0x200000u;
constexpr std::size_t kOldSize = 0x1000000u;
constexpr double kSearchSeconds = 15.0;
constexpr double kNoticeSeconds = 7.0;

struct State {
    vise::Host host{};
    vise_handle_t tick{};
    vise_handle_t hud{};
    std::uintptr_t image = 0;
    const vise_menu_ext_v1* menu = nullptr;
    vise_menu_ext_handle_t submenu = 0;
    vise_menu_ext_handle_t status_row = 0;
    vise_menu_ext_handle_t result_row = 0;
    std::string status;
    double next_menu_check = 0.0;
    tr::ArenaScanner scanner{};
    double clock = 0.0;
    double next_poll = 0.0;
    bool pending = false;
    Direction direction = Direction::Lower;
    double give_up_at = 0.0;
};

State g{};
// Written by the menu (overlay thread), read in the tick: 0 nothing, 1 lower, 2 raise.
std::atomic<int> g_request{0};
tr::ArenaQueryCache g_regions;
std::mutex g_notice_mutex;
std::string g_notice;
double g_notice_until = 0.0;
double g_notice_clock = 0.0;

// ---- game memory ----

bool read_raw(std::uintptr_t addr, void* out, std::size_t n) noexcept {
    SIZE_T got = 0;
    return addr >= 0x10000u && n != 0u &&
           ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(addr), out, n, &got) != 0 && got == n;
}

bool scan_bytes(void*, std::uintptr_t addr, void* out, std::size_t n) noexcept {
    auto* dest = static_cast<unsigned char*>(out);
    while (n != 0u) {
        bool writable = false;
        const std::size_t step = g_regions.run_length(addr, n, writable);
        if (step == 0u) return false;
        if (!writable) {
            std::memset(dest, 0, step);
        } else if (!read_raw(addr, dest, step)) {
            g_regions.note_read_fault(addr, step);
            return false;
        }
        addr += step;
        dest += step;
        n -= step;
    }
    return true;
}

bool read_bytes(void*, std::uintptr_t addr, void* out, std::size_t n) noexcept {
    for (std::size_t checked = 0u; checked < n;) {
        bool writable = false;
        const std::size_t step = g_regions.run_length(addr + checked, n - checked, writable);
        if (step == 0u || !writable) return false;
        checked += step;
    }
    return read_raw(addr, out, n);
}

// Writes only if the bytes are still the ones that were read.
bool replace_bytes(void*, std::uintptr_t addr, const void* before, const void* after, std::size_t n) noexcept {
    unsigned char current[8]{};
    SIZE_T got = 0;
    return n <= sizeof(current) && read_bytes(nullptr, addr, current, n) && std::memcmp(before, current, n) == 0 &&
           WriteProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(addr), after, n, &got) != 0 && got == n;
}

tr::ArenaBounds query_arena(void*) noexcept {
    std::uintptr_t young = 0u, old = 0u;
    tr::ArenaBounds candidate{};
    if (g.image != 0u && read_raw(g.image + tr::kYoungHeapRva, &young, sizeof(young)) &&
        read_raw(g.image + tr::kOldHeapRva, &old, sizeof(old)) && young >= 0x10000u && old >= 0x10000u &&
        ((young | old) & 7u) == 0u) {
        const std::uintptr_t type = g.image + tr::kMapTypeRva;
        candidate = tr::heap_bounds({young, kYoungSize, type}, {old, kOldSize, type});
    }
    return g_regions.poll(candidate, GetTickCount64(), [=](std::uintptr_t cursor) noexcept {
        MEMORY_BASIC_INFORMATION region{};
        if (VirtualQuery(reinterpret_cast<const void*>(cursor), &region, sizeof(region)) == 0) {
            return tr::ArenaRegionProbe{};
        }
        const auto begin = reinterpret_cast<std::uintptr_t>(region.BaseAddress);
        const auto allocation = reinterpret_cast<std::uintptr_t>(region.AllocationBase);
        const bool belongs = (allocation <= young && young <= cursor && cursor - young < kYoungSize) ||
                             (allocation <= old && old <= cursor && cursor - old < kOldSize);
        const bool writable = belongs && region.State == MEM_COMMIT &&
                              (region.Type == MEM_PRIVATE || region.Type == MEM_MAPPED) &&
                              (region.Protect & (PAGE_GUARD | PAGE_NOACCESS)) == 0u &&
                              (region.Protect & (PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE)) != 0u;
        return tr::ArenaRegionProbe{true, begin, begin + region.RegionSize, writable};
    });
}

constexpr tr::ArenaOps kOps{nullptr, &query_arena, &read_bytes, &replace_bytes, &scan_bytes};

// ---- VISE Menu ----

constexpr const char* kPage = "calories_editor";

const vise_menu_ext_v1* find_menu() noexcept {
    const HMODULE module = GetModuleHandleW(L"vise-menu.asi");
    if (!module) return nullptr;
    const auto get = reinterpret_cast<vise_menu_get_ext_v1_fn>(
        reinterpret_cast<void*>(GetProcAddress(module, "vise_menu_get_ext_v1")));
    const vise_menu_ext_v1* ext = get ? get() : nullptr;
    return menu_ext_usable(ext) ? ext : nullptr;
}

void VISE_CALL on_low(void*) { g_request.store(1); }
void VISE_CALL on_high(void*) { g_request.store(2); }

void forget_menu() {
    g.menu = nullptr;
    g.submenu = g.status_row = g.result_row = 0;
    g.status.clear();
}

// VISE Menu can load after this plugin, or be reloaded.
void keep_menu() {
    if (g.clock < g.next_menu_check) return;
    g.next_menu_check = g.clock + 1.0;
    const vise_menu_ext_v1* ext = find_menu();
    if (g.menu && ext != g.menu) forget_menu();
    if (g.menu || !ext) return;

    vise_menu_ext_handle_t page = 0, low = 0, high = 0;
    if (ext->register_submenu(kPage, "CaloriesEditor", "Set your character's calories so the game changes their weight when they sleep.",
                              &page) != VISE_OK) {
        return;
    }
    const bool info = menu_ext_has_info(ext);
    if (info) (void)ext->register_info(kPage, "Status", "Loading...", &g.status_row);
    if (ext->register_action(kPage, "Set Low Calories", "Lose weight: one level down after the next sleep.", &on_low, nullptr, &low) != VISE_OK ||
        ext->register_action(kPage, "Set High Calories", "Gain weight: one level up after the next sleep.", &on_high, nullptr, &high) != VISE_OK) {
        (void)ext->unregister_submenu(page);
        forget_menu();
        return;
    }
    if (info) (void)ext->register_info(kPage, "Last Change", "None", &g.result_row);
    g.menu = ext;
    g.submenu = page;
    g.host.log(VISE_LOG_INFO, "CaloriesEditor: added to VISE Menu > Extensions & Custom Menus");
}

bool menu_open() noexcept {
    return g.menu && g.menu->size >= offsetof(vise_menu_ext_v1, is_menu_open) + sizeof(g.menu->is_menu_open) &&
           g.menu->is_menu_open && g.menu->is_menu_open() != 0;
}

void set_status(const std::string& text) {
    if (!g.menu || g.status_row == 0 || text == g.status) return;
    if (g.menu->set_info_text(g.status_row, text.c_str()) == VISE_OK) g.status = text;
}

// ---- game ----

template <class Return>
bool native(uint64_t hash, vise::NativeCall& call, Return&& read) noexcept {
    if (g.host.invoke_native(hash, call) != VISE_OK || call.ctx.return_count < 1u) return false;
    read(call);
    return true;
}

// 0 Jason, 1 Lucia, -1 when no story character is ready.
int active_character() noexcept {
    vise::NativeHandle ped{};
    bool switching = true, faded = true;
    uint32_t hash = 0;
    vise::NativeCall a{}, b{}, c{}, d{};
    if (!native(vise::natives::PLAYER::PLAYER_PED_ID, a, [&](auto& x) { ped = x.return_handle(); }) || !ped.valid() ||
        !native(vise::natives::STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS, b, [&](auto& x) { switching = x.return_bool(); }) || switching ||
        !native(vise::natives::CAMERA::IS_SCREEN_FADED_OUT, c, [&](auto& x) { faded = x.return_bool(); }) || faded ||
        !d.push_i32(0) ||
        !native(vise::natives::PLAYER::_GET_PLAYER_CHARACTER_HASH, d, [&](auto& x) { hash = x.return_u32(); })) {
        return -1;
    }
    return tr::character_index_from_perschar(hash);
}

void say(const std::string& text) {
    g.host.log(VISE_LOG_INFO, "CaloriesEditor: " + text);
    if (g.menu && g.result_row != 0) (void)g.menu->set_info_text(g.result_row, text.c_str());
    const std::lock_guard<std::mutex> lock(g_notice_mutex);
    g_notice = text;
    g_notice_until = g.clock + kNoticeSeconds;
}

void report(int who, Direction dir, const calories::Result& r) {
    const bool lower = dir == Direction::Lower;
    const std::string name = tr::kCharacterNames[static_cast<std::size_t>(who)];
    char values[64]{};
    std::snprintf(values, sizeof(values), " (%.0f -> %.0f)", static_cast<double>(r.before), static_cast<double>(r.after));
    const std::string set = name + ": " + (lower ? "low" : "high") + " calories set" + values + ". ";
    switch (r.outcome) {
    case Outcome::Done:
        say(set + "Sleep to " + (lower ? "lose" : "gain") + " weight.");
        break;
    case Outcome::DoneNoDay:
        say(set + "Eat or work out today, then set it again before sleeping.");
        break;
    case Outcome::AtLimit:
        say(name + ": already at the game's " + (lower ? "lowest" : "highest") + " weight.");
        break;
    case Outcome::Locked:
        say(name + ": weight is locked by the story or a mission. Try again later.");
        break;
    case Outcome::NotReady:
        break;
    }
}

void show_status(int who, bool ready) {
    tr::Record r{};
    if (who < 0) {
        set_status("No playable character right now");
    } else if (ready && calories::read(g.scanner, who, r, kOps)) {
        char text[96]{};
        std::snprintf(text, sizeof(text), "%s: %.0f calories, weight level %d of 4",
                      tr::kCharacterNames[static_cast<std::size_t>(who)], static_cast<double>(r.weight_change), r.weight + 1);
        set_status(text);
    } else {
        set_status("Looking for the game's fitness data...");
    }
}

void VISE_CALL on_tick(void*, double dt) {
    try {
        if (!(dt > 0.0)) dt = 1.0 / 60.0;
        g.clock += std::min(dt, 0.25);
        {
            const std::lock_guard<std::mutex> lock(g_notice_mutex);
            g_notice_clock = g.clock;
        }
        if (!g.host.has_natives()) return;
        keep_menu();

        if (const int request = g_request.exchange(0); request != 0) {
            g.pending = true;
            g.direction = request == 1 ? Direction::Lower : Direction::Raise;
            g.give_up_at = g.clock + kSearchSeconds;
            g.next_poll = 0.0;
        }
        // With the menu closed and nothing requested, the game is not read at all.
        const bool open = menu_open();
        if ((!g.pending && !open) || g.clock < g.next_poll) return;

        const int who = active_character();
        const unsigned wanted = who >= 0 ? 1u << who : 0u;
        const bool ready = (g.scanner.poll(g.clock, wanted, who >= 0, kOps) & wanted) != 0u;
        g.next_poll = g.clock + (ready && !g.pending ? 0.5 : 0.03);
        if (g.pending && ready) {
            const auto result = calories::apply(g.scanner, who, g.direction, kOps);
            if (result.outcome != Outcome::NotReady) {
                g.pending = false;
                report(who, g.direction, result);
            }
        }
        if (g.pending && g.clock >= g.give_up_at) {
            g.pending = false;
            g.scanner.forget();
            say(who < 0 ? "No playable character. Try again on foot, outside cutscenes."
                        : "Couldn't find the game's weight data. Nothing was changed.");
        }
        show_status(who, ready);
    } catch (...) {
        g.pending = false;
    }
}

void VISE_CALL on_hud(void*, const vise_draw_api_v1* draw) {
    try {
        std::string text;
        {
            const std::lock_guard<std::mutex> lock(g_notice_mutex);
            if (g_notice_clock >= g_notice_until) return;
            text = "CaloriesEditor | " + g_notice;
        }
        if (!draw || !draw->draw_rect || !draw->draw_text || !draw->measure_text) return;
        float w = 0.0f, h = 0.0f;
        draw->measure_text(draw->ctx, vise::view(text), 1.0f, &w, &h);
        // Bottom centre, so that the menu does not cover it.
        const float x = std::max(8.0f, (draw->viewport_width - w) * 0.5f);
        const float y = std::max(8.0f, draw->viewport_height * 0.88f);
        draw->draw_rect(draw->ctx, x - 8.0f, y - 5.0f, w + 16.0f, h + 10.0f, 0.0f, 0.0f, 0.0f, 0.7f, 4.0f);
        draw->draw_text(draw->ctx, x, y, vise::view(text), 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, VISE_TEXT_ALIGN_LEFT);
    } catch (...) {
    }
}

} // namespace

VISE_PLUGIN_ENTRY(const vise_host_api_v1* host, vise_plugin_info_v1* info) {
    try {
        if (!host || host->abi_major != VISE_ABI_MAJOR) return VISE_ERR_ABI_MISMATCH;
        if (g.host) return VISE_ERR_ALREADY_REGISTERED;
        const vise::Host api(host);
        if (const auto status = vise::fill_info(info, "CaloriesEditor", "2.0.0", "CaloriesEditor"); status != VISE_OK) return status;
        info->abi_minor = 4; // nothing newer than ABI 1.4 is used, so older VISE versions work too

        vise_target_image_info_v1 image{};
        if (api.target_image(&image) != VISE_OK || image.coff_timestamp != kGameTimestamp) {
            api.log(VISE_LOG_WARN, "CaloriesEditor: only GTA VI 1.0.2.1 is supported");
            return VISE_ERR_NOT_SUPPORTED;
        }
        g.host = api;
        g.image = static_cast<std::uintptr_t>(image.base_address);
        if (const auto status = api.register_tick(&on_tick, nullptr, &g.tick); status != VISE_OK) {
            g = State{};
            return status;
        }
        (void)api.register_hud(&on_hud, nullptr, &g.hud);
        api.log(VISE_LOG_INFO, "CaloriesEditor: ready");
        return VISE_OK;
    } catch (...) {
        g = State{};
        return VISE_ERR_INTERNAL;
    }
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* host) {
    if (!g.host || g.host.get() != host) return;
    if (g.menu && find_menu() == g.menu) (void)g.menu->unregister_submenu(g.submenu);
    g_request.store(0);
    if (vise_handle_valid(g.hud)) (void)g.host.unregister_hud(g.hud);
    if (vise_handle_valid(g.tick)) (void)g.host.unregister_tick(g.tick);
    g = State{};
    g_regions.invalidate();
}
