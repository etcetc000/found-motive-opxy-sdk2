// Private Looper service boundary. Card and pool operations run only on worker jobs.
#pragma once
#include <opxy/extension/Worker.hpp>
#include <opxy/extension/LivePanel.hpp>
namespace opxy::looper_io {
inline void post(void (*job)(u32), u32 arg) { worker::post(job, nullptr, arg); }
inline live_input::PanelState panel{};
inline void popup(const char* text) { if (panel.notify) panel.notify(text); }
inline u32 now_ms() { return panel.milliseconds; }
inline void gui_transport(u32& bpm, bool& playing, u32& ticks) {
    bpm = panel.transport.bpm_x10;
    playing = panel.transport.playing;
    ticks = panel.transport.ticks96;
}
inline Transport audio_transport() { return live_input::audioTransport(); }
inline u32 project_generation() { return panel.generation; }
inline u32 engine_page_keys() {
    return panel.companion ? 0x80000000u | (panel.shift ? 16u : 0u) | panel.held : 0;
}
inline bool aux_button() { return panel.input && (panel.held & 8u); }
}
