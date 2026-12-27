// Loads the real CaloriesEditor.asi with a fake game: image, script heaps, fitness records and menu.
#include <vise.hpp>
#include <vise_natives.hpp>
#define NOMINMAX
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
using u8 = unsigned char;
using P = std::uintptr_t;
static P image, young, oldh;
static uint32_t playing = 0xD058819F;
static bool faded = false, natives = true;
static vise_tick_fn tick;
static vise_hud_fn hud;
static std::string last;
static int fails = 0;
template <class T>
void put(P a, T v) {
    std::memcpy((void*)a, &v, sizeof v);
}
template <class T>
T get(P a) {
    T v;
    std::memcpy(&v, (void*)a, sizeof v);
    return v;
}
#define CHECK(x)                                            \
    do {                                                    \
        bool ok_ = (x);                                     \
        std::printf("%s  %s\n", ok_ ? "ok  " : "FAIL", #x); \
        if (!ok_) ++fails;                                  \
    } while (0)
static void VISE_CALL h_log(void*, vise_log_level_t, vise_str_view_t m) {
    last.assign(m.data, m.len);
    std::printf("      log: %s\n", last.c_str());
}
static vise_status_t VISE_CALL h_tick(void*, vise_tick_fn f, void*, vise_handle_t* o) {
    tick = f;
    o->id = 1;
    return VISE_OK;
}
static vise_status_t VISE_CALL h_untick(void*, vise_handle_t) {
    tick = nullptr;
    return VISE_OK;
}
static vise_status_t VISE_CALL h_cap(void*, vise_str_view_t, int32_t* o) {
    *o = natives;
    return VISE_OK;
}
static vise_status_t VISE_CALL h_hud(void*, vise_hud_fn f, void*, vise_handle_t* o) {
    hud = f;
    o->id = 2;
    return VISE_OK;
}
static vise_status_t VISE_CALL h_unhud(void*, vise_handle_t) {
    hud = nullptr;
    return VISE_OK;
}
static uint32_t stamp = 0x6AF783D4;
static vise_status_t VISE_CALL h_image(void*, vise_target_image_info_v1* i) {
    i->base_address = image;
    i->coff_timestamp = stamp;
    return VISE_OK;
}
static vise_status_t VISE_CALL h_native(void*, uint64_t h, vise_native_ctx_v1* c) {
    c->return_count = 1;
    uint64_t v = 0;
    namespace n = vise::natives;
    if (h == n::PLAYER::PLAYER_PED_ID) {
        c->return_count = 2;
        put<uint64_t>((P)c->returns, 5);
        put<uint64_t>((P)c->returns + 8, 6);
        return VISE_OK;
    }
    if (h == n::STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS)
        v = 0;
    else if (h == n::CAMERA::IS_SCREEN_FADED_OUT)
        v = faded;
    else if (h == n::PLAYER::_GET_PLAYER_CHARACTER_HASH)
        v = playing;
    else
        return VISE_ERR_NOT_SUPPORTED;
    put<uint64_t>((P)c->returns, v);
    return VISE_OK;
}
static const uint32_t H[2] = {0x072B3FF4, 0xD058819F}, S[2] = {0x25350E5C, 0xB3634B85};
struct Who {
    P owner, phys, rec, list, arr;
} W[2];
static void build(P map, P at, P phys) {
    put<P>(map, (image + 0x0ABC4750) | 0x0100000000000000ull);
    put<uint32_t>(map + 8, 2);
    put<uint32_t>(map + 12, 4);
    put<P>(map + 16, 24);
    for (int w = 0; w < 2; ++w) {
        Who& x = W[w];
        x.owner = at + w * 0x400;
        x.phys = phys + w * 0x200;
        x.rec = x.phys + 8;
        x.list = x.owner + 0x200;
        x.arr = x.owner + 0x280;
        P e = map + 40 + w * 24;
        put<uint64_t>(e, 1);
        put<uint64_t>(e + 8, H[w]);
        put<P>(e + 16, x.owner);
        put<uint32_t>(x.owner + 12, H[w]);
        put<uint32_t>(x.owner + 16, w);
        put<uint32_t>(x.owner + 20, S[w]);
        put<P>(x.owner + 0x50, x.phys);
        put<uint32_t>(x.rec, H[w]);
        put<int>(x.rec + 4, 5);
        put<int>(x.rec + 8, 1);
        put<float>(x.rec + 16, 20.f);
        put<int>(x.rec + 20, 1);
        put<int>(x.rec + 32, 1);
        put<P>(x.rec + 0x68, x.list);
        put<P>(x.list, 1);
        put<P>(x.list + 8, x.arr);
        put<uint32_t>(x.list + 16, 2);
        put<P>(x.arr, 1);
        put<uint32_t>(x.arr + 8, 8);
        put<uint32_t>(x.arr + 16, 8);
        put<int>(x.arr + 0x28, 1000);
        put<int>(x.arr + 0x2c, 9);
        put<int>(x.arr + 0x30, 2000);
        put<int>(x.arr + 0x34, 2);
    }
}
static void ticks(int n) {
    for (int i = 0; i < n; ++i) tick(nullptr, 1 / 30.0);
}
enum { VK_LOW = 0, VK_HIGH = 1 };
static int (*m_click)(const char*);
static const char* (*m_text)(const char*);
static void (*m_open)(int);
static int (*m_rows)();
static void press(int which, int n = 60) {
    last.clear();
    if (!m_click(which == VK_LOW ? "Set Low Calories" : "Set High Calories")) {
        std::puts("FAIL click");
        ++fails;
    }
    ticks(n);
}
static bool has(const char* row, const char* s) {
    std::string v = m_text(row);
    bool k = v.find(s) != v.npos;
    if (!k) std::printf("      %s = %s\n", row, v.c_str());
    return k;
}
int main() {
    SetConsoleOutputCP(65001);
    image = (P)VirtualAlloc(0, 0x0AC00000, MEM_RESERVE, PAGE_READWRITE);
    VirtualAlloc((void*)(image + 0x0ABC0000), 0x20000, MEM_COMMIT, PAGE_READWRITE);
    oldh = (P)VirtualAlloc(0, 0x1000000, MEM_RESERVE, PAGE_READWRITE);
    VirtualAlloc((void*)oldh, 0x400000, MEM_COMMIT, PAGE_READWRITE);
    VirtualAlloc((void*)(oldh + 0x800000), 0x400000, MEM_COMMIT, PAGE_READWRITE);
    young = (P)VirtualAlloc(0, 0x200000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    put<P>(image + 0x0ABCE178, young);
    put<P>(image + 0x0ABCE1E8, oldh);
    build(oldh + 0x900000, oldh + 0x910000, young + 0x1000);
    vise_host_api_v1 api{};
    api.size = sizeof api;
    api.abi_major = 1;
    api.abi_minor = 4;
    api.log = h_log;
    api.register_tick = h_tick;
    api.unregister_tick = h_untick;
    api.query_capability = h_cap;
    api.invoke_native = h_native;
    api.target_image = h_image;
    api.register_hud = h_hud;
    api.unregister_hud = h_unhud;
    HMODULE m = LoadLibraryW(L"CaloriesEditor.asi");
    CHECK(m);
    if (!m) return 1;
    auto init = (vise_plugin_entry_fn)(void*)GetProcAddress(m, "vise_plugin_init");
    auto down = (vise_plugin_shutdown_fn)(void*)GetProcAddress(m, "vise_plugin_shutdown");
    vise_plugin_info_v1 info{};
    stamp = 1;
    CHECK(init(&api, &info) != VISE_OK);
    stamp = 0x6AF783D4;
    CHECK(init(&api, &info) == VISE_OK);
    CHECK(info.abi_minor == 4);
    std::vector<u8> snapO((u8*)oldh + 0x900000, (u8*)oldh + 0x920000), snapY((u8*)young, (u8*)young + 0x200000);
    ticks(40);
    CHECK(tick && hud);
    // the menu loads after the plugin
    HMODULE mm = LoadLibraryW(L"vise-menu.asi");
    CHECK(mm);
    m_click = (decltype(m_click))(void*)GetProcAddress(mm, "t_click");
    m_text = (decltype(m_text))(void*)GetProcAddress(mm, "t_text");
    m_open = (decltype(m_open))(void*)GetProcAddress(mm, "t_open");
    m_rows = (decltype(m_rows))(void*)GetProcAddress(mm, "t_rows");
    CHECK(m_rows() == 0);
    ticks(40);
    CHECK(m_rows() == 4);
    CHECK(has("title", "CaloriesEditor"));
    CHECK(has("Status", "Loading"));
    m_open(1);
    ticks(60);
    CHECK(has("Status", "Lucia: 20 calories, weight level 2 of 4"));
    CHECK(!std::memcmp(snapY.data(), (void*)young, snapY.size()));
    P L = W[1].rec, J = W[0].rec;
    press(VK_LOW);
    CHECK(get<float>(L + 16) == -50.f);
    CHECK(get<float>(J + 16) == 20.f);
    CHECK(last.find("lose weight") != last.npos);
    {
        std::vector<u8> y = snapY;
        float v = -50;
        std::memcpy(&y[L + 16 - young], &v, 4);
        CHECK(!std::memcmp(y.data(), (void*)young, y.size()));
        CHECK(!std::memcmp(snapO.data(), (void*)(oldh + 0x900000), snapO.size()));
    }
    CHECK(has("Status", "Lucia: -50 calories"));
    CHECK(has("Last Change", "Lucia: low calories set (20 -> -50). Sleep to lose weight."));
    put<int>(L + 12, -1);
    press(VK_HIGH);
    CHECK(get<float>(L + 16) == 125.f);
    CHECK(get<int>(L + 12) == 0);
    put<int>(L + 12, 1);
    press(VK_HIGH);
    CHECK(get<int>(L + 12) == 1);
    playing = H[0];
    press(VK_LOW);
    CHECK(get<float>(J + 16) == -50.f);
    CHECK(get<float>(L + 16) == 125.f);
    put<float>(J + 16, 10.f);
    put<int>(W[0].arr + 0x34, 4);
    press(VK_LOW);
    CHECK(get<float>(J + 16) == -50.f);
    CHECK(last.find("set it again") != last.npos);
    put<int>(W[0].arr + 0x34, 2);
    put<float>(J + 16, 10.f);
    put<int>(J + 8, 0);
    press(VK_LOW);
    CHECK(get<float>(J + 16) == 10.f);
    CHECK(last.find("lowest") != last.npos);
    put<int>(J + 8, 3);
    press(VK_HIGH);
    CHECK(get<float>(J + 16) == 10.f);
    CHECK(last.find("highest") != last.npos);
    put<int>(J + 8, 1);
    put<uint32_t>(W[0].owner + 0x58, 7);
    press(VK_HIGH);
    CHECK(get<float>(J + 16) == 10.f);
    CHECK(last.find("locked") != last.npos);
    put<uint32_t>(W[0].owner + 0x58, 0);
    put<int>(J + 20, 4);
    press(VK_HIGH, 520);
    CHECK(get<float>(J + 16) == 10.f);
    CHECK(last.find("No playable") == last.npos && last.find("Couldn't find") != last.npos);
    put<int>(J + 20, 1);
    playing = H[1];
    put<int>(L + 20, 4);
    put<int>(L + 4, 16);
    put<float>(L + 16, 10.f);
    press(VK_HIGH);
    CHECK(get<float>(L + 16) == 10.f);
    CHECK(last.find("locked") != last.npos);
    put<int>(L + 20, 1);
    put<int>(L + 4, 5);
    playing = H[0];
    // the garbage collector moves the record
    std::memcpy((void*)(young + 0x9000), (void*)W[0].phys, 0x200);
    std::memset((void*)W[0].phys, 0, 0x200);
    put<P>(W[0].owner + 0x50, young + 0x9000);
    J = young + 0x9008;
    press(VK_HIGH);
    CHECK(get<float>(J + 16) == 125.f);
    // the map moves (another save)
    put<P>(oldh + 0x900000, 0);
    build(oldh + 0x100000, oldh + 0x110000, oldh + 0x120000);
    J = W[0].rec;
    press(VK_HIGH, 200);
    CHECK(get<float>(J + 16) == 125.f);
    // faded screen and unknown structure: nothing is written
    put<float>(J + 16, 10.f);
    faded = true;
    press(VK_LOW, 520);
    CHECK(get<float>(J + 16) == 10.f);
    CHECK(last.find("No playable") != last.npos);
    faded = false;
    put<P>(oldh + 0x100000, 0);
    press(VK_LOW, 520);
    CHECK(get<float>(J + 16) == 10.f);
    CHECK(last.find("Nothing was changed") != last.npos);
    m_open(0);
    natives = false;
    press(VK_LOW);
    CHECK(last.empty());
    CHECK(hud != nullptr);
    down(&api);
    CHECK(!tick && !hud);
    CHECK(m_rows() == 0);
    CHECK(has("title", "none"));
    std::printf("%d failures\n", fails);
    return fails != 0;
}
