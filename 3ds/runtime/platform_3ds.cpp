// Nintendo 3DS: game on the top screen, artwork and touch buttons below.
#include "game.h"
#include "lower.h"
#include "midp.h"
#include "platform.h"

#include <3ds.h>
#include <sys/stat.h>
#include <cstdio>
#include <cstdlib>

extern "C" u32 __stacksize__ = 256 * 1024;

namespace {
LightLock java_lock;
volatile bool suspended = false;
volatile bool quit_flag = false;
const char* SAVE_DIR = "sdmc:/3ds/BounceTales";
ndspWaveBuf wave;
u8* track_data = nullptr;
u32 track_samples = 0;
ndspAdpcmData track_start;  // decoder state at the first frame, restored on each loop
size_t track_capacity = 0;
uint32_t track_id = 0;
bool audio_ready = false;

bool read_file(const std::string& path, std::vector<uint8_t>& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    out.resize(std::ftell(f));
    std::fseek(f, 0, SEEK_SET);
    bool ok = std::fread(out.data(), 1, out.size(), f) == out.size();
    std::fclose(f);
    return ok;
}

struct Button {
    u32 mask;
    int code;
};
// Nokia key codes: -1..-4 directions, -5 centre, -7 right soft key, -6 left soft key.
const Button buttons[] = {
    {KEY_UP, -1},    {KEY_DOWN, -2},  {KEY_LEFT, -3}, {KEY_RIGHT, -4}, {KEY_A, -5},      {KEY_X, -1},
    {KEY_B, -7},     {KEY_START, -7}, {KEY_SELECT, -6}, {KEY_Y, '*'},  {KEY_L, '*'},     {KEY_R, '*'},
};

void apt_hook(APT_HookType type, void*) {
    bool leaving = type == APTHOOK_ONSUSPEND || type == APTHOOK_ONSLEEP;
    bool back = type == APTHOOK_ONRESTORE || type == APTHOOK_ONWAKEUP;
    if (!leaving && !back) return;
    LightLock_Lock(&java_lock);
    suspended = leaving;
    host::visible(!leaving);
    if (audio_ready) ndspChnSetPaused(0, leaving);
    LightLock_Unlock(&java_lock);
}
}  // namespace

namespace plat {
void lock() { LightLock_Lock(&java_lock); }
void unlock() { LightLock_Unlock(&java_lock); }
void sleep_ms(int ms) { svcSleepThread(s64(ms > 0 ? ms : 1) * 1000000); }
int64_t millis() { return int64_t(osGetTime()); }
bool start_thread(void (*entry)(void*), void* arg) {
    s32 priority = 0x30;
    svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
    // Below the main thread, so input is handled as soon as it wakes.
    return threadCreate(entry, arg, 256 * 1024, 0x31, -2, true) != nullptr;
}
uintptr_t thread_id() { return reinterpret_cast<uintptr_t>(getThreadLocalStorage()); }
bool read_resource(const std::string& name, std::vector<uint8_t>& out) { return read_file("romfs:/" + name, out); }
bool read_save(const std::string& name, std::vector<uint8_t>& out) {
    return read_file(std::string(SAVE_DIR) + "/" + name, out);
}
bool write_save(const std::string& name, const std::vector<uint8_t>& data) {
    FILE* f = std::fopen((std::string(SAVE_DIR) + "/" + name).c_str(), "wb");
    if (!f) return false;
    bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
    return !std::fclose(f) && ok;
}

// The top screen's framebuffer is stored as columns, bottom to top.
void present(const uint32_t* pixels, int w, int h) {
    if (suspended) return;
    u16 fb_height, fb_width;
    u16* fb = reinterpret_cast<u16*>(gfxGetFramebuffer(GFX_TOP, GFX_LEFT, &fb_height, &fb_width));
    int columns = w < fb_width ? w : fb_width, rows = h < fb_height ? h : fb_height;
    for (int y = 0; y < rows; y++) {
        const uint32_t* in = pixels + y * w;
        u16* out = fb + (fb_height - 1 - y);
        for (int x = 0; x < columns; x++, out += fb_height) {
            uint32_t p = in[x];
            *out = u16((p >> 8 & 0xf800) | (p >> 5 & 0x07e0) | (p >> 3 & 0x001f));
        }
    }
    gfxFlushBuffers();
    gfxScreenSwapBuffers(GFX_TOP, false);
}

static void present_lower(const uint32_t* pixels) {
    u16 fb_height, fb_width;
    u16* fb = reinterpret_cast<u16*>(gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, &fb_height, &fb_width));
    for (int y = 0; y < 240; y++) {
        u16* out = fb + (fb_height - 1 - y);
        for (int x = 0; x < 320; x++, out += fb_height) {
            uint32_t p = pixels[y * 320 + x];
            *out = u16((p >> 8 & 0xf800) | (p >> 5 & 0x07e0) | (p >> 3 & 0x001f));
        }
    }
    gfxFlushBuffers();
    gfxScreenSwapBuffers(GFX_BOTTOM, false);
}

void music_stop() {
    if (audio_ready) ndspChnWaveBufClear(0);
    wave.status = NDSP_WBUF_FREE;
}
void music_play(uint32_t id, bool loop, int volume) {
    if (!audio_ready) return;
    music_stop();
    if (id != track_id) {
        char path[48];
        std::snprintf(path, sizeof path, "romfs:/music/%08lx.dsp", static_cast<unsigned long>(id));
        FILE* f = std::fopen(path, "rb");
        if (!f) return;
        // Header: sample count and the track's predictor table.
        u32 samples = 0;
        u16 coefs[16];
        std::fseek(f, 0, SEEK_END);
        long size = std::ftell(f) - long(sizeof samples + sizeof coefs);
        std::fseek(f, 0, SEEK_SET);
        bool ok = size > 0 && std::fread(&samples, sizeof samples, 1, f) == 1 && std::fread(coefs, sizeof coefs, 1, f) == 1;
        if (ok && size_t(size) > track_capacity) {
            if (track_data) linearFree(track_data);
            track_data = static_cast<u8*>(linearAlloc(size));
            track_capacity = track_data ? size : 0;
        }
        ok = ok && track_data && std::fread(track_data, 1, size, f) == size_t(size);
        std::fclose(f);
        track_id = 0;
        if (!ok) return;
        DSP_FlushDataCache(track_data, size);
        ndspChnSetAdpcmCoefs(0, coefs);
        track_start = ndspAdpcmData{track_data[0], 0, 0};
        track_samples = samples;
        track_id = id;
    }
    wave = ndspWaveBuf();
    wave.data_vaddr = track_data;
    wave.nsamples = track_samples;
    wave.adpcm_data = &track_start;
    float mix[12] = {};
    mix[0] = mix[1] = volume / 100.0f;
    ndspChnSetMix(0, mix);
    wave.looping = loop;
    wave.status = NDSP_WBUF_FREE;
    ndspChnWaveBufAdd(0, &wave);
}
bool music_playing() { return audio_ready && (wave.status == NDSP_WBUF_QUEUED || wave.status == NDSP_WBUF_PLAYING); }

const char* locale() {
    u8 language = CFG_LANGUAGE_EN;
    if (R_SUCCEEDED(cfguInit())) {
        CFGU_GetSystemLanguage(&language);
        cfguExit();
    }
    switch (language) {
        case CFG_LANGUAGE_FR: return "fr";
        case CFG_LANGUAGE_DE: return "de";
        case CFG_LANGUAGE_IT: return "it";
        case CFG_LANGUAGE_ES: return "es-ES";
        case CFG_LANGUAGE_NL: return "nl-NL";
        case CFG_LANGUAGE_PT: return "pt-PT";
        case CFG_LANGUAGE_RU: return "ru-RU";
        default: return "en-US";
    }
}
void quit() {
    quit_flag = true;
    unlock();
    for (;;) sleep_ms(1000);
}
void fatal(const char* message) {
    consoleInit(GFX_BOTTOM, nullptr);
    std::printf("\nFatal error: %s\n\nPress START to exit.\n", message);
    while (aptMainLoop()) {
        hidScanInput();
        if (hidKeysDown() & KEY_START) break;
        gspWaitForVBlank();
    }
    std::exit(1);
}
}  // namespace plat

int main() {
    osSetSpeedupEnable(true);  // New 3DS: full clock speed and cache
    gfxInit(GSP_RGB565_OES, GSP_RGB565_OES, false);
    LightLock_Init(&java_lock);
    if (R_FAILED(romfsInit())) plat::fatal("cannot open the game data");
    mkdir("sdmc:/3ds", 0777);
    mkdir(SAVE_DIR, 0777);
    audio_ready = R_SUCCEEDED(ndspInit());
    if (audio_ready) {
        ndspChnSetInterp(0, NDSP_INTERP_LINEAR);
        ndspChnSetRate(0, 22050);
        ndspChnSetFormat(0, NDSP_FORMAT_MONO_ADPCM);
    }
    host::set_screen(400, 240);

    static aptHookCookie cookie;
    aptHook(&cookie, apt_hook, nullptr);

    int base = 0;
    java::attach_thread(&base + 1);
    game::register_roots();  // before anything allocates
    game::init_strings();
    static java::Object* midlet;
    gc::add_root(&midlet);
    try {
        midlet = game::new_midlet();
        java::obj<javax::microedition::midlet::MIDlet>(midlet)->m_startApp____V();
    } catch (java::Thrown&) {
        plat::unlock();
        plat::fatal("the game failed to start");
    }
    static javax::microedition::lcdui::Image* panel;
    gc::add_root(&panel);
    const char* notice = audio_ready ? nullptr : "No sound: dump sdmc:/3ds/dspfirm.cdc";
    int touched = -1;
    auto draw_panel = [&]() {
        try {
            lower::render(panel, touched, notice);
            plat::present_lower(panel->px);
        } catch (java::Thrown&) {
        }
    };
    panel = javax::microedition::lcdui::Image::create(320, 240);
    panel->mutable_ = true;
    draw_panel();
    plat::unlock();

    u32 held[sizeof buttons / sizeof *buttons] = {};
    while (!quit_flag && aptMainLoop()) {
        hidScanInput();
        u32 now = hidKeysHeld(), pressed = hidKeysDown();
        plat::lock();
        if (host::quit_requested()) quit_flag = true;
        for (size_t i = 0; i < sizeof buttons / sizeof *buttons; i++) {
            const Button& b = buttons[i];
            u32 mask = b.mask;
            // The d-pad and circle pad share a direction.
            if (mask == KEY_UP) mask = KEY_DUP | KEY_CPAD_UP;
            if (mask == KEY_DOWN) mask = KEY_DDOWN | KEY_CPAD_DOWN;
            if (mask == KEY_LEFT) mask = KEY_DLEFT | KEY_CPAD_LEFT;
            if (mask == KEY_RIGHT) mask = KEY_DRIGHT | KEY_CPAD_RIGHT;
            bool down = (now | pressed) & mask;
            if (down != bool(held[i])) {
                held[i] = down;
                host::key(b.code, down);
            }
        }
        int button = -1;
        if (now & KEY_TOUCH) {
            touchPosition touch;
            hidTouchRead(&touch);
            button = lower::button_at(touch.px, touch.py);
        }
        if (button != touched) {
            if (touched >= 0) host::key(lower::key_of(touched), false);
            touched = button;
            if (touched >= 0) host::key(lower::key_of(touched), true);
            draw_panel();
        }
        plat::unlock();
        gspWaitForVBlank();
    }

    // Keep the lock so no game thread runs while the process shuts down.
    plat::lock();
    if (audio_ready) ndspExit();
    romfsExit();
    gfxExit();
    return 0;
}
