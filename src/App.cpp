#include "App.hpp"
#include "core/TexReader.hpp"
#include "core/PerfLog.hpp"
#include "core/Config.hpp"
#include "core/Platform.hpp"
#include "core/AssetPath.hpp"
#include "core/Logger.hpp"
#include "core/Version.hpp"
#include "core/CueEngine.hpp"
#include "screens/SplashScreen.hpp"
#include "screens/MainMenuScreen.hpp"
#include "screens/NewProjectScreen.hpp"
#include "screens/LoadProjectScreen.hpp"
#include "screens/OptionsScreen.hpp"
#include "screens/PerformanceScreen.hpp"
#include "input/KeyBindings.hpp"
#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>
#include <cstdio>

namespace SatyrAV{

bool App::Init(){
	// (2.0.0) SDL3 returns true on success — the old `< 0` test could never
	// fire, in either direction. SDL_INIT_TIMER is gone; timers are always
	// available.
	// (2.0.1) Video only here. Audio is started separately below, once the
	// log is open, so a machine with no usable audio system still runs
	// (silently) instead of refusing to start.
	if(!SDL_Init(SDL_INIT_VIDEO)){
		Logger::Instance().Errorf("SDL_Init failed: %s", SDL_GetError());
		return false;
	}

	auto& config = Config::Instance();
	config.Load(Platform::GetDefaultConfigPath());

	// (1.6.3) Bring up the logger before anything else logs. Init is
	// idempotent and quietly degrades to stderr-only when the logs dir
	// can't be written to.
	Logger::Instance().Init(Platform::GetDefaultLogsDir());
	Logger::Instance().Infof("SatyrAV v%s starting", SATYR_AV_VERSION);

	if(!SDL_InitSubSystem(SDL_INIT_AUDIO)){
		Logger::Instance().Warnf(
			"Audio could not be started (%s) — continuing without sound",
			SDL_GetError());
	}

	if(!renderer.InitMaster(config.masterWidth, config.masterHeight)){
		return false;
	}

	// (2.0.0) SDL3 scopes text input per-window; register the master window
	// so the screens' SetTextInputMode(bool) calls keep working unchanged.
	input.SetTextInputWindow(renderer.GetMasterWindow());

	// Set window icon
	std::string iconPath = FindAsset("satyr-av-logo.png");
	SDL_Surface* iconSurface = IMG_Load(iconPath.c_str());
	if(iconSurface){
		SDL_SetWindowIcon(renderer.GetMasterWindow(), iconSurface);
		SDL_DestroySurface(iconSurface);
	}

	// (1.6.1) Font paths in config.toml may be bare filenames — resolve
	// them against the shared FONTS directory so projects can reference
	// fonts portably. Absolute/relative paths pass through unchanged.
	std::string fontPath        = config.ResolveFontPath(config.fontPath);
	std::string fontPathItalic  = config.ResolveFontPath(config.fontPathItalic);
	std::string fontPathBold    = config.ResolveFontPath(config.fontPathBold);
	std::string fontPathBoldIt  = config.ResolveFontPath(config.fontPathBoldItalic);

	// (1.6.1) Fall back to the bundled DejaVu Sans family in
	// `assets/fonts/`. Shipped with the installer / `make install`, so
	// every user gets a working italic + bold out of the box without
	// touching `config.toml`. Each style only fills in if the user
	// hasn't already set it, so partial overrides (e.g. user set
	// `font.path` but not `font.bold`) still pick up the bundled bold.
	auto fillBundled = [&](std::string& slot, const char* assetName){
		if(!slot.empty()) return;
		std::string p = FindAsset(assetName);
		FILE* f = fopen(p.c_str(), "r");
		if(f){ fclose(f); slot = p; }
	};
	fillBundled(fontPath,       "fonts/DejaVuSans.ttf");
	fillBundled(fontPathItalic, "fonts/DejaVuSans-Oblique.ttf");
	fillBundled(fontPathBold,   "fonts/DejaVuSans-Bold.ttf");
	fillBundled(fontPathBoldIt, "fonts/DejaVuSans-BoldOblique.ttf");

	// Last-resort regular: if the bundled file is somehow missing, fall
	// back to OS-installed DejaVu (Linux) or Arial (Windows). The styled
	// slots stay empty in that case — TextRenderer falls through to
	// regular for any styled run.
	if(fontPath.empty()){
		const char* FALLBACK_FONTS[] = {
			"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
			"C:\\Windows\\Fonts\\arial.ttf",
			nullptr
		};
		for(int i = 0; FALLBACK_FONTS[i]; i++){
			FILE* f = fopen(FALLBACK_FONTS[i], "r");
			if(f){ fclose(f); fontPath = FALLBACK_FONTS[i]; break; }
		}
	}

	if(!textRenderer.Init(fontPath, config.fontSize,
			fontPathItalic, fontPathBold, fontPathBoldIt)){
		Logger::Instance().Warnf("Text rendering unavailable");
	}

	RegisterScreens();
	SwitchScreen(ScreenID::Splash);
	running = true;
	return true;
}

void App::RegisterScreens(){
	auto Register = [&](ScreenID id, std::unique_ptr<Screen> screen){
		screen->app = this;
		screens[id] = std::move(screen);
	};

	Register(ScreenID::Splash,      std::make_unique<SplashScreen>());
	Register(ScreenID::MainMenu,    std::make_unique<MainMenuScreen>());
	Register(ScreenID::NewProject,  std::make_unique<NewProjectScreen>());
	Register(ScreenID::LoadProject, std::make_unique<LoadProjectScreen>());
	Register(ScreenID::Options,     std::make_unique<OptionsScreen>());
	Register(ScreenID::Performance, std::make_unique<PerformanceScreen>());
}

void App::SwitchScreen(ScreenID id){
	// Close the size popup *before* OnExit so its SDL texture is destroyed
	// while the slave renderer still exists, and so any pending rect edits
	// are persisted even if the user leaves the screen another way.
	if(sizePopup.IsVisible()) sizePopup.Close();

	if(currentScreen) currentScreen->OnExit();

	// (1.5) Capture mirror tears down when leaving the project — the
	// window is only meaningful while a scene is playing. The saved
	// config values are untouched, so reopening a project spins it back
	// up automatically.
	if(currentScreenID == ScreenID::Performance && id != ScreenID::Performance){
		renderer.CloseCapture();
	}

	currentScreenID = id;
	inProject = (id == ScreenID::Performance);
	currentScreen = screens[id].get();
	currentScreen->OnEnter();

	helpPopup.Hide();
	debugPopup.Hide();
}

void App::OpenProject(const ProjectData& project){
	auto& config = Config::Instance();
	// (2.1.0) A project with see-through scenes needs a transparent slave
	// window, which can only be chosen when the window is created.
	const bool transparent = CueEngine::UsesTransparentBackground(project);
	if(!renderer.GetSlave() || renderer.IsSlaveWindowTransparent() != transparent){
		renderer.InitSlave(config.slaveDisplayIndex, config.slaveWindowed, transparent);
	}

	// (1.5) Capture mirror. Force-off in windowed-slave dev mode — the
	// saved config value is preserved so flipping back to fullscreen
	// auto-restores the last choice.
	if(!renderer.HasCapture() &&
	   config.captureEnabled &&
	   !config.slaveWindowed){
		// Starting size only: UpdateCaptureFromSlaveTarget resizes the
		// capture texture to the slave's content target, which since
		// 2.0.0 is always the full canvas (not the TargetedDisplay rect),
		// so the mirror carries the canvas pixel for pixel.
		int logicalW = renderer.GetSlaveWidth();
		int logicalH = renderer.GetSlaveHeight();
		renderer.InitCapture(config.captureDisplayIndex, logicalW, logicalH);
	}

	config.lastProject = project.projectPath;
	config.Save();

	auto* perfScreen = static_cast<PerformanceScreen*>(screens[ScreenID::Performance].get());
	perfScreen->SetProject(project);
	SwitchScreen(ScreenID::Performance);
}

void App::Run(){
	uint64_t lastTick = SDL_GetPerformanceCounter();
	uint64_t freq = SDL_GetPerformanceFrequency();

	while(running){
		uint64_t now = SDL_GetPerformanceCounter();
		float dt = (float)(now - lastTick) / (float)freq;
		lastTick = now;
		Frame(dt);
	}
}

// One pass of the main loop: input, update, draw, present. Split out of
// Run so the render tests can step the real app frame by frame with the
// off-screen video driver (tests/render/).
void App::Frame(float dt){
	{
		// (2.2.0) Includes whatever a key sets off: a cue runs here.
		Perf::Scope perfInput(Perf::Stage::Input);
		SDL_Event event;
		while(SDL_PollEvent(&event)){
			if(event.type == SDL_EVENT_QUIT){
				running = false;
				break;
			}

			// Mouse events for popup dragging
			if(event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT){
				helpPopup.HandleMouseDown(event.button.x, event.button.y);
				debugPopup.HandleMouseDown(event.button.x, event.button.y);
				sizePopup.HandleMouseDown(event.button.x, event.button.y);
				scannerPopup.HandleMouseDown(event.button.x, event.button.y);
			}
			if(event.type == SDL_EVENT_MOUSE_BUTTON_UP){
				helpPopup.HandleMouseUp();
				debugPopup.HandleMouseUp();
				sizePopup.HandleMouseUp();
				scannerPopup.HandleMouseUp();
			}
			if(event.type == SDL_EVENT_MOUSE_MOTION){
				helpPopup.HandleMouseMove(event.motion.x, event.motion.y);
				debugPopup.HandleMouseMove(event.motion.x, event.motion.y);
				sizePopup.HandleMouseMove(event.motion.x, event.motion.y);
				scannerPopup.HandleMouseMove(event.motion.x, event.motion.y);
			}

			// ── Size popup has absolute input priority while visible. ──
			// ESC closes+saves, C resets to default; everything else is
			// swallowed (Z/X/Q/E/WASD hold-keys are polled via SDL keyboard
			// state in Update, optionally with SHIFT for precision).
			if(sizePopup.IsVisible()){
				if(event.type == SDL_EVENT_KEY_DOWN){
					if(event.key.key == Keys::QUIT){
						sizePopup.Close();
					} else if(event.key.key == SDLK_C){
						sizePopup.ResetToDefault();
					}
				}
				continue; // Do not forward any event to Poll/screen.
			}

			// ── Open size popup: S while debug popup is open, in project. ──
			if(event.type == SDL_EVENT_KEY_DOWN &&
				event.key.key == SDLK_S &&
				debugPopup.IsVisible() &&
				inProject){
				auto* perfScreen = static_cast<PerformanceScreen*>(
					screens[ScreenID::Performance].get());
				if(perfScreen){
					sizePopup.Open(
						&perfScreen->GetTargetedDisplay(),
						&perfScreen->GetSlaveWindow(),
						renderer.GetSlave(),
						renderer.GetCanvasWidth(),
						renderer.GetCanvasHeight(),
						perfScreen->GetProjectPath());
					debugPopup.Hide();
				}
				continue;
			}

			// ── TeX import: T while the help popup is open, in a project. The
			// result shows in the popup.
			if(event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
				event.key.key == Keys::TEX_IMPORT && inProject &&
				helpPopup.IsVisible() && !scannerPopup.IsVisible() &&
				!input.IsTextInputMode()){
				auto* perfScreen = static_cast<PerformanceScreen*>(
					screens[ScreenID::Performance].get());
				if(perfScreen){
					helpPopup.ShowImport(TexReader::ImportProject(perfScreen->GetProjectPath()));
				}
				continue;
			}

			// ── Project scanner: C in a project, or O while the debug popup
			// is open (the old Overview chord). Not while typing.
			if(event.type == SDL_EVENT_KEY_DOWN && inProject &&
				!scannerPopup.IsVisible() && !input.IsTextInputMode() &&
				(event.key.key == Keys::SCANNER ||
				 (event.key.key == SDLK_O && debugPopup.IsVisible()))){
				auto* perfScreen = static_cast<PerformanceScreen*>(
					screens[ScreenID::Performance].get());
				if(perfScreen){
					scannerPopup.Open(perfScreen->GetProjectPath());
					debugPopup.Hide();
				}
				continue;
			}

			// ── The scanner is modal while visible. C / ESC close, R rescans,
			// UP/DOWN scroll; everything else is swallowed so the screen
			// underneath doesn't react.
			if(scannerPopup.IsVisible()){
				if(event.type == SDL_EVENT_KEY_DOWN){
					const bool shift = (event.key.mod & SDL_KMOD_SHIFT) != 0;
					const SDL_Keycode k = event.key.key;
					if(k == Keys::QUIT || k == Keys::SCANNER){
						scannerPopup.Close();
					} else if(k == SDLK_R){
						scannerPopup.Rescan();
					} else if(k == SDLK_UP){
						scannerPopup.Scroll(shift ? -10 : -1);
					} else if(k == SDLK_DOWN){
						scannerPopup.Scroll(shift ? 10 : 1);
					} else if(k == SDLK_PAGEUP){
						scannerPopup.Scroll(-10);
					} else if(k == SDLK_PAGEDOWN){
						scannerPopup.Scroll(10);
					}
				}
				continue;
			}

			InputAction action = input.Poll(event);

			// Global popup toggles — H and D toggle popups. Suppressed
			// while a text field has focus so typing letters doesn't
			// trip them (the search field on LoadProject and the creator
			// field on NewProject are the obvious offenders). The popup
			// keys are only meaningful outside of text input anyway.
			if(!input.IsTextInputMode()){
				if(action == InputAction::Help){
					helpPopup.inProject = inProject;
					helpPopup.ClearImport();
					helpPopup.Toggle();
					continue;
				}
				if(action == InputAction::Debug){
					debugPopup.Toggle();
					continue;
				}
			}

			// Program works normally even with popups open
			if(currentScreen) currentScreen->HandleInput(action);
		}

		if(currentScreen){
			{
				Perf::Scope perfUpdate(Perf::Stage::Update);
				// Size popup consumes dt for hold-to-repeat modifiers.
				if(sizePopup.IsVisible()) sizePopup.Update(dt);
				currentScreen->Update(dt);
			}
			// Measures its master and slave parts itself.
			currentScreen->Draw(renderer, textRenderer);

			{
				// Draw popups on top of the screen content
				Perf::Scope perfMaster(Perf::Stage::MasterDraw);
				helpPopup.Draw(renderer, textRenderer);
				debugPopup.Draw(renderer, textRenderer);
				sizePopup.Draw(renderer, textRenderer);
				scannerPopup.Draw(renderer, textRenderer);
			}

			// Single present for the entire frame
			{
				Perf::Scope perfPresent(Perf::Stage::PresentMaster);
				renderer.PresentMaster();
			}

			// (1.5) Capture mirror presents every frame App::Run draws,
			// independent of which screen is up. While outside a project
			// the slaveTarget isn't refreshed, so the capture window
			// simply repeats its last frame (or the debug placeholder).
			{
				Perf::Scope perfPresent(Perf::Stage::PresentCapture);
				renderer.PresentCapture();
			}
			// (2.2.0) One frame: from the end of the last to the end of this.
			Perf::FrameDone(Perf::NowNs());
		}
	}
}

void App::Quit(){ running = false; }

void App::Shutdown(){
	Logger::Instance().Infof("SatyrAV shutting down cleanly");
	Logger::Instance().Shutdown();
	textRenderer.Shutdown();
	renderer.Shutdown();
	SDL_Quit();
}

Renderer& App::GetRenderer(){ return renderer; }
TextRenderer& App::GetTextRenderer(){ return textRenderer; }
InputHandler& App::GetInput(){ return input; }
DebugPopup& App::GetDebugPopup(){ return debugPopup; }
bool App::IsInProject() const{ return inProject; }

} // namespace SatyrAV
