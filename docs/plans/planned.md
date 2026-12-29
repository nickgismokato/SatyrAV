# Planned

What is planned for SatyrAV, newest version first. When a version ships, its items move to [implemented.md](implemented.md); known problems are in [known-bugs.md](../known-bugs.md).

Items are in no particular order. (**Critical**) marks the ones to look at first in that version, when the order of the work allows it.

---

## Planned for 3.0.0
A major version: a new operator UI, show control with a backup machine, and the groundwork for a new rendering engine. SatyrAV stays a show **player**. There is no in-app cue or scene editor, now or later. Shows are still written as `.ngk` files outside the program.

- **(Critical)** Full UI overhaul. The current UI works, but it is very text based.
    - Operator-facing only: performance screen, setup and status. No editing of scenes or cues.
    - **Performance screen.** A clear cue list with previous / current / next cue and what each one does (video, text, sound, image). Timers, the "GO" area and backstage status in one place.
    - **Status at a glance.** Preloaded media, RAM / VRAM use, FPS, decode mode (zero-copy / read-back / software). Can reuse the 2.2.0 performance log's measuring points.
    - **Setup screens.** Displays, capture output, audio device, hotkeys and project loading as proper forms, lists and dropdowns instead of text menus.
    - **TeX import page.** In 2.2.0 the import is `H`, then `T`, which is hard to find. Give it its own page: the files in `texfiles/`, what each became, what was missing, and an import button.
    - **Scanner results** as a clickable list showing file and line, so problems can be fixed in VSCode.
    - Look at a UI library (e.g. Dear ImGui on SDL3) instead of extending the hand-made widgets in `src/ui/`. It must stay light enough for old show machines.
    - A wireframe/mockup design of the planned new UI when in a project can be found [here](../resources/SaTyRAV-NewUI-v4.png).
        ![image](../resources/SaTyRAV-NewUI-v4.png)
- **(Critical)** Show control and redundancy.
    - **OSC in and out.** MagicQ first (main controller used by SaTyR), then QLab, maybe GrandMA. Fire cues, go to scene, stop, and send our own state back. *(If the OSC receiver lands in 2.3.0, 3.0.0 builds on it.)*
    - MIDI (notes / MSC) and, maybe, timecode (LTC / MTC) to follow a lighting desk or soundtrack.
    - **Backup machine.** A second PC loads the same project and follows every cue from the main machine over the network (same scene, same cue, video at the same position). If the main machine dies, switch the projector input, or let the backup take over by itself when the main stops sending a heartbeat. Needs: a clear "main" / "backup" mode in the UI, checking that both have the same project version (file hashes), and a log of every take-over.
    - **Web remote.** "GO", stop and status from a phone or tablet on the local network. Builds on the existing backstage HTTP code. Needs a simple PIN or pairing, so nobody else on the network can fire cues.
- **(Critical)** *(moved from 2.2.0)* **Fix the capture mirror's stutter.** The two suspects and the likely fixes are in [known-bugs.md](../known-bugs.md).
    - **Waits for a measurement.** It only happens on the AV computer at the revy, so it needs a performance log from there: *Performance Log* on, capture mirror on, video and particles playing. Then `tools/perflog-summary.py` on the result.
    - `capture_readback` biggest: share the frame between the two devices as a texture. The `present_…` stages biggest: vsync on the slave only.
    - Do it before, or as part of, the rendering engine below: both are decided by the same log.
- **Rendering engine, only after measuring.** Do not start before the 2.2.0 performance logs from the SaTyR computer have been looked at. It must still run on weak machines.
    - Idea: keep on-screen things (text, images, video, particle groups) as objects between frames instead of redrawing everything from commands every frame. Text would be drawn once and reused, which should remove the current per-frame text cost.
    - The cost is memory, so everything gets **one memory budget**: images, cached text, animation frames and video. The least recently used items get dropped first, and nothing is stored larger than the output needs.
    - **Low-spec mode** (automatic from measurements, or set by hand): fewer particles, no trails, cheaper outline, lower-resolution caches.
    - Fits with the Vulkan move (see 2.3.0), the keep-last-frame option, PowerPoint-style transitions, and later several outputs (projector, side screens, stream) showing different layers.
    - Decide after measuring: is the problem CPU (text rasterising, read-back), GPU, or vsync waits across several windows? Fix the biggest one first. That may be enough without a full rewrite.
- *(deferred from 2.2.0)* **Show another program's window on the slave** (Windows only). Video only, no sound.
    - **Why not in 2.2.0.** The way to do it is Windows Graphics Capture (WGC), and the Debian mingw toolchain (checked with GCC 14, December 2026) has none of its main interfaces: no `IGraphicsCaptureItem`, `IDirect3D11CaptureFramePool`, `IDirect3D11CaptureFrame` or `IDirect3DDxgiInterfaceAccess`, and `windows.graphics.capture.interop.h` does not compile. All of it would have to be declared by hand and tried on a Windows machine.
    - **Idea to try first: our own small capture program.** A separate `SatyrAV-Capture.exe`, started by SatyrAV when a scene needs it.
        - It captures one window with WGC and writes the picture into a **shared D3D11 texture** that SatyrAV opens on its own device, so the frames never leave the graphics card.
        - It is built with Microsoft's compiler and Windows SDK, for example by GitHub Actions on `windows-latest`. SatyrAV itself stays on the mingw build.
        - If the captured program or the capture crashes, the show goes on without that picture.
        - To settle: both must use the same graphics card, and the texture needs a keyed mutex so neither reads a half-written frame.
    - **Other routes, if that fails.**
        - `PrintWindow` with `PW_RENDERFULLCONTENT`: easy and in the toolchain, but goes through system memory, so slow for large windows, and some programs come out black.
        - DXGI desktop duplication, cropped to the window: fast and in the toolchain, but it copies the *screen*, so anything on top of the window is shown too, and the window must be on a visible screen.
        - No capture at all: `TransparentBackground = true` (2.1.0) already shows a program that runs underneath the slave.
    - **First step.** Prove the shared texture with a test picture, then WGC, then the rest.
    - **In a scene.** `capture "<window title>"`, matching any window whose title contains the text, in any case; a warning on the master when there is none. Ended by `stopCapture`, `clearAll` and the next scene.
    - **On the slave.** A layer between the video and the images, inside the `[TargetedDisplay]` rect like everything else.
    - **Finding the title.** A list of the open windows, to read or copy the title from. It does not write in the `.ngk`: SatyrAV is not an editor.
- **`.ngk` language features, on top of the line-by-line commands.**
    - The line-by-line commands stay the core and the documented normal way of writing a show. Nothing about them changes, and old files keep working without a converter.
    - New features are optional and live in clearly marked blocks: variables, the for-loop from 2.2.0, macros with arguments, maybe simple conditions.
    - **Rule: new features only expand into existing commands at parse time**, the way `loop(N){…}` and `macro NAME` already do in `SceneParser`. The cue engine never gets new behaviour from them, so there is still only one playback path to test.
    - **Show the expansion.** The scanner or debug view can show the plain commands a block turned into, so a user can always see what it really does.
    - **Tests.** For every feature, a test in `tests/test_scene_parser.cpp` checks that the expanded commands are exactly the same as the same scene written by hand in plain commands.
    - VSCode extension: highlighting for the new blocks. Maybe later a language server for errors and completion.

---

## Planned for 2.3.0
- include `SDL_camera.h` for direct camera input which is used sometimes.
- Add full Vulcan. No OpenGL support since it is essentially deprecated at this point for modern hardware.
- *(deferred from 2.1.0)* Add powerpoint animetions transitions for picture to picture. Essentially making it possible to run a slideshow like in powerpoint.
- *(deferred from 2.2.0)* Add messenger/other communication app default template to mimic communication.
- *(deferred from 2.1.0)* Create full physics model for particle systems, accelerated with hardware
    - While adding the physics models we should also look at how we could optimize it. Currently it lacks if to many "particels" is displayed. Especially on older hardware. `SIMD` comes to mind and also maybe using Broad-Phase Collision Detection.
- *(deferred from 2.1.0)* OSC Receiver, i.e. listen for OSC messages from lightning desk to control cues. Mainly interested in QLab, MagicQ (**main controller used by SaTyR**) and maybe GrandMA.
- Per-scene option to keep a video's last frame on screen when it ends, instead of cutting to the background.
    - **Current behaviour.** When a clip finishes, `MediaPlayer::UpdateVideoFrame` erases the playback at once, so the slave falls back to `BackgroundColour` (hard cut, black by default). A fade only happens when the `play` line asks for one (`play FILE FADE_IN, FADE_OUT`). This stays the default.
    - **New option.** `[Options] HoldLastFrame = true` in a scene (any case, like the other option keys; add it to `OptionKeys`, `SceneParser`, `ProjectScanner` and the VSCode grammar). Optionally a project-level default in `schema.toml`, like `AudioFade`.
    - **Behaviour with it on.** At end of clip, free the decoder, audio stream and ring, but keep the texture holding the last presented frame and keep drawing it until the next `play`, `clear`/`clearAll`, or scene change. A fade-out on the `play` line still wins (it ends on black, so nothing is held).
    - **Use case.** Cut one long video into parts and step through them with cues, so the picture continues instead of flashing to black between parts. With the next part in `[Preload]` the switch should be seamless.
    - **Watch out for.** In zero-copy mode the texture is created by `D3D11Interop::CopyFrameToTexture` and the frames reference decoder surfaces, so the held frame must be a texture we own, not a pinned decoder surface. Also check the paused/seek path and the master window's video preview.
- *(deferred from 2.2.0)* VSCode extension, easier still:
    - **Windows installer checkbox.** A component in `installer/satyr-av.nsi`, e.g. "Install VSCode syntax highlighting", that bundles the `.vsix` and runs `code --install-extension` if `code` is on `PATH` (skip quietly otherwise).
    - *(Maybe later)* Publish to the VS Marketplace and/or Open VSX, so users can search "SatyrAV" and get updates. Needs a publisher account and access token, and `publisher` in `package.json` must match it.
