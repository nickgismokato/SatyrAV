#include "render/RectF.hpp"
#include "core/PerfLog.hpp"
#include "core/Logger.hpp"
#include "render/TextRenderer.hpp"
#include <cstdio>

namespace SatyrAV{

// (1.6.1) Style-slot encoding. Index 0 is regular and is always loaded; the
// others may be nullptr (in which case PickSlaveFont falls back to regular).
//   0 = regular        (bold=false, italic=false)
//   1 = italic         (bold=false, italic=true)
//   2 = bold           (bold=true,  italic=false)
//   3 = bold-italic    (bold=true,  italic=true)
static int StyleIndex(bool bold, bool italic){
	return (bold ? 2 : 0) | (italic ? 1 : 0);
}

bool TextRenderer::Init(const std::string& fontPath, int fontSize,
	const std::string& fontPathItalic,
	const std::string& fontPathBold,
	const std::string& fontPathBoldItalic){
	// (2.0.0) SDL3_ttf returns true on success, like the rest of SDL3.
	if(!TTF_Init()){
		Logger::Instance().Errorf("TTF_Init failed: %s", SDL_GetError());
		return false;
	}

	// Master-side faces — single fixed size, opened once.
	fontPaths[0] = fontPath;
	fontPaths[1] = fontPathItalic;
	fontPaths[2] = fontPathBold;
	fontPaths[3] = fontPathBoldItalic;

	fonts[0] = TTF_OpenFont(fontPath.c_str(), fontSize);
	if(!fonts[0]){
		Logger::Instance().Errorf("Failed to load font '%s': %s",
			fontPath.c_str(), SDL_GetError());
		return false;
	}
	lineHeight = TTF_GetFontLineSkip(fonts[0]);

	for(int i = 1; i < 4; i++){
		if(!fontPaths[i].empty()){
			fonts[i] = TTF_OpenFont(fontPaths[i].c_str(), fontSize);
			if(!fonts[i]){
				Logger::Instance().Warnf("optional font slot %d ('%s') failed: %s — falling back to regular.",
					i, fontPaths[i].c_str(), SDL_GetError());
			}
		}
	}

	// Slave faces start with the same path set as master. Project override
	// happens later via SetSlaveFontPaths.
	slaveFontSize = fontSize;
	for(int i = 0; i < 4; i++) slaveFontPaths[i] = fontPaths[i];
	OpenSlaveFonts();

	return true;
}

void TextRenderer::Shutdown(){
	CloseSlaveFonts();
	CloseExtraFonts();
	for(int i = 0; i < 4; i++){
		if(fonts[i]){ TTF_CloseFont(fonts[i]); fonts[i] = nullptr; }
	}
	TTF_Quit();
}

void TextRenderer::OpenSlaveFonts(){
	CloseSlaveFonts();
	// (2.1.0) Faces at other sizes are derived from the scene's paths and
	// size, so they go whenever those change.
	CloseExtraFonts();
	for(int i = 0; i < 4; i++){
		if(slaveFontPaths[i].empty()) continue;
		slaveFonts[i] = TTF_OpenFont(slaveFontPaths[i].c_str(), slaveFontSize);
		if(!slaveFonts[i]){
			// (2.0.2) The regular slot is logged too: a scene font that
			// cannot be opened (a typo in `Font = ...`) used to fall back to
			// the master face without a word.
			Logger::Instance().Warnf("slave font slot %d ('%s') failed at size %d: %s",
				i, slaveFontPaths[i].c_str(), slaveFontSize, SDL_GetError());
		}
	}
	if(slaveFonts[0]){
		slaveLineHeight = TTF_GetFontLineSkip(slaveFonts[0]);
	}
}

void TextRenderer::CloseSlaveFonts(){
	for(int i = 0; i < 4; i++){
		if(slaveFonts[i]){ TTF_CloseFont(slaveFonts[i]); slaveFonts[i] = nullptr; }
	}
}

TTF_Font* TextRenderer::PickSlaveFont(bool bold, bool italic) const{
	int idx = StyleIndex(bold, italic);
	if(slaveFonts[idx]) return slaveFonts[idx];
	// Fall through: bold-italic → bold → italic → regular. This keeps the
	// effect closest to what the author asked for when only some variants
	// are configured (e.g. a project with only a Bold path picks Bold for
	// bold-italic runs rather than collapsing all the way to regular).
	if(bold && italic){
		if(slaveFonts[StyleIndex(true, false)]) return slaveFonts[StyleIndex(true, false)];
		if(slaveFonts[StyleIndex(false, true)]) return slaveFonts[StyleIndex(false, true)];
	}
	return slaveFonts[0] ? slaveFonts[0] : fonts[0];
}

void TextRenderer::CloseExtraFonts(){
	for(auto& kv : extraFonts){
		if(kv.second) TTF_CloseFont(kv.second);
	}
	extraFonts.clear();
}

TTF_Font* TextRenderer::PickSlaveFont(bool bold, bool italic,
	const std::string& fontPath, int fontSize) const{
	const int size = fontSize > 0 ? fontSize : slaveFontSize;
	if(fontPath.empty() && size == slaveFontSize) return PickSlaveFont(bold, italic);

	const int style = StyleIndex(bold, italic);
	const std::string key = (fontPath.empty() ? std::string("\x01scene") : fontPath)
		+ "|" + std::to_string(size) + "|" + std::to_string(style);
	auto it = extraFonts.find(key);
	if(it != extraFonts.end()){
		if(it->second) return it->second;
		// Failed before: the scene's face at this size.
		return fontPath.empty() ? PickSlaveFont(bold, italic)
		                        : PickSlaveFont(bold, italic, "", fontSize);
	}

	TTF_Font* f = nullptr;
	if(fontPath.empty()){
		// The scene's face for this style, at another size. Use the same
		// path PickSlaveFont would pick at the scene size.
		TTF_Font* base = PickSlaveFont(bold, italic);
		std::string path = slaveFontPaths[0].empty() ? fontPaths[0] : slaveFontPaths[0];
		for(int i = 0; i < 4; i++){
			if(base && base == slaveFonts[i]){ path = slaveFontPaths[i]; break; }
		}
		f = TTF_OpenFont(path.c_str(), size);
		if(!f){
			Logger::Instance().Warnf("font '%s' failed at size %d: %s",
				path.c_str(), size, SDL_GetError());
		}
	} else{
		// A `use` font is one file, so bold / italic runs in it get SDL_ttf's
		// synthetic styles.
		f = TTF_OpenFont(fontPath.c_str(), size);
		if(f){
			int ttfStyle = TTF_STYLE_NORMAL;
			if(bold)   ttfStyle |= TTF_STYLE_BOLD;
			if(italic) ttfStyle |= TTF_STYLE_ITALIC;
			TTF_SetFontStyle(f, ttfStyle);
		} else{
			Logger::Instance().Warnf("use: cannot open font '%s': %s — using the scene's font",
				fontPath.c_str(), SDL_GetError());
		}
	}
	extraFonts[key] = f;
	if(f) return f;
	return fontPath.empty() ? PickSlaveFont(bold, italic)
	                        : PickSlaveFont(bold, italic, "", fontSize);
}

int TextRenderer::GetSlaveLineHeightFor(bool bold, bool italic,
	const std::string& fontPath, int fontSize) const{
	if(fontPath.empty() && (fontSize <= 0 || fontSize == slaveFontSize)){
		return GetSlaveLineHeight();
	}
	TTF_Font* f = PickSlaveFont(bold, italic, fontPath, fontSize);
	if(!f) return GetSlaveLineHeight();
	return (int)(TTF_GetFontLineSkip(f) * slaveScale);
}

int TextRenderer::GetSlaveAscentFor(bool bold, bool italic,
	const std::string& fontPath, int fontSize) const{
	TTF_Font* f = PickSlaveFont(bold, italic, fontPath, fontSize);
	if(!f) return 0;
	return (int)(TTF_GetFontAscent(f) * slaveScale);
}

void TextRenderer::PreloadSlaveFont(const std::string& fontPath, int fontSize){
	(void)PickSlaveFont(false, false, fontPath, fontSize);
}

void TextRenderer::DrawText(SDL_Renderer* renderer,
	const std::string& text, int x, int y, Colour colour){
	Perf::Count(Perf::Counter::TextDraws);
	TTF_Font* f = fonts[0];
	if(!f || text.empty()) return;

	SDL_Color sdlColour = {colour.r, colour.g, colour.b, colour.a};
	SDL_Surface* surface = TTF_RenderText_Blended(f, text.c_str(), 0, sdlColour);
	Perf::Count(Perf::Counter::TextRasterised);
	if(!surface) return;

	SDL_Texture* texture = SDL_CreateTextureFromSurface(renderer, surface);
	Perf::Count(Perf::Counter::TexturesCreated);
	Perf::Count(Perf::Counter::BytesUploaded, (int64_t)surface->pitch * surface->h);
	SDL_FRect dst = FRectI(x, y, surface->w, surface->h);
	Perf::Count(Perf::Counter::DrawCalls);
	SDL_RenderTexture(renderer, texture, nullptr, &dst);

	Perf::Count(Perf::Counter::TexturesDestroyed);
	SDL_DestroyTexture(texture);
	SDL_DestroySurface(surface);
}

void TextRenderer::DrawTextCentered(SDL_Renderer* renderer,
	const std::string& text, int centerX, int y, Colour colour){
	int w = MeasureWidth(text);
	DrawText(renderer, text, centerX - w / 2, y, colour);
}

void TextRenderer::DrawTextSlave(SDL_Renderer* renderer,
	const std::string& text, int x, int y, Colour colour,
	bool bold, bool italic, const std::string& fontPath, int fontSize){
	Perf::Count(Perf::Counter::TextDraws);
	TTF_Font* f = PickSlaveFont(bold, italic, fontPath, fontSize);
	if(!f || text.empty()) return;

	// Canvas-relative scale: glyph bitmap is rendered at native size then
	// RenderCopy'd into a scaled dst rect. The outline offset also scales
	// so the glyph baseline stays aligned with (x, y) after scaling.
	const float s = slaveScale;

	// Draw outline first (black text slightly larger)
	if(outlineThickness > 0){
		TTF_SetFontOutline(f, outlineThickness);
		SDL_Color black = {0, 0, 0, 255};
		SDL_Surface* outSurface = TTF_RenderText_Blended(f, text.c_str(), 0, black);
		Perf::Count(Perf::Counter::TextRasterised);
		Perf::Count(Perf::Counter::SlaveTextRasterised);
		Perf::Count(Perf::Counter::TextOutlinePasses);
		if(outSurface){
			SDL_Texture* outTex = SDL_CreateTextureFromSurface(renderer, outSurface);
			Perf::Count(Perf::Counter::TexturesCreated);
			Perf::Count(Perf::Counter::BytesUploaded, (int64_t)outSurface->pitch * outSurface->h);
			int outW = (int)(outSurface->w * s);
			int outH = (int)(outSurface->h * s);
			int offs = (int)(outlineThickness * s);
			SDL_FRect outDst = FRectI(x - offs, y - offs, outW, outH);
			Perf::Count(Perf::Counter::DrawCalls);
			SDL_RenderTexture(renderer, outTex, nullptr, &outDst);
			Perf::Count(Perf::Counter::TexturesDestroyed);
			SDL_DestroyTexture(outTex);
			SDL_DestroySurface(outSurface);
		}
		TTF_SetFontOutline(f, 0);
	}

	// Foreground text
	SDL_Color sdlColour = {colour.r, colour.g, colour.b, colour.a};
	SDL_Surface* surface = TTF_RenderText_Blended(f, text.c_str(), 0, sdlColour);
	Perf::Count(Perf::Counter::TextRasterised);
	Perf::Count(Perf::Counter::SlaveTextRasterised);
	if(!surface) return;

	SDL_Texture* texture = SDL_CreateTextureFromSurface(renderer, surface);
	Perf::Count(Perf::Counter::TexturesCreated);
	Perf::Count(Perf::Counter::BytesUploaded, (int64_t)surface->pitch * surface->h);
	SDL_FRect dst = FRectI(x, y, (int)(surface->w * s), (int)(surface->h * s));
	Perf::Count(Perf::Counter::DrawCalls);
	SDL_RenderTexture(renderer, texture, nullptr, &dst);

	Perf::Count(Perf::Counter::TexturesDestroyed);
	SDL_DestroyTexture(texture);
	SDL_DestroySurface(surface);
}

void TextRenderer::DrawTextCenteredSlave(SDL_Renderer* renderer,
	const std::string& text, int centerX, int y, Colour colour,
	bool bold, bool italic){
	TTF_Font* f = PickSlaveFont(bold, italic);
	if(!f || text.empty()) return;

	int w = 0, h = 0;
	TTF_GetStringSize(f, text.c_str(), 0, &w, &h);
	// Use the scaled width for centering so the text visually centres on
	// centerX after DrawTextSlave applies slaveScale.
	int scaledW = (int)(w * slaveScale);
	DrawTextSlave(renderer, text, centerX - scaledW / 2, y, colour, bold, italic);
}

void TextRenderer::DrawTextSlaveRotated(SDL_Renderer* renderer,
	const std::string& text, int x, int y, Colour colour, float rotationDeg,
	bool bold, bool italic, const std::string& fontPath, int fontSize){
	Perf::Count(Perf::Counter::TextDraws);
	TTF_Font* f = PickSlaveFont(bold, italic, fontPath, fontSize);
	if(!f || text.empty()) return;

	const float s = slaveScale;

	// Outline first — rotates around its own centre, which is the same
	// world point as the text centre because the outline expands evenly.
	if(outlineThickness > 0){
		TTF_SetFontOutline(f, outlineThickness);
		SDL_Color black = {0, 0, 0, 255};
		SDL_Surface* outSurface = TTF_RenderText_Blended(f, text.c_str(), 0, black);
		Perf::Count(Perf::Counter::TextRasterised);
		Perf::Count(Perf::Counter::SlaveTextRasterised);
		Perf::Count(Perf::Counter::TextOutlinePasses);
		if(outSurface){
			SDL_Texture* outTex = SDL_CreateTextureFromSurface(renderer, outSurface);
			Perf::Count(Perf::Counter::TexturesCreated);
			Perf::Count(Perf::Counter::BytesUploaded, (int64_t)outSurface->pitch * outSurface->h);
			int outW = (int)(outSurface->w * s);
			int outH = (int)(outSurface->h * s);
			int offs = (int)(outlineThickness * s);
			SDL_FRect outDst = FRectI(x - offs, y - offs, outW, outH);
			Perf::Count(Perf::Counter::DrawCalls);
			SDL_RenderTextureRotated(renderer, outTex, nullptr, &outDst,
				(double)rotationDeg, nullptr, SDL_FLIP_NONE);
			Perf::Count(Perf::Counter::TexturesDestroyed);
			SDL_DestroyTexture(outTex);
			SDL_DestroySurface(outSurface);
		}
		TTF_SetFontOutline(f, 0);
	}

	SDL_Color sdlColour = {colour.r, colour.g, colour.b, colour.a};
	SDL_Surface* surface = TTF_RenderText_Blended(f, text.c_str(), 0, sdlColour);
	Perf::Count(Perf::Counter::TextRasterised);
	Perf::Count(Perf::Counter::SlaveTextRasterised);
	if(!surface) return;

	SDL_Texture* texture = SDL_CreateTextureFromSurface(renderer, surface);
	Perf::Count(Perf::Counter::TexturesCreated);
	Perf::Count(Perf::Counter::BytesUploaded, (int64_t)surface->pitch * surface->h);
	SDL_FRect dst = FRectI(x, y, (int)(surface->w * s), (int)(surface->h * s));
	Perf::Count(Perf::Counter::DrawCalls);
	SDL_RenderTextureRotated(renderer, texture, nullptr, &dst,
		(double)rotationDeg, nullptr, SDL_FLIP_NONE);

	Perf::Count(Perf::Counter::TexturesDestroyed);
	SDL_DestroyTexture(texture);
	SDL_DestroySurface(surface);
}

void TextRenderer::MeasureSlave(const std::string& text, int& w, int& h,
	bool bold, bool italic, const std::string& fontPath, int fontSize) const{
	w = h = 0;
	TTF_Font* f = PickSlaveFont(bold, italic, fontPath, fontSize);
	if(!f || text.empty()) return;
	TTF_GetStringSize(f, text.c_str(), 0, &w, &h);
	// Return scaled dims so callers laying out runs use the on-screen size.
	w = (int)(w * slaveScale);
	h = (int)(h * slaveScale);
}

void TextRenderer::SetSlaveFontSize(int size){
	if(size == slaveFontSize && slaveFonts[0]) return;
	if(slaveFontPaths[0].empty()) return;
	slaveFontSize = size;
	OpenSlaveFonts();
}

void TextRenderer::SetSlaveFontPaths(const std::string& regular,
	const std::string& italic,
	const std::string& bold,
	const std::string& boldItalic){
	// Empty path on a slot = "use the Config-level face" that App.cpp::Init
	// loaded for the master (`fontPaths`). The cascade in PerformanceScreen
	// passes empty for any face neither the scene nor the project sets.
	//
	// (2.0.2) Until 2.0.2 empty meant "keep whatever is loaded now". That
	// kept the Config default when the first scene set nothing (the 1.6.1
	// reason for the guard), but it also kept a scene's own font: after a
	// scene with `Font = X.ttf`, every later scene without a font of its
	// own drew in X, across akter, until a scene named another font.
	const std::string* requested[4] = {&regular, &italic, &bold, &boldItalic};
	for(int i = 0; i < 4; i++){
		slaveFontPaths[i] = requested[i]->empty() ? fontPaths[i] : *requested[i];
	}
	OpenSlaveFonts();
}

int TextRenderer::GetSlaveFontSize() const{ return slaveFontSize; }

std::string TextRenderer::FontFamilyName(const std::string& fontPath) const{
	if(fontPath.empty()) return "DejaVu Sans"; // the bundled default
	auto it = familyNames.find(fontPath);
	if(it != familyNames.end()) return it->second;

	std::string name;
	if(TTF_Font* f = TTF_OpenFont(fontPath.c_str(), 12)){
		if(const char* fam = TTF_GetFontFamilyName(f)) name = fam;
		TTF_CloseFont(f);
	}
	if(name.empty()){
		const size_t slash = fontPath.find_last_of("/\\");
		name = slash == std::string::npos ? fontPath : fontPath.substr(slash + 1);
		const size_t dot = name.find_last_of('.');
		if(dot != std::string::npos && dot > 0) name = name.substr(0, dot);
	}
	familyNames[fontPath] = name;
	return name;
}

int TextRenderer::GetSlaveLineHeight() const{
	int raw = slaveLineHeight > 0 ? slaveLineHeight : lineHeight;
	return (int)(raw * slaveScale);
}

void  TextRenderer::SetSlaveScale(float s){
	if(s <= 0.0f) s = 1.0f;
	slaveScale = s;
}
float TextRenderer::GetSlaveScale() const{ return slaveScale; }

int TextRenderer::GetLineHeight() const{ return lineHeight; }

int TextRenderer::MeasureWidth(const std::string& text) const{
	if(!fonts[0]) return 0;
	int w = 0, h = 0;
	TTF_GetStringSize(fonts[0], text.c_str(), 0, &w, &h);
	return w;
}

} // namespace SatyrAV
