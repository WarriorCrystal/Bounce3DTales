// What the runtime needs from the machine it runs on (3DS, or PC for testing).
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace plat {
void lock();    // the single "Java lock": only its holder runs game code
void unlock();
void sleep_ms(int ms);
int64_t millis();
bool start_thread(void (*entry)(void*), void* arg);
// Identifies the calling thread.
uintptr_t thread_id();

bool read_resource(const std::string& name, std::vector<uint8_t>& out);
bool read_save(const std::string& name, std::vector<uint8_t>& out);
bool write_save(const std::string& name, const std::vector<uint8_t>& data);

// Shows a finished frame (ARGB8888, w*h). Called with the Java lock held.
void present(const uint32_t* pixels, int w, int h);

// Music: `id` identifies the pre-rendered track.
void music_play(uint32_t id, bool loop, int volume);
void music_stop();
bool music_playing();

const char* locale();
void quit();
void fatal(const char* message);
}
