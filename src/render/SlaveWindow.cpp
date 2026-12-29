#include "render/RectF.hpp"
#include "core/PerfLog.hpp"
#include "render/SlaveWindow.hpp"
#include <SDL3/SDL.h>
#include <cmath>
#include <cstdio>
#include <algorithm>

namespace SatyrAV{

namespace{
	// Resolve a side sentinel to a top-left pixel position just off the
	// targeted rect, so the content is fully hidden before animation.
	// N = above (y < 0), S = below, E = right, W = left.
	// Vertical/horizontal centering is applied on the perpendicular axis.
	void SideToPixel(int side, int contentW, int contentH,
		int targetW, int targetH, int& outX, int& outY){
		int cx = (targetW - contentW) / 2;
		int cy = (targetH - contentH) / 2;
		switch(side){
			case 1: outX = cx;             outY = -contentH;          return; // N
			case 2: outX = cx;             outY = targetH;            return; // S
			case 3: outX = targetW;        outY = cy;                 return; // E
			case 4: outX = -contentW;      outY = cy;                 return; // W
			default: outX = cx;            outY = cy;                 return;
		}
	}
}

// (1.8.3) Resolve the position of an animated entry at `elapsed` seconds
// since it was pushed. One implementation for both move() and pathMove(),
// shared by the text and image draw paths — before 1.8.3 the two-point
// lerp was written out twice, and a path would have had to be too.
//
// Returns false when the entry is not animated, leaving the caller to fall
// through to pos() / centred layout as before.
//
// `contentW/H` size the content, and are only consulted for side sentinels
// (N/S/E/W), which resolve to an off-screen position relative to it.
// (2.1.0) randomX / randomY of an [Animation]: shift the whole path so its
// middle (half the canvas) lands on the chosen canvas pixel. For a W, E
// path that puts the content's centre on that pixel height.
static void ApplyPathCentre(const RenderModifiers& mods, int screenW, int screenH,
	int& x, int& y){
	if(mods.hasPathCentreX) x += (int)(mods.pathCentreXPx - (float)screenW / 2.0f);
	if(mods.hasPathCentreY) y += (int)(mods.pathCentreYPx - (float)screenH / 2.0f);
}

static bool EvalAnimatedPosition(const RenderModifiers& mods, float elapsed,
	int contentW, int contentH, int screenW, int screenH,
	int& outX, int& outY){

	// Resolve one endpoint — percent coordinates, or a side sentinel.
	auto resolve = [&](float px, float py, int side, int& x, int& y){
		if(side != 0){
			SideToPixel(side, contentW, contentH, screenW, screenH, x, y);
		} else{
			x = (int)(px / 100.0f * (float)screenW);
			y = (int)(py / 100.0f * (float)screenH);
		}
	};

	// ── pathMove(): two or more waypoints ──
	if(mods.pathPoints.size() >= 2 && mods.pathDurationSec > 0.0f){
		const int legs = (int)mods.pathPoints.size() - 1;
		const float total = mods.pathDurationSec;
		if(elapsed < 0.0f) elapsed = 0.0f;

		// Fold elapsed time into a position along a single forward pass.
		float t;
		switch(mods.pathRepeat){
			case RenderModifiers::PathRepeat::Loop:
				t = std::fmod(elapsed, total);
				break;
			case RenderModifiers::PathRepeat::PingPong:{
				// One full there-and-back cycle is twice the path time; the
				// second half replays the first in reverse.
				const float cycle = total * 2.0f;
				float u = std::fmod(elapsed, cycle);
				t = (u <= total) ? u : (cycle - u);
				break;
			}
			case RenderModifiers::PathRepeat::Once:
			default:
				t = std::min(elapsed, total);
				break;
		}

		const float legDur = total / (float)legs;
		int leg = (legDur > 0.0f) ? (int)(t / legDur) : 0;
		if(leg >= legs) leg = legs - 1;   // clamps the exact-end case
		if(leg < 0)     leg = 0;
		float local = (legDur > 0.0f) ? (t - (float)leg * legDur) / legDur : 1.0f;
		local = std::clamp(local, 0.0f, 1.0f);

		const auto& a = mods.pathPoints[leg];
		const auto& b = mods.pathPoints[leg + 1];
		int ax, ay, bx, by;
		resolve(a.x, a.y, a.side, ax, ay);
		resolve(b.x, b.y, b.side, bx, by);
		outX = (int)((1.0f - local) * (float)ax + local * (float)bx);
		outY = (int)((1.0f - local) * (float)ay + local * (float)by);
		// (2.1.0) An animation pass's random placement.
		ApplyPathCentre(mods, screenW, screenH, outX, outY);
		return true;
	}

	// ── move(): the original two-point tween ──
	if(mods.hasMove && mods.moveDurationSec > 0.0f){
		float t = std::clamp(elapsed / mods.moveDurationSec, 0.0f, 1.0f);
		int fromX, fromY, toX, toY;
		resolve(mods.moveFromX, mods.moveFromY, mods.moveFromSide, fromX, fromY);
		resolve(mods.moveToX,   mods.moveToY,   mods.moveToSide,   toX,   toY);
		outX = (int)((1.0f - t) * (float)fromX + t * (float)toX);
		outY = (int)((1.0f - t) * (float)fromY + t * (float)toY);
		ApplyPathCentre(mods, screenW, screenH, outX, outY);
		return true;
	}

	return false;
}

void SlaveWindow::Clear(Renderer& r, Colour bg){
	r.ClearSlave(bg);
}

// Resolve a run's effective text colour: the per-run colour (set by
// color(...) on this segment) takes precedence, then the entry-level
// mods.textColour (set by a legacy color(...) wrapping the whole line),
// then the entry's default (the scene's TextColour, white unless set).
// Alpha 0 = "not set".
static Colour ResolveRunColour(const TextRun& run, const RenderModifiers& mods,
	Colour fallback){
	if(run.colour.a > 0) return run.colour;
	if(mods.textColour.a > 0) return mods.textColour;
	return fallback;
}

// (1.6.4) Slave word-wrap. Splits each run into whitespace / non-whitespace
// tokens and greedily fills lines up to `maxWidth`. Wraps only on word
// boundaries — a single word longer than `maxWidth` is placed on its own
// line and is allowed to visually overflow rather than break mid-word
// (per the project's wrapping policy). Returns at least one line so the
// rest of the draw path can iterate uniformly. The returned runs preserve
// per-run style flags so bold/italic/colour follow the wrap boundary.
namespace{
	struct WrapToken{
		TextRun base; // style carrier; .text is unused
		std::string text;
		bool isSpace = false;
		int width = 0;
	};

	std::vector<WrapToken> TokenizeForWrap(
		const std::vector<TextRun>& runs, TextRenderer& text){
		std::vector<WrapToken> toks;
		for(const auto& r : runs){
			const std::string& s = r.text;
			size_t i = 0;
			while(i < s.size()){
				bool sp = (s[i] == ' ' || s[i] == '\t');
				size_t j = i + 1;
				while(j < s.size()){
					bool sp2 = (s[j] == ' ' || s[j] == '\t');
					if(sp2 != sp) break;
					j++;
				}
				WrapToken t;
				t.base = r;
				t.text = s.substr(i, j - i);
				t.isSpace = sp;
				int tw = 0, th = 0;
				text.MeasureSlave(t.text, tw, th, r.bold, r.italic, r.fontPath, r.fontSize);
				t.width = tw;
				toks.push_back(std::move(t));
				i = j;
			}
		}
		return toks;
	}

	// Coalesce a token onto the line's last run when style matches; otherwise
	// open a fresh run. Coalescing keeps the run vector compact, which makes
	// the per-line draw walk cheaper and avoids spurious style boundaries
	// inside a continuous segment.
	static bool RunStyleMatches(const TextRun& a, const TextRun& b){
		return a.bold == b.bold && a.italic == b.italic &&
			a.fontPath == b.fontPath && a.fontSize == b.fontSize &&
			a.colour.r == b.colour.r && a.colour.g == b.colour.g &&
			a.colour.b == b.colour.b && a.colour.a == b.colour.a &&
			a.transparency == b.transparency;
	}

	std::vector<std::vector<TextRun>> WrapEntryLines(
		const std::vector<TextRun>& runs, int maxWidth, TextRenderer& text){
		std::vector<std::vector<TextRun>> lines;
		if(runs.empty() || maxWidth <= 0){
			lines.push_back(runs);
			return lines;
		}
		auto toks = TokenizeForWrap(runs, text);
		std::vector<TextRun> cur;
		int curW = 0;

		auto append = [&](const WrapToken& t){
			if(!cur.empty() && RunStyleMatches(cur.back(), t.base)){
				cur.back().text += t.text;
			} else{
				TextRun r = t.base;
				r.text = t.text;
				cur.push_back(std::move(r));
			}
		};

		for(const auto& t : toks){
			// Drop leading whitespace on an empty line — the gap was the
			// reason we wrapped, so reproducing it on the next line would
			// inset the wrapped text by one space-width.
			if(cur.empty() && t.isSpace) continue;

			if(curW + t.width <= maxWidth){
				append(t);
				curW += t.width;
				continue;
			}

			// Token doesn't fit. Flush the current line if it's not empty.
			if(!cur.empty()){
				lines.push_back(std::move(cur));
				cur.clear();
				curW = 0;
			}

			if(t.isSpace){
				// Whitespace at a break point is consumed.
				continue;
			}

			// Non-space token starting a fresh line. Even if it's wider than
			// maxWidth we place it as-is — wrap policy is word-boundary only,
			// so an overlong single word visually overflows rather than
			// being chopped mid-word.
			append(t);
			curW = t.width;
		}
		if(!cur.empty()) lines.push_back(std::move(cur));
		if(lines.empty()) lines.push_back({});
		return lines;
	}

	// Per-line measurement: width = sum of run widths (each measured with
	// its own style face), height = max run height. Mirrors the inline
	// loop the draw path uses to advance the cursor.
	void MeasureLine(const std::vector<TextRun>& runs, TextRenderer& text,
		int& outW, int& outH, std::vector<int>& runWidthsOut){
		outW = 0; outH = 0;
		runWidthsOut.assign(runs.size(), 0);
		for(size_t k = 0; k < runs.size(); k++){
			int rw = 0, rh = 0;
			text.MeasureSlave(runs[k].text, rw, rh, runs[k].bold, runs[k].italic,
				runs[k].fontPath, runs[k].fontSize);
			runWidthsOut[k] = rw;
			outW += rw;
			if(rh > outH) outH = rh;
		}
	}

	// (2.1.0) A visual line's height and baseline. A line is as tall as its
	// tallest run's line spacing, and every run sits on the line's
	// baseline (the largest ascent). With only the scene's font both
	// equal the scene's, so layout is exactly as before 2.1.0.
	struct LineMetrics{
		int height = 0;
		int ascent = 0;
	};

	LineMetrics MeasureLineMetrics(const std::vector<TextRun>& runs,
		TextRenderer& text){
		LineMetrics m;
		for(const auto& r : runs){
			const int h = text.GetSlaveLineHeightFor(r.bold, r.italic, r.fontPath, r.fontSize);
			const int a = text.GetSlaveAscentFor(r.bold, r.italic, r.fontPath, r.fontSize);
			if(h > m.height) m.height = h;
			if(a > m.ascent) m.ascent = a;
		}
		if(m.height <= 0) m.height = text.GetSlaveLineHeight();
		return m;
	}

	// (1.8.2) ── Typewriter reveal ───────────────────────────────
	// Everything here counts *characters*, never bytes: the 1.8.2 LaTeX
	// symbols put multi-byte UTF-8 into ordinary scene text, and cutting
	// mid-codepoint would draw a replacement box rather than a partial
	// glyph. A UTF-8 continuation byte is 0b10xxxxxx, so a character
	// starts at every byte that is not one.
	static bool IsUtf8Continuation(char c){
		return ((unsigned char)c & 0xC0) == 0x80;
	}

	static int Utf8Length(const std::string& s){
		int n = 0;
		for(char c : s){
			if(!IsUtf8Continuation(c)) n++;
		}
		return n;
	}

	// First `count` characters of `s`. count <= 0 gives "";
	// count >= length gives the whole string.
	static std::string Utf8Prefix(const std::string& s, int count){
		if(count <= 0) return "";
		int n = 0;
		for(size_t i = 0; i < s.size(); i++){
			if(!IsUtf8Continuation(s[i])){
				if(n == count) return s.substr(0, i);
				n++;
			}
		}
		return s;
	}

	// The runs an entry should draw this frame. Anything that is not a
	// live typewriter returns its runs untouched, so the common path
	// costs a single branch.
	static std::vector<TextRun> VisibleRuns(const SlaveTextEntry& entry,
		float nowSec){
		if(entry.typeMsPerChar <= 0 || entry.typeComplete) return entry.runs;

		float elapsedMs = (nowSec - entry.spawnTimeSec) * 1000.0f;
		if(elapsedMs < 0.0f) elapsedMs = 0.0f;
		// Characters revealed across the whole command, rebased onto this
		// entry's slice of it (see SlaveTextEntry::typeCharOffset).
		int revealed = (int)(elapsedMs / (float)entry.typeMsPerChar)
			- entry.typeCharOffset;
		if(revealed <= 0) return {};

		std::vector<TextRun> out;
		int budget = revealed;
		for(const auto& run : entry.runs){
			int len = Utf8Length(run.text);
			if(budget >= len){
				out.push_back(run);
				budget -= len;
				continue;
			}
			if(budget > 0){
				TextRun partial = run;       // keeps colour / bold / italic
				partial.text = Utf8Prefix(run.text, budget);
				out.push_back(std::move(partial));
			}
			break;
		}
		return out;
	}
} // namespace

void SlaveWindow::DrawText(Renderer& r, TextRenderer& text){
	const uint64_t perfStart = Perf::On() ? Perf::NowNs() : 0;
	auto* renderer = r.GetSlave();
	if(!renderer) return;
	// Text lives inside the targeted rect — use target dims for layout.
	int slaveW = r.GetTargetWidth();
	int slaveH = r.GetTargetHeight();
	int slaveLineH = text.GetSlaveLineHeight();

	// (1.6.4) Word-wrap budget: the targeted-display width minus a small
	// horizontal margin on each side so glyphs don't run flush to the
	// edge. 2.5% per side ≈ 5% total. Lines wider than this are split on
	// word boundaries; single words wider than the budget are kept intact
	// and allowed to overflow (no mid-word breaks).
	int wrapMargin = std::max(20, slaveW / 40);
	int wrapWidth = slaveW - 2 * wrapMargin;
	if(wrapWidth < 1) wrapWidth = slaveW; // pathological narrow target

	// ── Pre-pass: wrap every entry into visual lines and measure each. ──
	// `entryLines[i]` is the wrapped run-list per visual line for entry i;
	// `lineWidths[i][k]` and `runWidthsPerLine[i][k]` cache the metrics so
	// the layout and draw passes don't re-measure.
	std::vector<std::vector<std::vector<TextRun>>> entryLines(textEntries.size());
	std::vector<std::vector<int>> lineWidths(textEntries.size());
	std::vector<std::vector<int>> lineHeights(textEntries.size());
	std::vector<std::vector<std::vector<int>>> runWidthsPerLine(textEntries.size());
	// (2.1.0) Height and baseline of each visual line (see LineMetrics).
	std::vector<std::vector<LineMetrics>> lineMetrics(textEntries.size());
	// (1.8.2) Typewriters are resolved to their currently-visible runs here,
	// before wrapping, so a revealing line wraps and re-centres exactly as
	// the finished line will. An entry with nothing revealed yet takes the
	// empty-entry path below, which keeps its slot in the centred stack —
	// so the rest of the screen doesn't jump when the first character
	// appears.
	const float nowSec = SDL_GetTicks() / 1000.0f;
	for(size_t i = 0; i < textEntries.size(); i++){
		auto& entry = textEntries[i];
		std::vector<TextRun> visible = VisibleRuns(entry, nowSec);
		if(visible.empty()){
			entryLines[i].push_back({});
			lineWidths[i].push_back(0);
			lineHeights[i].push_back(slaveLineH);
			runWidthsPerLine[i].push_back({});
			// (2.1.0) Reserve the slot at the height the line will have,
			// so a large `fontSize` typewriter doesn't grow when it starts.
			lineMetrics[i].push_back(MeasureLineMetrics(entry.runs, text));
			continue;
		}
		entryLines[i] = WrapEntryLines(visible, wrapWidth, text);
		for(auto& line : entryLines[i]){
			int lw = 0, lh = 0;
			std::vector<int> rws;
			MeasureLine(line, text, lw, lh, rws);
			lineWidths[i].push_back(lw);
			lineHeights[i].push_back(lh > 0 ? lh : slaveLineH);
			runWidthsPerLine[i].push_back(std::move(rws));
			lineMetrics[i].push_back(MeasureLineMetrics(line, text));
		}
	}

	// Total visual lines occupied by default-positioned, non-animated text.
	// Animated and subtitle entries float independently and don't take
	// slots in the centred stack. With wrap, one entry can contribute
	// several lines here.
	// (2.1.0) Counted in pixels rather than lines, since a line set in a
	// bigger `fontSize` is taller than the rest.
	int defaultLineCount = 0;
	int centredH = 0;
	for(size_t i = 0; i < textEntries.size(); i++){
		auto& entry = textEntries[i];
		if(entry.mods.InCentredStack() && !entry.subtitleAnchor){
			defaultLineCount += (int)entryLines[i].size();
			for(const auto& m : lineMetrics[i]) centredH += m.height;
		}
	}
	// (2.0.2) Fixed text centre: size the block for every line planned up
	// to the next clear, wrapped exactly like the real lines, so the lines
	// already shown sit where they will stay. The real count still wins if
	// it is larger (text the plan could not foresee, e.g. after jumping
	// around in the cue list), which falls back to today's growing block.
	if(fixedTextCentre && defaultLineCount > 0 && !plannedCentred.empty()){
		int plannedH = 0;
		for(const auto& line : plannedCentred){
			for(const auto& wrapped : WrapEntryLines(line, wrapWidth, text)){
				plannedH += MeasureLineMetrics(wrapped.empty() ? line : wrapped, text).height;
			}
		}
		centredH = std::max(centredH, plannedH);
	}
	int totalH = centredH;
	int defaultY = slaveH / 2 - totalH / 2;

	// (1.6.1, 1.6.4) Subtitle bottom-Y assignment, wrap-aware. Each
	// subtitle entry can wrap to multiple visual lines; the stack is
	// flattened so the most-recently-pushed entry's *last* line sits at
	// the anchor and every earlier line (within or before that entry) is
	// one slaveLineH higher. The anchor is taken from the LAST subtitle's
	// `mods.posY` so a project-options change picks up without requiring
	// a clearText.
	std::vector<std::vector<int>> subtitleBottomY(textEntries.size());
	for(size_t i = 0; i < textEntries.size(); i++){
		subtitleBottomY[i].assign(entryLines[i].size(), 0);
	}
	{
		std::vector<size_t> subIdx;
		subIdx.reserve(textEntries.size());
		for(size_t i = 0; i < textEntries.size(); i++){
			if(textEntries[i].subtitleAnchor) subIdx.push_back(i);
		}
		if(!subIdx.empty()){
			const auto& last = textEntries[subIdx.back()];
			float anchorPct = last.mods.HasPosition() ? last.mods.posY : 90.0f;
			int anchorY = (int)(anchorPct / 100.0f * (float)slaveH);
			int rank = 0;
			for(int j = (int)subIdx.size() - 1; j >= 0; j--){
				size_t ei = subIdx[j];
				auto& bv = subtitleBottomY[ei];
				for(int li = (int)bv.size() - 1; li >= 0; li--){
					bv[li] = anchorY - rank * slaveLineH;
					rank++;
				}
			}
		}
	}

	for(size_t entryIdx = 0; entryIdx < textEntries.size(); entryIdx++){
		auto& entry = textEntries[entryIdx];
		if(entry.runs.empty()) continue;

		const auto& lines = entryLines[entryIdx];
		const auto& widths = lineWidths[entryIdx];
		const auto& heights = lineHeights[entryIdx];
		const auto& runWs = runWidthsPerLine[entryIdx];
		const auto& metrics = lineMetrics[entryIdx];
		if(lines.empty()) continue;

		int blockMaxW = 0;
		for(int w : widths) if(w > blockMaxW) blockMaxW = w;
		// (2.1.0) Lines stack by their own heights; offsets[li] is line
		// li's top relative to the block.
		std::vector<int> offsets(lines.size(), 0);
		int blockH = 0;
		for(size_t li = 0; li < lines.size(); li++){
			offsets[li] = blockH;
			blockH += metrics[li].height;
		}

		// ── Compute rotation: static rotate() + accumulated spin(). ──
		float rotation = entry.mods.rotation;
		if(entry.mods.spinDegPerSec != 0.0f){
			entry.currentSpin += entry.mods.spinDegPerSec * lastDt;
			rotation += entry.currentSpin;
		}

		// ── Compute the entry's anchor position. drawX/drawY denote the
		// top-left of the entry's bounding block; per-line draw positions
		// are derived from this anchor below. ──
		int blockX = 0, blockY = 0;
		// "centerEachLine" controls whether each visual line is centred
		// around blockX (block-centre) or left-aligned at blockX.
		bool centerEachLine = false;

		// (1.8.3) One evaluator covers both move() and pathMove().
		if(EvalAnimatedPosition(entry.mods,
				SDL_GetTicks() / 1000.0f - entry.spawnTimeSec,
				blockMaxW, blockH, slaveW, slaveH, blockX, blockY)){
			// blockX / blockY filled by the evaluator.
		} else if(entry.subtitleAnchor){
			// Subtitle: each visual line is centred on the canvas, with
			// per-line bottom-Y already computed above.
			centerEachLine = true;
			blockX = slaveW / 2;
			blockY = 0; // unused — vertical comes from subtitleBottomY
		} else if(entry.mods.HasPosition()){
			blockX = (int)(entry.mods.posX / 100.0f * (float)slaveW);
			blockY = (int)(entry.mods.posY / 100.0f * (float)slaveH);
		} else{
			// Default: centred stack. Each visual line is centred around
			// the canvas centre; vertical advances per line.
			centerEachLine = true;
			blockX = slaveW / 2;
			blockY = defaultY;
			defaultY += blockH;
		}

		for(size_t li = 0; li < lines.size(); li++){
			const auto& lineRuns = lines[li];
			if(lineRuns.empty()) continue;
			int lineW = widths[li];
			int lineH = heights[li];

			int lineX, lineY;
			if(entry.subtitleAnchor){
				// Subtitle lines centre on canvas; vertical from per-line
				// bottom anchor minus this line's height.
				lineX = slaveW / 2 - lineW / 2;
				lineY = subtitleBottomY[entryIdx][li] - lineH;
			} else if(centerEachLine){
				lineX = blockX - lineW / 2;
				lineY = blockY + offsets[li];
			} else{
				lineX = blockX;
				lineY = blockY + offsets[li];
			}

			int cursorX = lineX;
			for(size_t k = 0; k < lineRuns.size(); k++){
				const TextRun& run = lineRuns[k];
				Colour c = ResolveRunColour(run, entry.mods, entry.defaultColour);
				// (2.1.0) Smaller runs drop to the line's baseline. Zero for
				// subtitles and for lines in a single font.
				int runY = lineY;
				if(!entry.subtitleAnchor){
					runY += metrics[li].ascent - text.GetSlaveAscentFor(
						run.bold, run.italic, run.fontPath, run.fontSize);
				}

				if(rotation != 0.0f){
					text.DrawTextSlaveRotated(renderer, run.text, cursorX, runY, c,
						rotation, run.bold, run.italic, run.fontPath, run.fontSize);
				} else{
					text.DrawTextSlave(renderer, run.text, cursorX, runY, c,
						run.bold, run.italic, run.fontPath, run.fontSize);
				}
				cursorX += runWs[li][k];
			}
		}
	}

	const uint64_t perfText = Perf::On() ? Perf::NowNs() : 0;
	if(perfStart) Perf::Add(Perf::Stage::SlaveText, perfText - perfStart);
	Perf::Scope perfCountdowns(Perf::Stage::SlaveCountdowns);

	// (1.7) Countdown pass — drawn last so it sits above any text/images
	// visually. Format `MM:SS` (both sides zero-padded, max 59:59), with
	// an optional language label prefix. Multiple active countdowns stack
	// downward from the top of the canvas.
	if(!countdownEntries.empty()){
		auto* renderer = r.GetSlave();
		if(renderer){
			const int canvasW = r.GetCanvasWidth();
			const int canvasH = r.GetCanvasHeight();
			const int lineH = text.GetSlaveLineHeight();
			// Top of the canvas, with a small margin (≈8 % from the top edge).
			int yCursor = canvasH / 12;
			const int centerX = canvasW / 2;
			const float now = SDL_GetTicks() / 1000.0f;

			for(const auto& e : countdownEntries){
				int remaining = e.durationSec - (int)(now - e.startTimeSec);
				if(remaining < 0) remaining = 0;
				int mins = remaining / 60;
				int secs = remaining % 60;

				std::string body;
				if(e.label == "en")      body = "Countdown: ";
				else if(e.label == "da") body = "Nedtælling: ";
				char digits[32];
				std::snprintf(digits, sizeof(digits), "%02d:%02d", mins, secs);
				body += digits;

				text.DrawTextCenteredSlave(renderer, body, centerX, yCursor,
					e.colour, false, false);
				yCursor += lineH;
			}
		}
	}
}

void SlaveWindow::DrawMedia(Renderer& r, MediaPlayer& media){
	auto* renderer = r.GetSlave();
	if(!renderer) return;
	// Media (video/image) is laid out inside the targeted rect.
	int slaveW = r.GetTargetWidth();
	int slaveH = r.GetTargetHeight();

	// Video takes full screen (behind text). Use HasVideo() (not
	// IsVideoPlaying()) so a paused video keeps presenting its last
	// decoded frame on `K` instead of disappearing.
	if(media.HasVideo()){
		Perf::Scope perf(Perf::Stage::SlaveVideo);
		auto* tex = media.GetVideoTexture();
		if(tex){
			RenderModifiers noMods;
			// (2.0.0) On the zero-copy path the texture is the decoder's padded
			// surface, so crop to the picture. GetVideoWidth/Height are the
			// picture's own size on every path, which keeps the aspect right.
			SDL_FRect crop;
			const bool cropped = media.GetVideoSrcRect(&crop);
			RenderTextureFitted(renderer, tex,
				media.GetVideoWidth(), media.GetVideoHeight(),
				slaveW, slaveH, noMods, 0.0f, nullptr,
				cropped ? &crop : nullptr);
		}
	}

	// All active images, painted front-to-back in list order. (1.6.5)
	// Grouped and ungrouped shows both accumulate rather than replacing.
	// (1.8.3) The list is kept sorted by `layer()` at push time, ties in
	// push order, so iterating it in order is already the correct depth
	// sort — see InsertImageByLayer.
	Perf::Scope perf(Perf::Stage::SlaveImages);
	for(auto& img : imageEntries){
		// Animated GIF: advance the current frame by wall time. The frame
		// delay vector is aligned 1:1 with `frames`, so we roll forward as
		// long as the elapsed delta exceeds the current frame's delay.
		SDL_Texture* drawTex = img.tex;
		if(!img.frames.empty()){
			img.frameElapsedSec += lastDt;
			while(img.frameIdx < (int)img.frameDelaysMs.size()){
				float frameSec = (float)img.frameDelaysMs[img.frameIdx] / 1000.0f;
				if(frameSec <= 0.0f) frameSec = 0.1f; // paranoia
				if(img.frameElapsedSec < frameSec) break;
				img.frameElapsedSec -= frameSec;
				img.frameIdx = (img.frameIdx + 1) % (int)img.frames.size();
			}
			drawTex = img.frames[img.frameIdx];
		}
		if(!drawTex) continue;
		RenderTextureFitted(renderer, drawTex,
			img.w, img.h, slaveW, slaveH, img.mods,
			img.spawnTimeSec, &img.currentSpin);
	}
}

void SlaveWindow::DrawParticles(SDL_Renderer* renderer, float dt){
	for(auto& p : particleEntries){
		{
			Perf::Scope perf(Perf::Stage::ParticleUpdate);
			p.system.Update(dt);
		}
		Perf::Scope perf(Perf::Stage::ParticleDraw);
		p.system.Draw(renderer);
	}
	// (1.4) Garbage-collect smooth-stopping systems that have drained
	// their last live particle. Update() flips them inactive when the
	// last one dies; we drop the entry here to keep the list tidy.
	particleEntries.erase(
		std::remove_if(particleEntries.begin(), particleEntries.end(),
			[](const SlaveParticleEntry& e){ return !e.system.IsActive(); }),
		particleEntries.end());
}

void SlaveWindow::Update(Renderer& r, MediaPlayer& media, float dt){
	lastDt = dt;
	PruneExpired();
	// (2.1.0) A see-through scene leaves the background empty (alpha 0), so
	// whatever is underneath the slave window shows there.
	{
		Perf::Scope perf(Perf::Stage::SlaveClear);
		Clear(r, r.IsSlaveSeeThrough() ? Colour{0, 0, 0, 0} : bgColour);
	}
	{
		Perf::Scope perf(Perf::Stage::SlaveVideo);
		media.UpdateVideoFrame(r.GetSlave());
	}
	DrawMedia(r, media);
	if(r.GetSlave()) DrawParticles(r.GetSlave(), dt);
	// (2.2.0) What is on the slave, for the performance log.
	if(Perf::On()){
		int64_t particles = 0, trail = 0, animated = 0;
		for(const auto& p : particleEntries){
			particles += p.system.ParticleCount();
			trail += p.system.TrailSampleCount();
		}
		for(const auto& img : imageEntries) if(!img.frames.empty()) animated++;
		Perf::Set(Perf::Gauge::ActiveParticles, particles);
		Perf::Set(Perf::Gauge::TrailSamples, trail);
		Perf::Set(Perf::Gauge::Images, (int64_t)imageEntries.size());
		Perf::Set(Perf::Gauge::AnimationImages, animated);
		Perf::Set(Perf::Gauge::TextLines, (int64_t)textEntries.size());
	}
}

// Apply capitalisation (if the flag is set) to a single run's text in place.
static void ApplyCapitalize(std::string& s, bool cap){
	if(!cap) return;
	std::transform(s.begin(), s.end(), s.begin(), ::toupper);
}

void SlaveWindow::PushText(const std::string& line, const RenderModifiers& mods,
	const std::string& groupName){
	// Wrap the single-string call as a single-run entry so it flows through
	// the same code path as the `+` concatenation variant.
	TextRun run;
	run.text = line;
	// Pre-apply the entry's textColour to the run so ResolveRunColour has
	// just one place to look; callers using the legacy single-string API
	// may set colour via mods.textColour.
	if(mods.textColour.a > 0) run.colour = mods.textColour;
	run.transparency = mods.transparency;
	PushTextRuns({run}, mods, groupName);
}

// Split the collective run text on literal `\n` markers, producing one
// run-list per output line. A `\n` can fall inside a run; when that happens
// the run is split and its style is carried to both halves. Empty lines are
// dropped. The common path (no `\n` in any run) gives one line with every
// run intact. *(2.0.2: lifted out of PushTextRuns so the fixed-centre plan
// splits lines exactly as pushing does.)*
static std::vector<std::vector<TextRun>> SplitAtLineBreaks(const std::vector<TextRun>& runs){
	std::vector<std::vector<TextRun>> lines;
	auto emit = [&](std::vector<TextRun> lineRuns){
		if(!lineRuns.empty()) lines.push_back(std::move(lineRuns));
	};

	std::vector<TextRun> current;
	for(const auto& run : runs){
		std::string remaining = run.text;
		size_t pos;
		while((pos = remaining.find("\\n")) != std::string::npos){
			TextRun head = run;
			head.text = remaining.substr(0, pos);
			if(!head.text.empty()) current.push_back(std::move(head));
			emit(std::move(current));
			current.clear();
			remaining = remaining.substr(pos + 2);
		}
		if(!remaining.empty()){
			TextRun tail = run;
			tail.text = std::move(remaining);
			current.push_back(std::move(tail));
		}
	}
	if(!current.empty()) emit(std::move(current));
	return lines;
}

void SlaveWindow::PushTextRuns(const std::vector<TextRun>& runs,
	const RenderModifiers& mods, const std::string& groupName){
	float now = SDL_GetTicks() / 1000.0f;

	// One SlaveTextEntry per output line.
	for(auto& lineRuns : SplitAtLineBreaks(runs)){
		for(auto& r : lineRuns) ApplyCapitalize(r.text, capitalizeText);
		SlaveTextEntry entry;
		entry.runs = std::move(lineRuns);
		entry.mods = mods;
		entry.spawnTimeSec = now;
		entry.groupName = groupName;
		entry.defaultColour = defaultTextColour;
		textEntries.push_back(std::move(entry));
	}
}

void SlaveWindow::SetFixedTextCentre(bool on){
	fixedTextCentre = on;
	if(!on) plannedCentred.clear();
}

bool SlaveWindow::HasCentredText() const{
	for(const auto& e : textEntries){
		if(e.mods.InCentredStack() && !e.subtitleAnchor) return true;
	}
	return false;
}

void SlaveWindow::PlanCentredBlock(const std::vector<std::vector<TextRun>>& cues){
	plannedCentred.clear();
	if(!fixedTextCentre) return;
	for(const auto& runs : cues){
		for(auto& line : SplitAtLineBreaks(runs)){
			for(auto& r : line) ApplyCapitalize(r.text, capitalizeText);
			plannedCentred.push_back(std::move(line));
		}
	}
}

void SlaveWindow::PushTypewriteRuns(const std::vector<TextRun>& runs,
	const RenderModifiers& mods, int msPerChar, const std::string& groupName){
	// Reuse the PushTextRuns plumbing (capitalize, `\n` splitting, spawn
	// time, grouping) and stamp the reveal state onto whatever entries it
	// produced — the same approach PushSubtitleRuns takes.
	size_t before = textEntries.size();
	PushTextRuns(runs, mods, groupName);
	if(msPerChar <= 0) return; // instant: identical to a plain text push

	// Each emitted entry is one output line. Give every line the offset of
	// the characters that precede it, so a multi-line typewrite reveals in
	// reading order rather than all lines at once.
	int offset = 0;
	for(size_t i = before; i < textEntries.size(); i++){
		auto& entry = textEntries[i];
		entry.typeMsPerChar  = msPerChar;
		entry.typeCharOffset = offset;
		for(const auto& r : entry.runs) offset += Utf8Length(r.text);
	}
}

void SlaveWindow::CompleteTypewriters(){
	for(auto& entry : textEntries) entry.typeComplete = true;
}

void SlaveWindow::PushSubtitleRuns(const std::vector<TextRun>& runs,
	const RenderModifiers& mods, const std::string& groupName){
	// Reuses the PushTextRuns plumbing for capitalize/`\n`-splitting/spawn
	// time, then flips `subtitleAnchor` on every emitted entry produced by
	// the call. Marking the entries afterwards is simpler than threading a
	// subtitle flag through emit/PushTextRuns and keeps them in lockstep.
	size_t before = textEntries.size();
	PushTextRuns(runs, mods, groupName);
	for(size_t i = before; i < textEntries.size(); i++){
		textEntries[i].subtitleAnchor = true;
	}
}

void SlaveWindow::AppendToLastText(const std::vector<TextRun>& runs,
	const RenderModifiers& mods, const std::string& groupName){
	// `textCont` semantics: extend the most recently pushed text entry with
	// the given runs so they render on the same line. If there is no prior
	// entry (or if the last one was already flushed by a `clear`), fall
	// back to pushing a fresh entry so the content still shows up.
	if(textEntries.empty()){
		PushTextRuns(runs, mods, groupName);
		return;
	}

	// Honour `\n` inside the appended runs: the part before the first \n
	// joins the last entry; anything after becomes fresh entries.
	std::vector<TextRun> firstLine;
	std::vector<TextRun> overflow;
	bool overflowing = false;
	for(const auto& run : runs){
		if(overflowing){
			overflow.push_back(run);
			continue;
		}
		std::string remaining = run.text;
		size_t pos = remaining.find("\\n");
		if(pos == std::string::npos){
			TextRun copy = run;
			ApplyCapitalize(copy.text, capitalizeText);
			firstLine.push_back(std::move(copy));
		} else{
			TextRun head = run;
			head.text = remaining.substr(0, pos);
			if(!head.text.empty()){
				ApplyCapitalize(head.text, capitalizeText);
				firstLine.push_back(std::move(head));
			}
			TextRun tail = run;
			tail.text = remaining.substr(pos + 2);
			if(!tail.text.empty()) overflow.push_back(std::move(tail));
			overflowing = true;
		}
	}

	SlaveTextEntry& last = textEntries.back();
	for(auto& r : firstLine) last.runs.push_back(std::move(r));

	if(!overflow.empty()) PushTextRuns(overflow, mods, groupName);
}

void SlaveWindow::ClearText(){
	// Drop only ungrouped entries — grouped text survives plain `clear`.
	textEntries.erase(
		std::remove_if(textEntries.begin(), textEntries.end(),
			[](const SlaveTextEntry& e){ return e.groupName.empty(); }),
		textEntries.end());
	// (2.0.2) The planned block ends with the stack it was planned for.
	// Grouped text that survives keeps the plan, as it is part of it.
	if(!HasCentredText()) plannedCentred.clear();
}

void SlaveWindow::ClearTextAll(const std::string& keepPrefix){
	if(keepPrefix.empty()){
		textEntries.clear();
	} else{
		textEntries.erase(
			std::remove_if(textEntries.begin(), textEntries.end(),
				[&](const SlaveTextEntry& e){ return e.groupName.rfind(keepPrefix, 0) != 0; }),
			textEntries.end());
	}
	plannedCentred.clear();
}

void SlaveWindow::ClearGroupsWithPrefix(const std::string& prefix){
	if(prefix.empty()) return;
	auto matches = [&](const std::string& g){ return g.rfind(prefix, 0) == 0; };
	textEntries.erase(
		std::remove_if(textEntries.begin(), textEntries.end(),
			[&](const SlaveTextEntry& e){ return matches(e.groupName); }),
		textEntries.end());
	imageEntries.erase(
		std::remove_if(imageEntries.begin(), imageEntries.end(),
			[&](const SlaveImageEntry& e){ return matches(e.groupName); }),
		imageEntries.end());
	particleEntries.erase(
		std::remove_if(particleEntries.begin(), particleEntries.end(),
			[&](const SlaveParticleEntry& e){ return matches(e.groupName); }),
		particleEntries.end());
}

void SlaveWindow::PruneExpired(){
	const float now = SDL_GetTicks() / 1000.0f;
	auto expired = [&](const RenderModifiers& m, float spawn){
		return m.lifetimeSec > 0.0f && now - spawn > m.lifetimeSec;
	};
	textEntries.erase(
		std::remove_if(textEntries.begin(), textEntries.end(),
			[&](const SlaveTextEntry& e){ return expired(e.mods, e.spawnTimeSec); }),
		textEntries.end());
	imageEntries.erase(
		std::remove_if(imageEntries.begin(), imageEntries.end(),
			[&](const SlaveImageEntry& e){ return expired(e.mods, e.spawnTimeSec); }),
		imageEntries.end());
}

void SlaveWindow::SetBackgroundColour(Colour c){
	bgColour = c;
}

void SlaveWindow::SetCapitalize(bool cap){
	capitalizeText = cap;
}

void SlaveWindow::SetDefaultTextColour(Colour c){
	defaultTextColour = c;
}

void SlaveWindow::ShowImage(SDL_Texture* tex, int w, int h,
	const RenderModifiers& mods, const std::string& groupName,
	const std::string& source){
	// (1.6.5) Ungrouped images now coexist — successive `show` calls stack
	// instead of replacing. `clear` / `clearImages` still drop them all.
	SlaveImageEntry entry;
	entry.tex = tex; // Not owned — comes from cache or MediaPlayer
	entry.w = w;
	entry.h = h;
	entry.mods = mods;
	entry.spawnTimeSec = SDL_GetTicks() / 1000.0f;
	entry.currentSpin = 0.0f;
	entry.groupName = groupName;
	entry.source = source;
	InsertImageByLayer(std::move(entry));
}

void SlaveWindow::ShowAnimation(const std::vector<SDL_Texture*>& frames,
	const std::vector<int>& delaysMs, int w, int h,
	const RenderModifiers& mods, const std::string& groupName,
	const std::string& source){
	// (1.6.5) Same coexist-on-show rule as ShowImage — ungrouped animations
	// stack with whatever images/animations are already on screen.
	SlaveImageEntry entry;
	entry.tex = frames.empty() ? nullptr : frames.front();
	entry.w = w;
	entry.h = h;
	entry.mods = mods;
	entry.spawnTimeSec = SDL_GetTicks() / 1000.0f;
	entry.currentSpin = 0.0f;
	entry.groupName = groupName;
	entry.frames = frames;
	entry.frameDelaysMs = delaysMs;
	entry.frameIdx = 0;
	entry.frameElapsedSec = 0.0f;
	entry.source = source;
	InsertImageByLayer(std::move(entry));
}

// (1.8.3) Insert an image so `imageEntries` stays sorted by `mods.layer`,
// with equal layers keeping push order. The draw loop then remains a plain
// front-to-back iteration and costs nothing per frame.
//
// The invariant this maintains is the important part: with every layer at
// its default 0, `upper_bound` always returns end(), so this degenerates to
// the pre-1.8.3 push_back and existing scenes render pixel-identically.
void SlaveWindow::InsertImageByLayer(SlaveImageEntry&& entry){
	entry.id = nextImageId++;
	const int layer = entry.mods.layer;
	auto pos = std::upper_bound(imageEntries.begin(), imageEntries.end(), layer,
		[](int value, const SlaveImageEntry& e){ return value < e.mods.layer; });
	imageEntries.insert(pos, std::move(entry));
}

void SlaveWindow::ClearImage(){
	imageEntries.erase(
		std::remove_if(imageEntries.begin(), imageEntries.end(),
			[](const SlaveImageEntry& e){ return e.groupName.empty(); }),
		imageEntries.end());
}

void SlaveWindow::ClearImageAll(const std::string& keepPrefix){
	if(keepPrefix.empty()){
		imageEntries.clear();
		return;
	}
	imageEntries.erase(
		std::remove_if(imageEntries.begin(), imageEntries.end(),
			[&](const SlaveImageEntry& e){ return e.groupName.rfind(keepPrefix, 0) != 0; }),
		imageEntries.end());
}

void SlaveWindow::StartParticles(ParticleType type, SDL_Texture* tex,
	int texW, int texH, int screenW, int screenH,
	const RenderModifiers& mods, const std::string& groupName){
	// (1.5) Ungrouped particle systems now coexist — no replace-on-start.
	// `clear` / `stop` still drain all ungrouped systems together.
	SlaveParticleEntry entry;
	entry.groupName = groupName;
	entry.system.Start(type, tex, texW, texH, screenW, screenH, mods);
	particleEntries.push_back(std::move(entry));
}

void SlaveWindow::StartParticlesPool(ParticleType type,
	const std::vector<ParticleTex>& pool,
	int screenW, int screenH, const RenderModifiers& mods,
	const std::string& groupName){
	SlaveParticleEntry entry;
	entry.groupName = groupName;
	entry.system.StartPool(type, pool, screenW, screenH, mods);
	particleEntries.push_back(std::move(entry));
}

void SlaveWindow::StopParticles(){
	// (1.4) Drop only ungrouped *non-smooth-stopping* systems. A
	// `stopParticleCont` issued earlier puts a system in smooth-stop
	// mode, and the user wants its ending to play out even if a later
	// `stop` runs.
	particleEntries.erase(
		std::remove_if(particleEntries.begin(), particleEntries.end(),
			[](const SlaveParticleEntry& e){
				return e.groupName.empty() && !e.system.IsStoppingSmoothly();
			}),
		particleEntries.end());
}

void SlaveWindow::StopParticlesAll(){
	// (1.4) Same protection as StopParticles — keep smoothly-stopping ones.
	particleEntries.erase(
		std::remove_if(particleEntries.begin(), particleEntries.end(),
			[](const SlaveParticleEntry& e){
				return !e.system.IsStoppingSmoothly();
			}),
		particleEntries.end());
}

void SlaveWindow::StopParticlesSmoothly(const std::string& groupName){
	for(auto& e : particleEntries){
		bool matches = groupName.empty()
			? e.groupName.empty()
			: (e.groupName == groupName);
		if(matches) e.system.StopSmoothly();
	}
}

void SlaveWindow::ClearGroup(const std::string& groupName){
	if(groupName.empty()) return;
	auto matches = [&](const std::string& g){ return g == groupName; };
	textEntries.erase(
		std::remove_if(textEntries.begin(), textEntries.end(),
			[&](const SlaveTextEntry& e){ return matches(e.groupName); }),
		textEntries.end());
	if(!HasCentredText()) plannedCentred.clear(); // (2.0.2) see ClearText
	imageEntries.erase(
		std::remove_if(imageEntries.begin(), imageEntries.end(),
			[&](const SlaveImageEntry& e){ return matches(e.groupName); }),
		imageEntries.end());
	// (1.4) Smooth-stopping particle systems survive `clear NAME` so the
	// ending cue plays out — same rule as `stop` above.
	particleEntries.erase(
		std::remove_if(particleEntries.begin(), particleEntries.end(),
			[&](const SlaveParticleEntry& e){
				return matches(e.groupName) && !e.system.IsStoppingSmoothly();
			}),
		particleEntries.end());
}

void SlaveWindow::ClearAll(){
	textEntries.clear();
	plannedCentred.clear();
	imageEntries.clear();
	// (1.4) Same smooth-stop protection. `clearAll` is the closest thing
	// to a hard reset, but the user explicitly asked for endings to
	// survive any later command.
	particleEntries.erase(
		std::remove_if(particleEntries.begin(), particleEntries.end(),
			[](const SlaveParticleEntry& e){
				return !e.system.IsStoppingSmoothly();
			}),
		particleEntries.end());
	// (1.7) `clearAll` is documented as the most aggressive wipe, so it
	// takes the countdowns too. Plain `clear` (no name) handles this in
	// PerformanceScreen by calling ClearCountdowns alongside its other
	// per-layer clears; `clearText` deliberately does NOT.
	countdownEntries.clear();
}

// (1.7) Countdown timers ---------------------------------------------------

void SlaveWindow::StartCountdown(int seconds, const std::string& label){
	SlaveCountdownEntry e;
	e.durationSec  = seconds;
	e.startTimeSec = SDL_GetTicks() / 1000.0f;
	e.label        = label;
	e.colour       = defaultTextColour;
	countdownEntries.push_back(std::move(e));
}

void SlaveWindow::ClearCountdowns(){
	countdownEntries.clear();
}

void SlaveWindow::RenderTextureFitted(SDL_Renderer* r, SDL_Texture* tex,
	int texW, int texH, int screenW, int screenH,
	const RenderModifiers& mods,
	float spawnTimeSec, float* currentSpin,
	const SDL_FRect* srcRect){
	// (2.0.0) `srcRect` selects the part of the texture to draw; null means
	// all of it. Only the zero-copy video texture needs it, because that
	// texture is the decoder's padded surface rather than just the picture.
	if(!tex || texW <= 0 || texH <= 0) return;

	int drawW, drawH, drawX, drawY;

	if(mods.width > 0 && mods.height > 0){
		drawW = mods.width;
		drawH = mods.height;
	} else{
		float scaleW = (float)screenW / (float)texW;
		float scaleH = (float)screenH / (float)texH;
		float scale = (scaleW < scaleH) ? scaleW : scaleH;
		drawW = (int)(texW * scale);
		drawH = (int)(texH * scale);
	}

	// ── Position: animated move()/pathMove() wins over pos(); else centred ──
	// (1.8.3) `spawnTimeSec > 0` still gates animation here: callers that
	// pass 0 (the video layer) have no spawn stamp to measure elapsed time
	// against and must never animate.
	if(spawnTimeSec > 0.0f && EvalAnimatedPosition(mods,
			SDL_GetTicks() / 1000.0f - spawnTimeSec,
			drawW, drawH, screenW, screenH, drawX, drawY)){
		// drawX / drawY filled by the evaluator.
	} else if(mods.HasPosition()){
		drawX = (int)(mods.posX / 100.0f * (float)screenW);
		drawY = (int)(mods.posY / 100.0f * (float)screenH);
	} else{
		drawX = (screenW - drawW) / 2;
		drawY = (screenH - drawH) / 2;
	}

	// ── Rotation: static rotate() + accumulated spin() ──
	float rotation = mods.rotation;
	if(mods.spinDegPerSec != 0.0f && currentSpin){
		*currentSpin += mods.spinDegPerSec * lastDt;
		rotation += *currentSpin;
	}

	// Apply transparency
	uint8_t alpha = (uint8_t)(std::clamp(mods.transparency, 0.0f, 1.0f) * 255.0f);
	SDL_SetTextureAlphaMod(tex, alpha);

	SDL_FRect dst = FRectI(drawX, drawY, drawW, drawH);

	if(rotation != 0.0f){
		Perf::Count(Perf::Counter::DrawCalls);
		SDL_RenderTextureRotated(r, tex, srcRect, &dst,
			(double)rotation, nullptr, SDL_FLIP_NONE);
	} else{
		Perf::Count(Perf::Counter::DrawCalls);
		SDL_RenderTexture(r, tex, srcRect, &dst);
	}

	// Reset alpha
	SDL_SetTextureAlphaMod(tex, 255);
}

} // namespace SatyrAV
