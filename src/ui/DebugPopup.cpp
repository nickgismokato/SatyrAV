#include "ui/DebugPopup.hpp"
#include "core/Version.hpp"
#include "core/PerfLog.hpp"
#include <cstdio>

namespace SatyrAV{

void DebugPopup::Draw(Renderer& r, TextRenderer& text){
	if(!visible) return;

	int lineH = text.GetLineHeight() + 2;

	// Two-column layout
	int colW = 340;
	int totalW = colW * 2 + 40;
	// Count max lines in either column to compute height
	int leftLines = 15; // version + scene(3) + command(4) + display(4) + backstage(2)
	int rightLines = 17; // fonts(4) + cache(3) + video(4) + blank(1) + performance(5)
	int maxLines = (leftLines > rightLines) ? leftLines : rightLines;
	int totalH = maxLines * lineH + 60 + lineH + 8; // + footer hint row

	DrawBox(r, text, "Debug", totalW, totalH);
	auto* renderer = r.GetMaster();

	Colour hdr = UiColours::Accent();
	Colour txt = Colours::WHITE;
	Colour ok  = Colours::LIME_GREEN;
	Colour err = {0xFF, 0x44, 0x44, 0xFF};
	Colour dim = {0x90, 0xA0, 0xB0, 0xFF};

	// ── Left column ──────────────────────────────────────
	int lx = boxX + 16;
	int y = boxY + 40;

	std::string ver = "SatyrAV v" + std::string(SATYR_AV_VERSION);
	text.DrawText(renderer, ver, lx, y, hdr); y += lineH + 2;

	text.DrawText(renderer, "Scene", lx, y, hdr); y += lineH;
	text.DrawText(renderer, "  Akt:   " + info.currentAktName, lx, y, txt); y += lineH;
	text.DrawText(renderer, "  Scene: " + info.currentSceneName, lx, y, txt); y += lineH;
	y += 4;

	text.DrawText(renderer, "Last command", lx, y, hdr); y += lineH;
	std::string cmdDisplay = info.lastCommand;
	if(cmdDisplay.size() > 38) cmdDisplay = cmdDisplay.substr(0, 35) + "...";
	text.DrawText(renderer, "  " + cmdDisplay, lx, y, txt); y += lineH;
	if(!info.lastCommandPath.empty()){
		std::string pathDisplay = info.lastCommandPath;
		if(pathDisplay.size() > 36) pathDisplay = "..." + pathDisplay.substr(pathDisplay.size() - 33);
		text.DrawText(renderer, "  " + pathDisplay, lx, y, txt); y += lineH;
		Colour fc = info.lastCommandFileExists ? ok : err;
		std::string status = info.lastCommandFileExists ? "  EXISTS" : "  NOT FOUND";
		text.DrawText(renderer, status, lx, y, fc); y += lineH;
	}
	y += 4;

	text.DrawText(renderer, "Slave display", lx, y, hdr); y += lineH;
	std::string res = "  " + std::to_string(info.slaveWidth) + "x" + std::to_string(info.slaveHeight)
		+ "  [Display " + std::to_string(info.slaveDisplayIndex) + "]";
	text.DrawText(renderer, res, lx, y, txt); y += lineH;
	// (2.1.0) Capture mirror: green when the window shows the slave's
	// canvas pixel for pixel, orange when SDL has to scale it.
	if(info.captureContentW <= 0){
		text.DrawText(renderer, "  Capture: off", lx, y, dim);
	} else{
		const bool oneToOne = info.captureContentW == info.captureWindowW
			&& info.captureContentH == info.captureWindowH;
		std::string cap = "  Capture: "
			+ std::to_string(info.captureContentW) + "x" + std::to_string(info.captureContentH)
			+ (oneToOne ? " 1:1" : " -> " + std::to_string(info.captureWindowW)
				+ "x" + std::to_string(info.captureWindowH));
		text.DrawText(renderer, cap, lx, y, oneToOne ? ok : Colours::ORANGE);
	}
	y += lineH;
	y += 4;

	// (2.0.2) The backstage screen's last POST. Red when it failed, so a
	// dead ticker is noticed during the show rather than after it.
	text.DrawText(renderer, "Backstage", lx, y, hdr); y += lineH;
	std::string bs = info.backstageText;
	if(bs.size() > 38) bs = bs.substr(0, 35) + "...";
	Colour bsCol = txt;
	switch(info.backstageLook){
		case DebugInfo::BackstageLook::Off:     bsCol = dim; break;
		case DebugInfo::BackstageLook::Neutral: bsCol = txt; break;
		case DebugInfo::BackstageLook::Ok:      bsCol = ok;  break;
		case DebugInfo::BackstageLook::Failed:  bsCol = err; break;
	}
	text.DrawText(renderer, "  " + bs, lx, y, bsCol);

	// ── Right column ─────────────────────────────────────
	int rx = boxX + colW + 24;
	y = boxY + 40 + lineH + 2; // align with left column after version

	text.DrawText(renderer, "Font sizes", rx, y, hdr); y += lineH;
	text.DrawText(renderer, "  Global:  " + std::to_string(info.globalFontSize), rx, y, txt); y += lineH;
	text.DrawText(renderer, "  Project: " + std::to_string(info.projectFontSize), rx, y, txt); y += lineH;
	text.DrawText(renderer, "  Scene:   " + std::to_string(info.sceneFontSize), rx, y, txt); y += lineH;
	y += 4;

	text.DrawText(renderer, "Cache", rx, y, hdr); y += lineH;
	text.DrawText(renderer, "  Files: " + std::to_string(info.preloadedFiles), rx, y, txt); y += lineH;
	char sizeBuf[64];
	if(info.cacheSize >= 1024 * 1024){
		snprintf(sizeBuf, sizeof(sizeBuf), "  Size: %.1f MB", (double)info.cacheSize / (1024.0 * 1024.0));
	} else{
		snprintf(sizeBuf, sizeof(sizeBuf), "  Size: %zu KB", info.cacheSize / 1024);
	}
	text.DrawText(renderer, sizeBuf, rx, y, txt); y += lineH;
	y += 4;

	text.DrawText(renderer, "Video buffer", rx, y, hdr); y += lineH;
	std::string vbuf = "  Frames: " + std::to_string(info.videoBufferedFrames)
		+ " / " + std::to_string(info.videoRingSize);
	text.DrawText(renderer, vbuf, rx, y, txt); y += lineH;

	// (2.0.0) Decode path. Software is drawn in orange rather than red: it is
	// a working state, just an expensive one, and on Linux it is the only
	// path there is. Green for hardware makes "did D3D11VA engage?" a glance
	// instead of a guess.
	const char* modeStr = "-";
	Colour modeCol = txt;
	switch(info.videoDecodeMode){
		// Zero-copy is the intended state and is the only one drawn green.
		// Read-back is hardware decode working, but through the slower route:
		// plain white, so it reads as fine but is distinguishable at a glance.
		case DecodeMode::HardwareZeroCopy:
			modeStr = "Hardware (zero-copy)"; modeCol = ok; break;
		case DecodeMode::Hardware:
			modeStr = "Hardware (read-back)"; modeCol = txt; break;
		case DecodeMode::Software:
			modeStr = "Software"; modeCol = Colours::ORANGE; break;
		case DecodeMode::None:
			modeStr = "no video"; modeCol = dim; break;
	}
	text.DrawText(renderer, std::string("  Decode: ") + modeStr, rx, y, modeCol); y += lineH;

	// (2.0.0) Concurrent standalone sounds — more than one is now possible.
	text.DrawText(renderer,
		"  Sounds: " + std::to_string(info.activeSounds), rx, y,
		info.activeSounds > 0 ? txt : dim);
	y += lineH + 4;

	// (2.2.0) The performance log's last second.
	text.DrawText(renderer, "Performance (last second)", rx, y, hdr); y += lineH;
	const Perf::Live& pl = Perf::LastSecond();
	if(!Perf::Running()){
		text.DrawText(renderer, "  Log off, or no show running", rx, y, dim); y += lineH;
	} else if(!pl.valid){
		text.DrawText(renderer, "  Measuring...", rx, y, dim); y += lineH;
	} else{
		char buf[96];
		std::snprintf(buf, sizeof(buf), "  %.0f fps  %.1f / %.1f ms max",
			pl.fps, pl.frameAvgMs, pl.frameMaxMs);
		text.DrawText(renderer, buf, rx, y, txt); y += lineH;
		std::snprintf(buf, sizeof(buf), "  Over 33 ms: %d   Spikes: %d", pl.over33, pl.spikes);
		text.DrawText(renderer, buf, rx, y, pl.spikes ? Colours::ORANGE : txt); y += lineH;
		int worst = 0;
		for(int k = 1; k < (int)Perf::Stage::Count; k++)
			if(pl.stageAvgMs[k] > pl.stageAvgMs[worst]) worst = k;
		std::snprintf(buf, sizeof(buf), "  Most: %s %.1f ms", Perf::StageName((Perf::Stage)worst),
			pl.stageAvgMs[worst]);
		text.DrawText(renderer, buf, rx, y, txt); y += lineH;
		std::snprintf(buf, sizeof(buf), "  Text rasterised: %lld /s", (long long)pl.textRasterised);
		text.DrawText(renderer, buf, rx, y, txt); y += lineH;
	}

	// (1.6) Footer hint — sub-menus reachable from this popup.
	int footerY = boxY + totalH - lineH - 10;
	text.DrawTextCentered(renderer,
		"Press S: Display rect    O: Project scanner (also C)",
		boxX + totalW / 2, footerY, dim);
}

} // namespace SatyrAV
