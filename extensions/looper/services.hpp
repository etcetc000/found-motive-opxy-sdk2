// Private Looper service boundary. Card and pool operations run only on worker jobs.
#pragma once
#include <opxy/extension/Worker.hpp>
#include <opxy/time/Transport.hpp>
namespace opxy::looper_io {
inline void post(void (*job)(u32), u32 arg) { worker::post(job, nullptr, arg); }
void popup(const char* text);
u32 now_ms();
void gui_transport(u32& bpm, bool& playing, u32& ticks);
Transport audio_transport();
u32 project_generation();
u32 engine_page_keys();
bool aux_button();
}
