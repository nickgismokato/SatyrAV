#include "render/SystemInfo.hpp"
#include "render/Renderer.hpp"
#include "core/Platform.hpp"
#include "core/Version.hpp"
#include <cstdio>

#ifdef _WIN32
#include <d3d11.h>
#include <dxgi1_4.h>
#endif

namespace SatyrAV{
namespace SystemInfo{

namespace{

#ifdef _WIN32
std::string Mb(long long bytes){ return std::to_string(bytes / (1024 * 1024)) + " MB"; }

// The DXGI adapter under an SDL direct3d11 renderer, with a reference the
// caller releases. Null for any other renderer.
IDXGIAdapter* AdapterOf(SDL_Renderer* renderer){
	if(!renderer) return nullptr;
	auto* device = (ID3D11Device*)SDL_GetPointerProperty(SDL_GetRendererProperties(renderer),
		SDL_PROP_RENDERER_D3D11_DEVICE_POINTER, nullptr);
	if(!device) return nullptr;
	IDXGIDevice* dxgi = nullptr;
	if(FAILED(device->QueryInterface(__uuidof(IDXGIDevice), (void**)&dxgi)) || !dxgi) return nullptr;
	IDXGIAdapter* adapter = nullptr;
	dxgi->GetAdapter(&adapter);
	dxgi->Release();
	return adapter;
}

std::string Narrow(const wchar_t* w){
	char buf[256] = {};
	WideCharToMultiByte(CP_UTF8, 0, w, -1, buf, sizeof(buf) - 1, nullptr, nullptr);
	return buf;
}
#endif

std::string Vsync(SDL_Renderer* r){
	if(!r) return "-";
	int v = 0;
	if(!SDL_GetRenderVSync(r, &v)) return "?";
	return v == 0 ? "off" : v == 1 ? "on" : std::to_string(v);
}

} // namespace

std::vector<std::string> Describe(Renderer& r){
	std::vector<std::string> h;
	h.push_back("SatyrAV " + std::string(SATYR_AV_VERSION));
	h.push_back("OS: " + Platform::OsName());
	const std::string cpu = Platform::CpuModel();
	h.push_back("CPU: " + (cpu.empty() ? std::string("unknown") : cpu) + ", "
		+ std::to_string(SDL_GetNumLogicalCPUCores()) + " logical cores");
	h.push_back("RAM: " + std::to_string(SDL_GetSystemRAM()) + " MB");

	bool gpu = false;
#ifdef _WIN32
	if(IDXGIAdapter* a = AdapterOf(r.GetSlave())){
		DXGI_ADAPTER_DESC d{};
		if(SUCCEEDED(a->GetDesc(&d))){
			std::string line = "GPU: " + Narrow(d.Description) + ", "
				+ Mb((long long)d.DedicatedVideoMemory) + " dedicated VRAM";
			LARGE_INTEGER v{};
			if(SUCCEEDED(a->CheckInterfaceSupport(__uuidof(IDXGIDevice), &v))){
				char buf[64];
				std::snprintf(buf, sizeof(buf), ", driver %u.%u.%u.%u",
					(unsigned)HIWORD(v.HighPart), (unsigned)LOWORD(v.HighPart),
					(unsigned)HIWORD(v.LowPart), (unsigned)LOWORD(v.LowPart));
				line += buf;
			}
			h.push_back(line);
			gpu = true;
		}
		a->Release();
	}
#endif
	if(!gpu) h.push_back("GPU: not read on this platform or renderer");

	auto name = [](SDL_Renderer* x){ return x ? std::string(SDL_GetRendererName(x)) : std::string("-"); };
	h.push_back("Renderers: master " + name(r.GetMaster()) + ", slave " + name(r.GetSlave())
		+ " | vsync: master " + Vsync(r.GetMaster()) + ", slave " + Vsync(r.GetSlave())
		+ ", capture " + (r.HasCapture() ? "asked for" : "-"));

	int count = 0;
	SDL_DisplayID* ids = SDL_GetDisplays(&count);
	for(int i = 0; ids && i < count; i++){
		const SDL_DisplayMode* m = SDL_GetCurrentDisplayMode(ids[i]);
		const char* dn = SDL_GetDisplayName(ids[i]);
		char buf[200];
		std::snprintf(buf, sizeof(buf), "Display %d: %s, %dx%d at %.2f Hz", i,
			dn ? dn : "?", m ? m->w : 0, m ? m->h : 0, m ? (double)m->refresh_rate : 0.0);
		h.push_back(buf);
	}
	SDL_free(ids);
	return h;
}

bool GpuMemory(SDL_Renderer* renderer, int64_t& used, int64_t& budget){
#ifdef _WIN32
	IDXGIAdapter* a = AdapterOf(renderer);
	if(!a) return false;
	IDXGIAdapter3* a3 = nullptr;
	bool ok = false;
	if(SUCCEEDED(a->QueryInterface(__uuidof(IDXGIAdapter3), (void**)&a3)) && a3){
		DXGI_QUERY_VIDEO_MEMORY_INFO info{};
		if(SUCCEEDED(a3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info))){
			used = (int64_t)info.CurrentUsage;
			budget = (int64_t)info.Budget;
			ok = true;
		}
		a3->Release();
	}
	a->Release();
	return ok;
#else
	(void)renderer; (void)used; (void)budget;
	return false;
#endif
}

double SlaveRefreshHz(Renderer& r){
	SDL_Window* w = r.GetSlaveWindow();
	const SDL_DisplayID id = w ? SDL_GetDisplayForWindow(w) : 0;
	const SDL_DisplayMode* m = id ? SDL_GetCurrentDisplayMode(id) : nullptr;
	return (m && m->refresh_rate > 1.0f) ? (double)m->refresh_rate : 60.0;
}

} // namespace SystemInfo
} // namespace SatyrAV
