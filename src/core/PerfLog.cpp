#include "core/PerfLog.hpp"
#include "core/Platform.hpp"
#include "core/ShowLog.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>

namespace SatyrAV{
namespace Perf{

namespace fs = std::filesystem;

bool active = false;
namespace detail{ int64_t counters[(int)Counter::Count] = {}; }

namespace{

constexpr int STAGES = (int)Stage::Count;
constexpr int COUNTERS = (int)Counter::Count;
constexpr int GAUGES = (int)Gauge::Count;

struct State{
	std::ofstream csv, log;
	std::string csvBuf, logBuf;
	Sampler sampler;
	double spikeMs = 33.4;

	// This frame.
	uint64_t frameStage[STAGES] = {};
	uint64_t lastFrameEnd = 0;

	// This second.
	uint64_t secondStart = 0;
	uint64_t showStart = 0;
	std::vector<double> frameMs;
	double stageSum[STAGES] = {};
	double stageMax[STAGES] = {};
	int64_t gauges[GAUGES] = {};
	int spikes = 0;
	std::string lastCue;
	Live live;
};

State& S(){
	static State s;
	return s;
}

double Ms(uint64_t ns){ return (double)ns / 1e6; }

std::string Fmt(double v, int decimals = 2){
	if(v < 0) return "";
	char b[32];
	std::snprintf(b, sizeof(b), "%.*f", decimals, v);
	return b;
}

std::string Int(int64_t v){ return v < 0 ? std::string() : std::to_string(v); }

// Quoted when needed, so a clip name with a comma stays one field.
std::string Field(const std::string& s){
	if(s.find_first_of(",\"\n") == std::string::npos) return s;
	std::string o = "\"";
	for(char c : s){ if(c == '"') o += '"'; o += (c == '\n' ? ' ' : c); }
	return o + "\"";
}

std::string Clock(uint64_t sinceStart){
	const uint64_t ms = sinceStart / 1000000;
	char b[32];
	std::snprintf(b, sizeof(b), "%02d:%02d:%02d.%03d", (int)(ms / 3600000),
		(int)(ms / 60000 % 60), (int)(ms / 1000 % 60), (int)(ms % 1000));
	return b;
}

double Percentile(std::vector<double> v, double p){
	if(v.empty()) return 0;
	std::sort(v.begin(), v.end());
	// Nearest rank.
	size_t k = (size_t)std::ceil(p / 100.0 * (double)v.size());
	if(k < 1) k = 1;
	return v[std::min(k, v.size()) - 1];
}

void Flush(State& s){
	if(!s.csvBuf.empty()){ s.csv << s.csvBuf; s.csv.flush(); s.csvBuf.clear(); }
	if(!s.logBuf.empty()){ s.log << s.logBuf; s.log.flush(); s.logBuf.clear(); }
}

void Line(State& s, uint64_t now, const std::string& text){
	s.logBuf += Clock(now - s.showStart) + "  " + text + "\n";
}

void EndSecond(State& s, uint64_t now){
	const auto& f = s.frameMs;
	const size_t n = f.size();
	Sample smp;
	if(s.sampler) s.sampler(smp);

	double sum = 0, mn = 0, mx = 0;
	int over16 = 0, over33 = 0;
	for(size_t i = 0; i < n; i++){
		sum += f[i];
		mn = i ? std::min(mn, f[i]) : f[i];
		mx = std::max(mx, f[i]);
		if(f[i] > 16.7) over16++;
		if(f[i] > 33.3) over33++;
	}
	const double seconds = (double)(now - s.secondStart) / 1e9;
	const double fps = seconds > 0 ? (double)n / seconds : 0;
	const double avg = n ? sum / (double)n : 0;

	std::string row = Fmt((double)(now - s.showStart) / 1e9, 1) + "," + Fmt(fps, 1) + ","
		+ Fmt(mn) + "," + Fmt(avg) + "," + Fmt(mx) + ","
		+ Fmt(Percentile(f, 95)) + "," + Fmt(Percentile(f, 99)) + ","
		+ std::to_string(over16) + "," + std::to_string(over33) + "," + std::to_string(s.spikes);
	for(int k = 0; k < STAGES; k++)
		row += "," + Fmt(n ? s.stageSum[k] / (double)n : 0, 3) + "," + Fmt(s.stageMax[k], 3);
	for(int k = 0; k < COUNTERS; k++) row += "," + std::to_string(detail::counters[k]);
	for(int k = 0; k < GAUGES; k++) row += "," + std::to_string(s.gauges[k]);
	row += "," + Int(smp.ramBytes / (1024 * 1024)) + "," + Fmt(smp.cpuPercent, 1)
		+ "," + Fmt(smp.decodeCpuMs, 1)
		+ "," + Int(smp.vramUsed < 0 ? -1 : smp.vramUsed / (1024 * 1024))
		+ "," + Int(smp.vramBudget < 0 ? -1 : smp.vramBudget / (1024 * 1024))
		+ "," + Int(smp.preloadBytes < 0 ? -1 : smp.preloadBytes / (1024 * 1024))
		+ "," + Int(smp.preloadBudget < 0 ? -1 : smp.preloadBudget / (1024 * 1024))
		+ "," + Int(smp.cacheBytes < 0 ? -1 : smp.cacheBytes / (1024 * 1024))
		+ "," + Int(smp.textureEstimate < 0 ? -1 : smp.textureEstimate / (1024 * 1024))
		+ "," + Field(smp.clip) + "," + smp.decodeMode
		+ "," + (smp.srcW ? std::to_string(smp.srcW) + "x" + std::to_string(smp.srcH) : "")
		+ "," + (smp.outW ? std::to_string(smp.outW) + "x" + std::to_string(smp.outH) : "")
		+ "," + std::to_string(smp.decodedFrames) + "," + Fmt(smp.decodeMs) + "," + Fmt(smp.transferMs)
		+ "," + Fmt(smp.scaleMs) + "," + std::to_string(smp.watchdogEvents);
	s.csvBuf += row + "\n";

	Live& l = s.live;
	l.valid = n > 0;
	l.fps = fps; l.frameAvgMs = avg; l.frameMaxMs = mx;
	l.over16 = over16; l.over33 = over33; l.spikes = s.spikes;
	for(int k = 0; k < STAGES; k++) l.stageAvgMs[k] = n ? s.stageSum[k] / (double)n : 0;
	l.textRasterised = detail::counters[(int)Counter::TextRasterised];
	l.texturesCreated = detail::counters[(int)Counter::TexturesCreated];

	s.frameMs.clear();
	std::fill(std::begin(s.stageSum), std::end(s.stageSum), 0.0);
	std::fill(std::begin(s.stageMax), std::end(s.stageMax), 0.0);
	std::fill(std::begin(s.gauges), std::end(s.gauges), 0);
	std::fill(std::begin(detail::counters), std::end(detail::counters), 0);
	s.spikes = 0;
	s.secondStart = now;
	Flush(s);
}

} // namespace

const char* StageName(Stage s){
	static const char* n[] = {"input", "update", "slave_clear", "slave_video",
		"slave_images", "particle_update", "particle_draw", "slave_text",
		"slave_countdowns", "slave_composite", "master_draw", "capture_readback",
		"capture_convert", "capture_upload", "present_master", "present_slave",
		"present_capture"};
	static_assert(sizeof(n) / sizeof(n[0]) == STAGES, "a name per stage");
	return n[(int)s];
}

const char* CounterName(Counter c){
	static const char* n[] = {"text_draws", "text_rasterised", "slave_text_rasterised", "text_outline_passes",
		"textures_created", "textures_destroyed", "text_bytes_uploaded", "draw_calls",
		"particle_draws", "video_frames_shown", "video_frames_skipped"};
	static_assert(sizeof(n) / sizeof(n[0]) == COUNTERS, "a name per counter");
	return n[(int)c];
}

const char* GaugeName(Gauge g){
	static const char* n[] = {"particles", "trail_samples", "images", "animated_images",
		"text_lines", "video_ring_frames", "video_ring_size"};
	static_assert(sizeof(n) / sizeof(n[0]) == GAUGES, "a name per gauge");
	return n[(int)g];
}

uint64_t NowNs(){
	return (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(
		std::chrono::steady_clock::now().time_since_epoch()).count();
}

void Add(Stage st, uint64_t ns){
	if(active) S().frameStage[(int)st] += ns;
}

void Set(Gauge g, int64_t value){
	if(!active) return;
	auto& v = S().gauges[(int)g];
	v = std::max(v, value);
}

std::string FolderFor(const std::string& projectPath){
	return projectPath + "/perflog";
}

std::string CsvHeader(){
	std::string h = "time_s,fps,frame_min_ms,frame_avg_ms,frame_max_ms,frame_p95_ms,"
		"frame_p99_ms,frames_over_16_7ms,frames_over_33_3ms,spikes";
	for(int k = 0; k < STAGES; k++){
		h += std::string(",") + StageName((Stage)k) + "_avg_ms";
		h += std::string(",") + StageName((Stage)k) + "_max_ms";
	}
	for(int k = 0; k < COUNTERS; k++) h += std::string(",") + CounterName((Counter)k);
	for(int k = 0; k < GAUGES; k++) h += std::string(",") + GaugeName((Gauge)k) + "_max";
	h += ",ram_mb,cpu_pct,decode_thread_cpu_ms,vram_used_mb,vram_budget_mb,"
		"preload_mb,preload_budget_mb,image_cache_mb,texture_estimate_mb,"
		"video,decode_mode,video_source,video_output,video_frames_decoded,"
		"decode_ms_per_frame,transfer_ms_per_frame,scale_ms_per_frame,watchdog_events";
	return h;
}

bool Start(const Setup& setup, std::string* basePath){
	Stop();
	State& s = S();
	const std::string folder = FolderFor(setup.projectPath);
	std::error_code ec;
	fs::create_directories(Platform::Utf8ToPath(folder), ec);
	if(!fs::is_directory(Platform::Utf8ToPath(folder), ec)) return false;

	int run = 1;
	std::string base;
	for(; run < 10000; run++){
		base = folder + "/" + ShowLog::BaseNameFor(setup.revyName, setup.date, run) + "-perf";
		if(!fs::exists(Platform::Utf8ToPath(base + ".csv"), ec) &&
		   !fs::exists(Platform::Utf8ToPath(base + ".log"), ec)) break;
	}
	s.csv.open(Platform::Utf8ToPath(base + ".csv"), std::ios::out | std::ios::trunc | std::ios::binary);
	s.log.open(Platform::Utf8ToPath(base + ".log"), std::ios::out | std::ios::trunc);
	if(!s.csv.is_open() || !s.log.is_open()){
		s.csv.close();
		s.log.close();
		return false;
	}
	if(basePath) *basePath = base;

	s.sampler = setup.sampler;
	s.spikeMs = setup.refreshHz > 1 ? 2000.0 / setup.refreshHz : 33.4;
	const uint64_t now = NowNs();
	s.showStart = s.secondStart = s.lastFrameEnd = now;
	s.frameMs.clear();
	s.frameMs.reserve(512);
	std::fill(std::begin(s.frameStage), std::end(s.frameStage), 0);
	std::fill(std::begin(s.stageSum), std::end(s.stageSum), 0.0);
	std::fill(std::begin(s.stageMax), std::end(s.stageMax), 0.0);
	std::fill(std::begin(s.gauges), std::end(s.gauges), 0);
	std::fill(std::begin(detail::counters), std::end(detail::counters), 0);
	s.spikes = 0;
	s.lastCue.clear();
	s.live = Live();

	s.csvBuf = CsvHeader() + "\n";
	s.logBuf = "SatyrAV performance log\n";
	for(const auto& h : setup.header) s.logBuf += "  " + h + "\n";
	s.logBuf += "  Spike: a frame over " + Fmt(s.spikeMs, 1) + " ms (two refresh intervals)\n";
	s.logBuf += "  The .csv has one row per second; ms columns are per frame.\n\n";
	Line(s, now, "Show started");
	Flush(s);
	active = true;
	return true;
}

void Stop(){
	State& s = S();
	if(!s.csv.is_open()) return;
	const uint64_t now = NowNs();
	if(!s.frameMs.empty()) EndSecond(s, now);
	Line(s, now, "Show ended");
	Flush(s);
	s.csv.close();
	s.log.close();
	s.sampler = nullptr;
	active = false;
}

bool Running(){ return S().csv.is_open(); }

void FrameDone(uint64_t now){
	if(!active) return;
	State& s = S();
	const double ms = Ms(now - s.lastFrameEnd);
	s.lastFrameEnd = now;
	s.frameMs.push_back(ms);
	for(int k = 0; k < STAGES; k++){
		const double v = Ms(s.frameStage[k]);
		s.stageSum[k] += v;
		s.stageMax[k] = std::max(s.stageMax[k], v);
	}
	if(ms > s.spikeMs){
		s.spikes++;
		// Every stage that took time, biggest first.
		std::vector<std::pair<double, int>> parts;
		double measured = 0;
		for(int k = 0; k < STAGES; k++){
			const double v = Ms(s.frameStage[k]);
			measured += v;
			if(v >= 0.05) parts.push_back({v, k});
		}
		std::sort(parts.rbegin(), parts.rend());
		std::string text = "SPIKE " + Fmt(ms, 1) + " ms:";
		for(const auto& p : parts) text += " " + std::string(StageName((Stage)p.second)) + " " + Fmt(p.first, 1);
		text += " | not measured " + Fmt(std::max(0.0, ms - measured), 1);
		text += " | last cue: " + (s.lastCue.empty() ? std::string("none") : s.lastCue);
		Line(s, now, text);
	}
	std::fill(std::begin(s.frameStage), std::end(s.frameStage), 0);
	if(now - s.secondStart >= 1000000000ull) EndSecond(s, now);
}

void Event(const std::string& text){
	if(!active) return;
	State& s = S();
	Line(s, NowNs(), text);
}

void Cue(const std::string& text){
	if(!active) return;
	S().lastCue = text;
	Event("Cue " + text);
}

const Live& LastSecond(){ return S().live; }

} // namespace Perf
} // namespace SatyrAV
