#pragma once
#include "core/Types.hpp"
#include <string>

namespace SatyrAV{

class Config{
public:
	static Config& Instance();

	void Load(const std::string& path);
	// (1.8.1) NOT UNIT-TESTED — this overload only forwards to
	// Save(configPath), and configPath is the user's real config file. A
	// test would either re-test the forwarding or write into the
	// developer's home directory. Save(path) carries all the logic and is
	// covered in tests/test_config.cpp.
	void Save();
	void Save(const std::string& path);
	void EnsureDefaults();

	// Font
	std::string fontPath     = "";
	// (1.6.1) Optional italic/bold/bold-italic face paths. Empty = no
	// dedicated face for that style; the renderer falls back to regular.
	// Project-level [Options] in schema.toml can override these per project.
	std::string fontPathItalic     = "";
	std::string fontPathBold       = "";
	std::string fontPathBoldItalic = "";
	int fontSize             = 25;
	// (2.2.0) Options → Font Colour: the accent colour of the operator UI on
	// the master (see UiColours). Saved as `[display] font_colour`.
	Colour fontColour        = Colours::ORANGE;
	static std::string FontColourName(const Colour& c);
	static Colour FontColourFromName(const std::string& name);

	// Display
	int masterWidth          = 1280;
	int masterHeight         = 720;
	bool fullscreen          = false;
	int slaveDisplayIndex    = 1;
	// (1.5) Dev-mode slave window. When true, InitSlave opens the slave
	// as a resizable, decorated window on the primary display instead of
	// fullscreen on `slaveDisplayIndex`. Production setups leave this off.
	bool slaveWindowed       = false;
	// (1.5) Capture-mirror window. Borderless-fullscreen on a separate
	// display that shows the slave's pre-targeted-display composite at
	// slave logical resolution — feeds a capture card / recorder.
	// Disabled at runtime when slaveWindowed is on, but the values here
	// are preserved so switching back to fullscreen restores the choice.
	bool captureEnabled      = false;
	int  captureDisplayIndex = 0;

	// (1.6.3) Output audio device. Empty string = default device (matches
	// pre-1.6.3 behaviour where SDL_OpenAudioDevice was called with
	// `device = nullptr`). Non-empty = a device name as returned by
	// SDL_GetAudioDeviceName(i, 0). The Options screen lists every
	// detected output device so the user can pick a specific HDMI/USB
	// interface for production setups where sound and video go to
	// different boxes.
	std::string audioDeviceName = "";

	// Paths
	std::string projectsDir  = "";
	std::string lastProject  = "";
	std::string configPath   = "";
	// (1.6.1) Shared fonts directory. Sits parallel to `projectsDir` —
	// `~/Documents/SatyrAV/FONTS` on Windows, `~/satyrav/FONTS` elsewhere
	// — and `font.path` / `font.italic` / etc. accept either an absolute
	// path or a bare filename that's resolved against this directory.
	std::string fontsDir     = "";

	// Resolve a font reference: if `name` already contains a path
	// separator or drive letter it's returned as-is; otherwise it's
	// prepended with `fontsDir`. Empty `name` returns empty.
	std::string ResolveFontPath(const std::string& name) const;

	// Video preload
	int videoPreloadBudgetMB  = 4096; // 4 GB total across all preloaded videos
	int videoPreloadMaxSeconds = 60;  // per-video cap on preload length
	// (2.0.0) Safety switch for the zero-copy hardware path. When false the
	// decoder goes back to its own D3D11 device and the read-back route used
	// before 2.0.0 — a way out, without rebuilding, if a venue machine's GPU
	// driver misbehaves. `[video] zero_copy` in config.toml.
	bool videoZeroCopy = true;

	// (2.1.0) Show the time of day, the time in the current scene and the
	// time since the show started on the master window. Off by default.
	// `[display] show_clock` in config.toml, a toggle in Options.
	bool showClock = false;

	// Write the show log (.log) and the per-act subtitles (.srt / .ass)
	// in the project's showlog/ folder while a show runs. Off by default:
	// only wanted for shows that are recorded. `[showlog] enabled` in
	// config.toml, a toggle in Options.
	bool showLogEnabled = false;
	// (2.2.0) The performance log: <project>/perflog/, while a show runs.
	bool perfLogEnabled = false;

private:
	Config() = default;
};

} // namespace SatyrAV
