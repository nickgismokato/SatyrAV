#pragma once
#include <string>
#include <vector>
#include <cstdint>
#include <unordered_map>

namespace SatyrAV{

// ── Colours ──────────────────────────────────────────────────
struct Colour{
	uint8_t r, g, b, a;

	static Colour FromHex(uint32_t hex){
		return {
			(uint8_t)((hex >> 16) & 0xFF),
			(uint8_t)((hex >> 8) & 0xFF),
			(uint8_t)(hex & 0xFF),
			255
		};
	}
};

namespace Colours{
	constexpr Colour BACKGROUND   = {0x23, 0x33, 0x48, 0xFF};
	constexpr Colour BLACK        = {0x00, 0x00, 0x00, 0xFF};
	constexpr Colour WHITE        = {0xFF, 0xFF, 0xFF, 0xFF};
	constexpr Colour ORANGE       = {0xFF, 0xA5, 0x00, 0xFF};
	constexpr Colour LIME_GREEN   = {0x32, 0xCD, 0x32, 0xFF};
	constexpr Colour HIGHLIGHT    = {0x2E, 0x42, 0x5C, 0xFF};
	constexpr Colour HEADER_BG    = {0x19, 0x27, 0x38, 0xFF};
}

// (2.2.0) Colours of the operator UI on the master, from Options → Font
// Colour (`[display] font_colour`). Accent is headings, values, the focused
// field and the selected row; Plain is the other rows. Plain is a light grey
// when the accent is white, so the selection still shows. Warnings that are
// orange because they are warnings (the Debug popup's capture and decode
// lines, a failed mark) stay Colours::ORANGE. Never used on the slave.
namespace UiColours{
	Colour Accent();
	Colour Plain();
}

// (2.0.1) The one colour reader, used by every colour option and by the
// `colour(...)` modifier. Before 2.0.1 there were three, which disagreed:
// the background accepted five names and no hex, subtitles three names,
// and `color(...)` thirteen — and `grey` meant two different greys.
//
// Accepts, in any case: red, green, blue, white, black, yellow, orange,
// purple, pink, cyan, lime, grey / gray (#808080); `#RRGGBB`; and the
// short `#RGB` (each digit doubled, so #F80 is #FF8800). Surrounding
// whitespace is ignored. Returns false — leaving `out` untouched — for
// anything else, so each caller keeps its own "unknown colour" rule.
//
// One deliberate exception lives in SchemaParser: `SubtitleColour =
// "grey"` keeps its pre-2.0.1 #AAAAAA so existing shows look the same.
bool ParseColour(const std::string& text, Colour& out);

// ── Revy identifiers ────────────────────────────────────────
enum class RevyType{
	MatRevy,
	BioRevy,
	KemiRevy,
	MBKRevy,
	PsykoRevy,
	FysikRevy,
	GeoRevy,
	DIKURevy,
	SaTyR,
	Other
};

const char* RevyTypeName(RevyType type);

struct Command;
struct Scene;
struct CueNote;

// (1.8.4) The cue note a navigator *row* displays. Usually just the
// command's own `cueName`, but a `run{ … }` collapses a whole body into a
// single Compound row — so a reference written on a command inside that
// body has to surface on the row, or it would silently never appear. Falls
// back to the first sub-command that carries one.
const std::string& RowCueName(const Command& cmd);

// (1.8.4) Look up a note's text by name in a scene, or nullptr when the
// scene doesn't define it.
const CueNote* FindCueNote(const Scene& scene, const std::string& name);

// ── Command types parsed from .ngk ──────────────────────────
enum class CommandType{
	Text,
	TextCont,       // (1.4) — append to the most recently pushed text entry
	// (1.6.1) Style-default variants of Text / TextCont. Parser sets
	// `bold` / `italic` on every produced run; dispatch is identical to
	// the unstyled forms. Inline `bold(...)` / `it(...)` wrappers stack on
	// top, so a run can be bold-italic via either route.
	TextBf,
	TextIt,
	TextBfCont,
	TextItCont,
	// (1.6.1) `textD "primary", "secondary"` — primary renders as a normal
	// centred text entry; secondary renders as a separate bottom-anchored
	// entry with italic-grey defaults from project options. If only one
	// argument is given the parser collapses to plain `Text`. Both pieces
	// support the full `+` concat / `bold(...)` / `it(...)` / `color(...)`
	// machinery; the secondary text lives in `Command::subtitleRuns`.
	TextD,
	Clear,
	ClearText,
	ClearImages,
	ClearAll,
	Play,
	Stop,
	StopParticleCont, // (1.4) — stop a particle system but let live particles finish
	Show,
	Loop,
	Compound,
	Comment,
	// (1.7) Live countdown timer pushed onto the slave. Format MM:SS,
	// minutes + seconds zero-padded, holds at 00:00 until cleared.
	// Optional language label ("en" → "Countdown: ", "da" → "Nedtælling: ").
	// No label argument → only the digits. Removed by `clear` / `clearAll`
	// / `clearCountdown` (NOT `clearText`, so countdowns survive routine
	// text wipes — useful for keeping a timer visible across scene chatter).
	Countdown,
	ClearCountdown,
	// (1.8.2) `typewrite(MS_PER_CHAR, "text")` — a text line revealed one
	// character at a time. Identical to `Text` in every other respect: it
	// carries the same `runs`, honours the same modifiers, stacks in the
	// same layout, and is dropped by the same clears. Only the reveal is
	// different, and that lives entirely in the slave draw path.
	Typewrite
};

// (1.4) Distributions for sampling spawn positions in particle systems.
// p1/p2 are interpreted per-distribution:
//   Uniform   — unused.
//   Normal    — p1 = mean (0-1), p2 = stddev (0-1). Clamped to [0, 1].
//   LogNormal — p1 = mu,         p2 = sigma. Output clamped to [0, 1].
//   Binomial  — p1 = n (int ≥1), p2 = p (0-1). Output = successes / n.
//   Bernoulli — p1 = p (0-1).    Output = 0 or 1.
//   Gamma     — p1 = shape k,    p2 = scale θ. Output clamped to [0, 1].
enum class Distribution{
	Uniform,
	Normal,
	LogNormal,
	Binomial,
	Bernoulli,
	Gamma
};

struct DistSpec{
	Distribution type = Distribution::Uniform;
	float p1 = 0.5f;
	float p2 = 0.1f;
};

// Particle emulation types
enum class ParticleType{
	None,
	Rain,
	Snow,
	Confetti,
	Rise,
	Scatter,
	// (1.4) New motion models
	Brownian,     // random-walk velocity drift, no directional gravity
	Oscillation,  // sinusoidal x-motion, linear y drift
	Orbit,        // circular motion around the screen centre
	Noise,        // velocity driven by a 2D value-noise flow field
	LifeCurve     // linear motion with scale & alpha driven by lifetime curve
};

// ── Targeted display rectangle ───────────────────────────────
// The slave always paints black at the physical display's full
// resolution, then composites slave content into this sub-rect.
// Stored per-project in schema.toml under [Display].
struct TargetedDisplay{
	int   width    = 0;    // pixels; 0 = uninitialised → fill physical display on first load
	int   height   = 0;
	int   centerX  = 0;    // pixels relative to physical display top-left
	int   centerY  = 0;
	float rotation = 0.0f; // degrees, applied around (centerX, centerY)
};

// Render modifiers applied to text/show/play commands
struct RenderModifiers{
	float transparency = 1.0f; // 1.0 = fully opaque, 0.0 = invisible
	float rotation     = 0.0f; // degrees
	float posX         = -1.0f; // grid 0-100, -1 = centered (default)
	float posY         = -1.0f;

	// Colour override for text (alpha 0 = not set, use default)
	Colour textColour  = {0, 0, 0, 0};

	// Size override
	int width  = 0; // 0 = original size
	int height = 0;

	// Random size range
	bool useRandomSize     = false;
	int minWidth  = 0, minHeight = 0;
	int maxWidth  = 0, maxHeight = 0;
	bool keepAspectRatio   = true;

	// Particle
	ParticleType particleType = ParticleType::None;
	float particleIntensity   = 1.0f;

	// (1.4) Trail length — number of past frames kept per particle and
	// rendered behind it with fading alpha. 0 disables the trail.
	int   trailLength         = 0;
	// (1.4.1) Trail style:
	//   Ghost   — distance-gated ring of past frames, exponential alpha decay
	//             and age-shrink scale. Smoother and less smeary than 1.4.0.
	//   Stretch — single elongated quad per particle, rotated along the
	//             motion direction. Looks like real motion blur.
	//   Glow    — Ghost with additive blending. Best for bright sprites.
	enum class TrailMode{ Ghost, Stretch, Glow };
	TrailMode trailMode       = TrailMode::Ghost;

	// (1.4) Boundary collision — when true, particles reflect off the
	// four screen edges with an 0.8 energy-loss coefficient on the
	// reflected velocity component.
	bool  bounceEdges         = false;

	// (1.6.1) Per-segment text style flags set by inline `bold(...)` /
	// `it(...)` wrappers in a `text` argument. ParseTextRuns copies these
	// onto each produced TextRun; the slave renderer picks the matching
	// font face. Ignored by every non-text command type.
	bool bold   = false;
	bool italic = false;

	// (1.4) Per-system tunables resolved at dispatch time from the
	// scene → project → default cascade. Only consulted when
	// `particleType != None`.
	float speedMul            = 1.0f;
	float densityMul          = 1.0f;
	DistSpec xDist;
	// (1.5) Velocity distributions. Shape sampling of vx/vy within each
	// motion model's built-in range — Uniform reproduces the 1.4 behaviour
	// exactly. Formula-driven types (Orbit, Oscillation) ignore these.
	DistSpec vxDist;
	DistSpec vyDist;

	// Random images for particles (multiple textures, one picked per spawn)
	std::vector<std::string> randomImagePaths; // 0-1, maps to spawn rate

	// ── Animation: MOVE ──────────────────────────────────────
	// Content slides linearly from (moveFromX, moveFromY) to (moveToX,
	// moveToY) over moveDurationSec and then holds at the destination.
	// Coordinates are 0–100 percent of the targeted display. If a side
	// sentinel is set (moveFromSide / moveToSide != 0, values 1=N, 2=S,
	// 3=E, 4=W), the X/Y fields for that endpoint are ignored and the
	// endpoint is resolved to an off-screen position relative to the
	// content's own size at draw time.
	bool  hasMove         = false;
	float moveFromX       = 0.0f;
	float moveFromY       = 0.0f;
	float moveToX         = 0.0f;
	float moveToY         = 0.0f;
	float moveDurationSec = 0.0f;
	int   moveFromSide    = 0; // 0 = use X/Y; 1=N, 2=S, 3=E, 4=W
	int   moveToSide      = 0;

	// ── Animation: PATHMOVE ──────────────────────────────────
	// (1.8.3) `pathMove(P1, P2, …, PN, DURATION_MS [, MODE], content)` —
	// movement through two or more waypoints. Each waypoint is either a
	// percent coordinate or a side sentinel, exactly like move()'s two
	// endpoints, so the same authoring vocabulary carries over.
	//
	// `pathDurationSec` is the time for the **whole** path, split evenly
	// across the N-1 legs. A short leg therefore travels more slowly than
	// a long one — predictable to author, at the cost of non-constant
	// speed on an uneven path.
	//
	// Parsing a path also sets `hasMove`, so every existing "is this entry
	// animated?" check keeps working untouched. The draw path consults
	// `pathPoints` first and falls back to the two-point move() fields
	// when it is empty, which is what keeps plain move() byte-identical.
	struct PathPoint{
		float x    = 0.0f;
		float y    = 0.0f;
		int   side = 0; // 0 = use x/y; 1=N, 2=S, 3=E, 4=W
	};
	// Once     — traverse once, then hold at the final waypoint (the same
	//            end-state as move()).
	// Loop     — on reaching the end, restart from the first waypoint.
	// PingPong — on reaching the end, travel back along the path in
	//            reverse, then forward again.
	enum class PathRepeat{ Once, Loop, PingPong };
	std::vector<PathPoint> pathPoints;
	float      pathDurationSec = 0.0f;
	PathRepeat pathRepeat      = PathRepeat::Once;

	// (2.1.0) Set on the passes of an [Animation] (never by the scene
	// grammar). pathCentreX/YPx move the whole move()/pathMove() path so
	// that its middle (50 %) lies at that canvas pixel — how randomX /
	// randomY place each pass; only used when the matching flag is set.
	// lifetimeSec > 0 removes the entry that long after it appeared, so
	// finished passes don't pile up off-screen.
	bool  hasPathCentreX = false;
	bool  hasPathCentreY = false;
	float pathCentreXPx  = 0.0f;
	float pathCentreYPx  = 0.0f;
	float lifetimeSec    = 0.0f;

	// ── Layering ─────────────────────────────────────────────
	// (1.8.3) Draw-order control for images: higher values draw in front.
	// The default of 0 with ties broken by push order reproduces the
	// pre-1.8.3 behaviour exactly — the most recent `show` sits on top.
	// Negative values are legal and push an image behind the unlayered
	// ones. Ignored by text and particles; see `layer()` in docs/dev/commands.md.
	int layer = 0;

	// ── Animation: SPIN ──────────────────────────────────────
	// Continuous rotation at spinDegPerSec degrees per second (negative
	// = counter-clockwise). Added on top of the static `rotate(...)` so
	// they compose (static = initial offset, spin = dt-driven delta).
	float spinDegPerSec   = 0.0f;

	bool HasPosition() const{ return posX >= 0.0f && posY >= 0.0f; }
	// (2.0.2) Text with neither a fixed position nor a move/pathMove takes a
	// slot in the slave's centred stack. One definition for the slave's
	// layout and the fixed-centre planner (core/TextPlan).
	bool InCentredStack() const{ return !HasPosition() && !hasMove; }
};

// A styled segment on a text line. Multiple runs come from the `+`
// concatenation operator (e.g. `text color(RED,"A ") + "B"`). Per-run
// fields override entry-level defaults; the rest of `RenderModifiers`
// stays at the line level because position/move/spin/rotation must act
// on the whole line, not each segment. Alpha 0 on `colour` = "not set".
struct TextRun{
	std::string text;
	Colour colour = {0, 0, 0, 0};
	float transparency = 1.0f;
	// (1.6.1) Per-segment style. Set by line-level keywords (`textbf` /
	// `textit` mark every produced run) or by inline wrappers (`bold(...)`
	// / `it(...)`) inside a `text "..." + ... ` concatenation. The slave
	// renderer picks the matching font face — regular / italic / bold /
	// bold-italic — falling back to regular if the project hasn't
	// configured the corresponding font path.
	bool bold = false;
	bool italic = false;
	// (2.1.0) Font and size from the scene's `use` / `fontSize` lines above
	// this run (see SceneParser's stamping pass). Empty / 0 = the scene's
	// font and size from the options cascade, which is what every run had
	// before 2.1.0. `fontPath` is as written in the scene; PerformanceScreen
	// resolves it to a file when the text is shown.
	std::string fontPath;
	int fontSize = 0;
};

// (2.1.0) `use FONT` / `use default` and `fontSize N` / `fontSize default`.
// Parsed as Comment rows, so the navigator shows them and never stops on
// them; their effect is stamped onto the text runs below them at parse time.
enum class FontDirective{ None, UseFont, FontSize };

struct Command{
	CommandType type;
	std::string argument;
	std::string comment;
	int lineNumber = 0;

	// Render modifiers
	RenderModifiers mods;

	// (1.4) Multi-run text for the `+` concatenation operator and for
	// `textCont`. When non-empty, overrides `argument` as the source of
	// text. Always populated for Text and TextCont commands (single run
	// when no `+` was used). Empty for every other command type.
	std::vector<TextRun> runs;

	// (1.6.1) Subtitle/translation runs for `textD`. Empty for every
	// other command type. Same per-run modifier surface as `runs` — the
	// dispatcher pushes them as a separate bottom-anchored entry with
	// project-configured italic/colour/transparency defaults applied
	// before any per-run override.
	std::vector<TextRun> subtitleRuns;

	// For loop commands
	int loopCount     = 0;
	int clearEveryN   = 0;
	std::vector<Command> loopBody;

	// For compound commands (joined with &)
	std::vector<Command> subCommands;

	// Group tag: when a command is authored inside `group NAME{ … }`, every
	// resulting command (and every sub-command of a Compound) is tagged with
	// the group name so the slave can later clear that group selectively.
	std::string groupName;

	// (1.8.4) Name of the `[Cue]` note this row references, written as a
	// trailing `\Name` on the command line. Empty when the row has no note.
	// The reference is stripped from the line before the command itself is
	// parsed, and it attaches to the whole navigator row — so on a compound
	// (`clear & play x.mp3 \Cue1`) it lands on the Compound, not on one of
	// its sub-commands, because the row is what the notes column draws
	// beside.
	std::string cueName;

	// (1.6.3) Set to the offending keyword when the parser fell through to
	// `Text` because it didn't recognise the leading bareword. Empty when
	// the command was either real text (started with a quote / `+`) or a
	// recognised keyword. The project scanner walks scenes and lifts
	// this into the warnings list so authors can spot typos.
	std::string unknownKeyword;

	// (2.1.0) Set on the Comment rows made from `use` / `fontSize`.
	// directiveFont: the font as written, "" = `use default`.
	// directiveSize: points, 0 = `fontSize default`.
	FontDirective directive = FontDirective::None;
	std::string directiveFont;
	int directiveSize = 0;

	// (2.1.0) A problem with an otherwise recognised command (e.g.
	// `fontSize big`). Lifted into Scene::warnings like unknownKeyword.
	std::string parseWarning;

	// (2.1.0) Set on `show NAME`, `stop NAME` and `clear NAME` when NAME is
	// an animation from the scene's [Animation] section. Empty otherwise.
	std::string animationName;

	// (1.6.6) Fade-in / fade-out for `play <video> <fadeInMs>, <fadeOutMs>`.
	// 0 (the default) on either side disables that side of the fade —
	// `play video.mp4` is equivalent to `play video.mp4 0, 0`. Used only by
	// `play` on video files; ignored for audio and every other command.
	// The fade is implemented in the renderer as a per-frame brightness
	// multiplier applied to the video texture, so 0% brightness is solid
	// black and 100% is the decoded frame untouched.
	int fadeInMs  = 0;
	int fadeOutMs = 0;

	// (1.8.2) Milliseconds per revealed character for `typewrite`. 0 means
	// "reveal instantly", which makes the command behave exactly like
	// `text`. Clamped to 0–5000 by the parser. Used only by
	// CommandType::Typewrite.
	int typeMsPerChar = 0;

	// (1.7) Countdown duration in whole seconds. Capped to MM:SS range
	// (0–3599 = 59:59). Used only by CommandType::Countdown.
	int countdownSeconds = 0;
	// (1.7) Countdown language tag. Empty = no label (only digits shown).
	// "en" → "Countdown: ", "da" → "Nedtælling: ". Unknown tags log a
	// parser warning and fall back to no label.
	std::string countdownLabel;
};

// (1.4) Per-particle-type tunables. Storage lives on Scene and RevySchema;
// dispatch resolves the effective tuning via scene → project → defaults.
struct ParticleTuning{
	float speed   = 1.0f;
	float density = 1.0f;
	DistSpec xDist;
	// (1.5) Velocity distributions — see RenderModifiers::vxDist/vyDist.
	DistSpec vxDist;
	DistSpec vyDist;
	bool haveSpeed   = false;
	bool haveDensity = false;
	bool haveXDist   = false;
	bool haveVxDist  = false;
	bool haveVyDist  = false;
};

// (1.8.4) One entry of a scene's `[Cue]` section:
//
//     [Cue]
//     Cue1 Play audio when the Actor leaves the scene
//
// The first whitespace-delimited token is the name; everything after it is
// the note. A command references it with a trailing `\Cue1`, and the master
// window's Cue Notes column draws the note beside that command's row.
struct CueNote{
	std::string name;
	std::string text;
	int lineNumber = 0;
};

// (2.0.2) A scene's `[Backstage]` block: what the backstage screen shows
// about it. Sent to the backstage ticker when the show moves between
// scenes; see core/Backstage.hpp. A scene without the block is left out of
// the backstage lineup.
struct BackstageInfo{
	bool present = false;          // the scene has a [Backstage] section
	std::string name;              // Name; defaults to the scene's name
	int expectedSeconds = -1;      // ExpectedTime; -1 = not given
	std::vector<std::string> actors;
	std::vector<std::string> ninjas;
};

// (2.1.0) One block from a scene's [Animation] section. `command` is the
// `show` / `text` with a pathMove() that one pass runs; the rest says how
// often and for how long passes are started. See PerformanceScreen.
struct AnimationDef{
	std::string name;
	int lineNumber = 0;
	Command command;
	int   repeat   = -1;    // passes to run; -1 = until stopped
	float forSec   = 0.0f;  // no new passes after this long; 0 = no limit
	float everySec = 0.0f;  // between pass starts; 0 = the pass duration
	bool  hasRandomX = false, hasRandomY = false;
	float randomXMin = 0.0f, randomXMax = 0.0f; // slave canvas pixels
	float randomYMin = 0.0f, randomYMax = 0.0f;
};

struct Scene{
	std::string name;
	std::string fileName;
	// (2.0.1) Alpha 0 = not set: the project's BackgroundColour applies
	// (black unless the project says otherwise). Before 2.0.1 a scene
	// without one was always black, whatever the project said.
	Colour backgroundColor = {0, 0, 0, 0};
	std::vector<std::string> preloadPaths;
	std::vector<Command> commands;
	// (2.0.1) The file's lines as they were when parsed, so the `O`
	// mark-line log can quote a cue's code even if the file has since
	// been edited. Indexed by Command::lineNumber - 1.
	std::vector<std::string> sourceLines;

	// Per-scene options (0 / empty = use project/global fallback)
	int fontSize = 0;
	std::string fontPath;
	// (1.6.1) Per-style font faces. Empty = inherit from project/global, or
	// fall back to regular at draw time if no variant is configured.
	std::string fontPathItalic;
	std::string fontPathBold;
	std::string fontPathBoldItalic;
	// (2.0.1) Default colour for this scene's slave text, from [Options]
	// TextColour. Alpha 0 = not set: use the project's TextColour, then white.
	Colour textColour = {0, 0, 0, 0};
	bool capitalize = false;
	// (2.0.0) Opt-in: make `play FILE FADE_IN, FADE_OUT` fade the clip's
	// audio alongside its picture. Off by default so existing scenes sound
	// exactly as they always have. Scene `[Options] audioFade = true`.
	bool audioFade = false;
	// (2.0.2) `[Options] FixedTextCentre`: -1 = not set (use the project's),
	// 0 = off, 1 = on. Unlike Capitalize a scene can switch it either way,
	// since new projects turn it on project-wide.
	int fixedTextCentre = -1;
	// (2.1.0) `[Options] TextOutline`: -1 = not set (use the project's),
	// otherwise the outline thickness in points for this scene (0 = off).
	int textOutline = -1;
	// (2.1.0) `[Options] DisableTextOutline`: -1 = not set, 0 = false,
	// 1 = true. True switches the outline off for this scene whatever the
	// thickness; an explicit false lets the scene keep an outline even when
	// the project disables it.
	int disableTextOutline = -1;
	// (2.1.0) `[Options] TransparentBackground`: -1 = not set (use the
	// project's), 0 = off, 1 = on. On: the background and every clear
	// pixel of the slave show whatever is underneath the slave window.
	int transparentBackground = -1;

	// (1.4) Per-type particle tunables. Missing entries fall back to
	// project-level tunings, then to built-in defaults.
	std::unordered_map<int, ParticleTuning> particleTunings;

	// (1.8.4) Notes from the `[Cue]` section, in file order. Kept as a
	// vector rather than a map so the "defined but never referenced"
	// warning reports in a deterministic order.
	std::vector<CueNote> cueNotes;

	// (2.1.0) The [Animation] section, in file order.
	std::vector<AnimationDef> animations;
	const AnimationDef* FindAnimation(const std::string& animName) const{
		for(const auto& a : animations) if(a.name == animName) return &a;
		return nullptr;
	}

	// (2.0.2) The `[Backstage]` block, if the scene has one.
	BackstageInfo backstage;

	// (1.6.3) Parser warnings raised while reading this scene's `.ngk`.
	// Populated for unknown keywords and other recoverable issues so the
	// project scanner can surface them. Empty on a clean parse.
	struct Warning{
		int lineNumber = 0;
		std::string message;
	};
	std::vector<Warning> warnings;
};

struct Akt{
	int number;
	std::vector<std::string> sceneNames;
	std::vector<Scene> scenes;
};

struct RevySchema{
	std::string revyName;
	// (1.6.2) Creator name from `[RevyData].Creator`. Empty for projects
	// authored before 1.6.2 — the LoadProject screen renders blank in
	// that case rather than fabricating a value.
	std::string creatorName;
	int year = 0;
	int fontSize = 25;
	int aktCount = 0;
	std::vector<Akt> akts;

	// Project-level options
	std::string fontPath;
	// (1.6.1) Project-level italic/bold font faces. Empty = use the
	// global Config-level path, falling back to regular at draw time.
	std::string fontPathItalic;
	std::string fontPathBold;
	std::string fontPathBoldItalic;
	// (2.0.1) Project default slave text colour, [Options] TextColour.
	// Alpha 0 = not set (white).
	Colour textColour = {0, 0, 0, 0};
	Colour backgroundColor = Colours::BLACK;
	int textOutline = 4;     // outline thickness in points, 0 = disabled
	// (2.1.0) `DisableTextOutline = true` switches the outline off project-
	// wide while keeping the thickness for scenes that turn it back on.
	bool disableTextOutline = false;
	// (2.1.0) Project default for TransparentBackground; off when missing.
	bool transparentBackground = false;
	bool capitalize = false;
	// (2.0.0) Project-level default for audio fading; see Scene::audioFade.
	bool audioFade = false;
	// (2.0.2) Centre the slave's text stack on every line it will hold
	// before the next clear, instead of on the lines shown so far. Off when
	// the key is missing, so existing projects look as before; new projects
	// are generated with it on. See core/TextPlan.hpp.
	bool fixedTextCentre = false;

	// (1.6.1) Project-level defaults for `textD` subtitle rendering.
	// These can be tuned live via the project's `schema.toml` `[Options]`
	// table while we figure out the right look. The colour defaults to
	// a light grey; the position is a percent from the top of the canvas.
	bool   subtitleItalic       = true;
	Colour subtitleColour       = {0xAA, 0xAA, 0xAA, 0xFF};
	float  subtitleTransparency = 1.0f;     // 1.0 = fully opaque
	float  subtitlePosY         = 90.0f;    // percent of canvas height

	// Per-project targeted display rect (width==0 means "not yet set —
	// initialise to fill the physical display on first load").
	TargetedDisplay targetedDisplay;

	// (1.4) Project-level particle tunables, keyed by ParticleType cast
	// to int. Per-scene `[Options]` can override any of the fields.
	std::unordered_map<int, ParticleTuning> particleTunings;

	// (1.6.3) Function-key audio hotkeys. Key = 1..12 (the F-number),
	// value = audio file path (resolved against the project's `sound/`
	// folder at dispatch time). Empty / missing entry = the F-key does
	// nothing in this project. Read from the schema's `[Hotkeys]` table.
	std::unordered_map<int, std::string> functionKeyAudio;

	// (2.0.2) `[Backstage] Url` — where the backstage lineup is POSTed when
	// the show changes scene — and `Enabled`, which switches it off without
	// losing the Url. Posting needs both; a missing Enabled counts as on.
	std::string backstageUrl;
	bool backstageEnabled = true;
};

struct ProjectData{
	RevyType revyType     = RevyType::Other;
	// Display name used for the folder suffix and the schema's Revy field.
	// For standard revy types this is usually "<RevyTypeName>" or
	// "<RevyTypeName>Jubi" (e.g. "MatRevy", "MatRevyJubi"). For Other it
	// is the user-supplied custom name, optionally with "Jubi" appended.
	std::string revyName;
	int year              = 2026;
	std::string creatorName;
	std::string projectPath;
	RevySchema schema;
};

// ── Constants ────────────────────────────────────────────────
constexpr int MAX_CREATOR_NAME_LENGTH = 48;
constexpr int MIN_PROJECT_YEAR        = 1936;
constexpr int SCENE_NAME_DISPLAY_MAX  = 40;
constexpr int SCENE_NAME_TRUNCATE_AT  = 37;
constexpr int SPLASH_DURATION_MS      = 3000;
constexpr int JUMP_STEP               = 5;

} // namespace SatyrAV
