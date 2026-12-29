#pragma once
#include <cstdint>
#include <ctime>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

namespace SatyrAV{

// (2.2.0) The performance log: what each frame costs, and where it goes.
//
// Off by default ([perflog] enabled). Measuring points are spread through
// the frame loop; when the log is off, each one is a single `if`.
//
// While a show runs it writes, into <project>/perflog/:
//   <Name>-YYYY-MM-DD-N-perf.csv  one row per second
//   <Name>-YYYY-MM-DD-N-perf.log  the machine, then events and spikes
// Both are buffered and written once a second, so the log itself causes no
// stutter and a crash loses at most a second.
//
// Main thread only. The decode threads keep their own counters (see
// MediaPlayer) and the sampler reads them once a second.
namespace Perf{

// Where a frame's time goes. Every stage is measured on its own (they do
// not nest), so the stages of a frame add up to at most the frame.
enum class Stage{
	Input,            // events, keys, the cue a key fires
	Update,           // cue engine, media, animations, show log
	SlaveClear,
	SlaveVideo,       // the next frame onto its texture, and drawn
	SlaveImages,      // pictures and animation frames
	ParticleUpdate,
	ParticleDraw,
	SlaveText,
	SlaveCountdowns,
	SlaveComposite,   // the canvas into the targeted-display rect
	MasterDraw,       // the operator window and its popups
	CaptureReadback,  // slave canvas from the GPU
	CaptureConvert,
	CaptureUpload,    // into the capture window's texture
	PresentMaster,    // per window, to see vsync waits stack up
	PresentSlave,
	PresentCapture,
	Count
};

// Things that happen, summed per second.
enum class Counter{
	TextDraws,         // calls to draw a piece of text
	TextRasterised,    // TTF_RenderText_Blended, master and slave
	SlaveTextRasterised, // of those, on the slave
	TextOutlinePasses, // of those, outlines
	TexturesCreated,
	TexturesDestroyed,
	BytesUploaded,     // text surfaces to the GPU
	DrawCalls,         // SatyrAV's own SDL_Render* calls
	ParticleDraws,
	VideoFramesShown,
	VideoFramesSkipped,
	Count
};

// Levels, the highest of each second.
enum class Gauge{
	ActiveParticles,
	TrailSamples,
	Images,
	AnimationImages,   // images with more than one frame (GIFs)
	TextLines,
	RingFrames,        // decoded video frames waiting
	RingSize,
	Count
};

const char* StageName(Stage s);
const char* CounterName(Counter c);
const char* GaugeName(Gauge g);

extern bool active;
inline bool On(){ return active; }

uint64_t NowNs();

void Add(Stage s, uint64_t ns);
inline void Count(Counter c, int64_t n = 1);
void Set(Gauge g, int64_t value);

// Times the rest of the scope.
class Scope{
public:
	explicit Scope(Stage s) : stage(s), start(active ? NowNs() : 0){}
	~Scope(){ if(start) Add(stage, NowNs() - start); }
	Scope(const Scope&) = delete;
	Scope& operator=(const Scope&) = delete;
private:
	Stage stage;
	uint64_t start;
};

// What is sampled once a second, outside the frame loop's own timers. -1
// (or "") where a platform can't tell.
struct Sample{
	int64_t ramBytes = -1;          // process working set
	double cpuPercent = -1;         // of the whole machine
	double decodeCpuMs = -1;        // the playing clip's decode thread, this second
	int64_t vramUsed = -1, vramBudget = -1;
	int64_t preloadBytes = -1, preloadBudget = -1;
	int64_t cacheBytes = -1;        // MediaCache
	int64_t textureEstimate = -1;   // our own estimate of texture memory
	std::string clip;               // file name of the playing video
	std::string decodeMode;         // zero-copy / read-back / software
	int srcW = 0, srcH = 0, outW = 0, outH = 0;
	double decodeMs = -1, transferMs = -1, scaleMs = -1; // per decoded frame
	int64_t decodedFrames = 0;
	int64_t watchdogEvents = 0;
};
using Sampler = std::function<void(Sample&)>;

// Options for the next show. `refreshHz` sets the spike threshold: a frame
// longer than two refresh intervals.
struct Setup{
	std::string projectPath;
	std::string revyName;
	std::tm date{};
	double refreshHz = 60.0;
	std::vector<std::string> header; // lines describing the machine
	Sampler sampler;
};

// Opens the two files and switches measuring on. False (and measuring
// stays off) when the folder or files can't be made. `base` gets the path
// without "-perf.csv".
bool Start(const Setup& setup, std::string* base = nullptr);
// Writes what is left and switches measuring off.
void Stop();
bool Running();

// The end of a frame, after the last present. `now` is NowNs(), passed in
// so tests can drive time.
void FrameDone(uint64_t now);

// Something happened ("cue 4: show a.png"). The last cue is named on
// every spike line.
void Event(const std::string& text);
void Cue(const std::string& text);

// The last second's numbers, for the debug popup.
struct Live{
	bool valid = false;
	double fps = 0, frameAvgMs = 0, frameMaxMs = 0;
	int over16 = 0, over33 = 0, spikes = 0;
	double stageAvgMs[(int)Stage::Count] = {};
	int64_t textRasterised = 0, texturesCreated = 0;
};
const Live& LastSecond();

// ── Inline counter ─────────────────────────────────────────
namespace detail{ extern int64_t counters[(int)Counter::Count]; }
inline void Count(Counter c, int64_t n){ if(active) detail::counters[(int)c] += n; }

// For tests: the folder and the CSV header line.
std::string FolderFor(const std::string& projectPath);
std::string CsvHeader();

} // namespace Perf

} // namespace SatyrAV
