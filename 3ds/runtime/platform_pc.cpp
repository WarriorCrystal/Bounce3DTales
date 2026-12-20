// Headless PC build, used to test the converted game quickly.
// usage: bounce <resource dir> <save dir> <width> <height> <script>
// Script lines: "<ms> press|down|up <key>", "<ms> shot <file.ppm>", "<ms> quit".
#include "game.h"
#include "lower.h"
#include "midp.h"
#include "platform.h"

#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <thread>

namespace {
std::mutex java_lock;
std::string resource_dir, save_dir;
std::vector<uint32_t> frame;
int frame_w, frame_h, frames;
const char* language = "en-US";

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
}

namespace plat {
void lock() { java_lock.lock(); }
void unlock() { java_lock.unlock(); }
void sleep_ms(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms > 0 ? ms : 1)); }
int64_t millis() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
bool start_thread(void (*entry)(void*), void* arg) {
    std::thread(entry, arg).detach();
    return true;
}
uintptr_t thread_id() { return std::hash<std::thread::id>()(std::this_thread::get_id()); }
bool read_resource(const std::string& name, std::vector<uint8_t>& out) { return read_file(resource_dir + "/" + name, out); }
bool read_save(const std::string& name, std::vector<uint8_t>& out) { return read_file(save_dir + "/" + name, out); }
bool write_save(const std::string& name, const std::vector<uint8_t>& data) {
    FILE* f = std::fopen((save_dir + "/" + name).c_str(), "wb");
    if (!f) return false;
    bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
    return !std::fclose(f) && ok;
}
void present(const uint32_t* pixels, int w, int h) {
    frame.assign(pixels, pixels + size_t(w) * h);
    frame_w = w;
    frame_h = h;
    frames++;
}
void music_play(uint32_t id, bool loop, int volume) { std::printf("music %08x loop=%d volume=%d\n", id, loop, volume); }
void music_stop() {}
bool music_playing() { return false; }
const char* locale() { return language; }
void quit() { std::exit(0); }
void fatal(const char* message) {
    std::printf("fatal: %s\n", message);
    std::exit(1);
}
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 6) return 2;
    resource_dir = argv[1];
    save_dir = argv[2];
    host::set_screen(std::atoi(argv[3]), std::atoi(argv[4]));
    if (const char* l = std::getenv("GAME_LOCALE")) language = l;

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
        std::printf("exception during start\n");
        return 1;
    }

    FILE* script = std::fopen(argv[5], "r");
    if (!script) return 2;
    int64_t start = plat::millis();
    char line[512], verb[16], arg[400];
    while (std::fgets(line, sizeof line, script)) {
        long at;
        arg[0] = 0;
        if (std::sscanf(line, "%ld %15s %399s", &at, verb, arg) < 2) continue;
        while (plat::millis() - start < at && !host::quit_requested()) java::yield_ms(5);
        std::string v = verb;
        if (v == "quit") break;
        if (v == "lower") {  // preview of the 3DS lower screen
            static javax::microedition::lcdui::Image* panel = nullptr;
            if (!panel) {
                gc::add_root(&panel);
                panel = javax::microedition::lcdui::Image::create(320, 240);
                panel->mutable_ = true;
            }
            lower::render(panel, -1, nullptr);
            FILE* f = std::fopen(arg, "wb");
            std::fprintf(f, "P6 320 240 255\n");
            for (int i = 0; i < 320 * 240; i++) {
                std::fputc(panel->px[i] >> 16 & 255, f);
                std::fputc(panel->px[i] >> 8 & 255, f);
                std::fputc(panel->px[i] & 255, f);
            }
            std::fclose(f);
            continue;
        }
        if (v == "shot") {
            FILE* f = std::fopen(arg, "wb");
            std::fprintf(f, "P6 %d %d 255\n", frame_w, frame_h);
            for (uint32_t p : frame) {
                std::fputc(p >> 16 & 255, f);
                std::fputc(p >> 8 & 255, f);
                std::fputc(p & 255, f);
            }
            std::fclose(f);
            std::printf("shot %s after %d frames\n", arg, frames);
        } else if (v == "press") {
            host::key(std::atoi(arg), true);
            java::yield_ms(120);
            host::key(std::atoi(arg), false);
        } else {
            host::key(std::atoi(arg), v == "down");
        }
    }
    std::fclose(script);
    // Java threads are still running; leave without unwinding them.
    std::fflush(stdout);
    std::_Exit(0);
}
