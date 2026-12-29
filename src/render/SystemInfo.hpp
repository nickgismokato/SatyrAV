#pragma once
#include <SDL3/SDL.h>
#include <cstdint>
#include <string>
#include <vector>

namespace SatyrAV{

class Renderer;

// (2.2.0) The machine, for the performance log: header lines once per show,
// and GPU memory once a second.
namespace SystemInfo{

// OS, CPU, RAM, GPU and driver, displays, renderers and vsync.
std::vector<std::string> Describe(Renderer& r);

// The GPU under `renderer`: memory in use by SatyrAV and the budget the OS
// gives it. Windows (DXGI) only; false elsewhere.
bool GpuMemory(SDL_Renderer* renderer, int64_t& used, int64_t& budget);

// Refresh rate of the display the slave is on, or 60 when unknown.
double SlaveRefreshHz(Renderer& r);

} // namespace SystemInfo

} // namespace SatyrAV
