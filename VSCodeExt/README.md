# SatyrAV NGK — VSCode Extension

Syntax highlighting for SatyrAV scene files (`.ngk`).

Highlights:

- Section headers — `[Options]`, `[Preload]`, `[Macro]`, `[Cue]`, `[Commands]`, `[Backstage]` *(0.4.2, any case)*, `[Animation]` / `[Animations]` *(0.5.0, any case)*, and the `schema.toml` tables `[Hotkeys]`, `[RevyData]`, `[Structure]`, `[Display]`, `[Particle.<TYPE>]`.
- Command keywords — `text`, `textCont`, `textbf`, `textit`, `textbfCont`, `textitCont`, `textD`, `typewrite`, `clear`, `clearText`, `clearImages`, `clearAll`, `clearCountdown`, `play`, `stop`, `stopParticleCont`, `show`, `comment`, `countdown`.
- Font rows *(0.5.0)* — `use FONT` / `use default` and `fontSize N` / `fontSize default`.
- `[Animation]` keys *(0.5.0)* — `show`, `text`, `path`, `duration`, `repeat` (and `forever`), `for`, `every`, `randomX`, `randomY`, `layer`, `size`.
- Modifier wrappers — `colour(...)`, `trans(...)`, `rotate(...)`, `move(...)`, `pathMove(...)`, `spin(...)`, `pos(...)`, `size(...)`, `scale(...)`, `layer(...)`, `particle(...)`, `random(...)`, `randomImages(...)`, `randomSize(...)`, `bold(...)`, `it(...)`, `trail(...)`, `trailGlow(...)`, `bounce(...)`.
- Block keywords — `group NAME{...}`, `loop(count, every){...}`, `run{...}` *(0.4.0)*, and `macro NAME` calls *(0.4.0)*.
- Loops *(0.6.0)* — `for NAME in (FROM,TO) do` … `end do`, `if … do` … `end if`, `break`, and the index `.[NAME].`, also inside strings.
- `[Options]` keys *(0.4.0; any case from 0.4.1)* — `BackgroundColour`, `TextColour` *(0.4.1)*, `FontSize`, `TextOutline`, `Font`, `FontItalic`, `FontBold`, `FontBoldItalic`, `Capitalize`, `AudioFade`, `FixedTextCentre` *(0.4.2)*, `DisableTextOutline` and `TransparentBackground` *(0.5.0)*, and the `Subtitle*` keys. The older spellings that SatyrAV still accepts are highlighted too. Hex colour values (`TextColour = #FF8800`) are no longer shown as comments *(0.5.0)*.
- Particle tunables in `[Options]` *(0.5.0)* — `RAIN.SPEED`, `SNOW.VY.DIST` and the rest, any case.
- `\Name` cue references at the end of a command *(0.5.0)*.
- `[Backstage]` keys *(0.4.2)* — `Name`, `ExpectedTime`, `Actors`, `Ninjas` in a scene; `Url`, `Enabled` in `schema.toml`.
- Particle / distribution constants — `RAIN`, `SNOW`, `CONFETTI`, `RISE`, `SCATTER`, `BROWNIAN`, `OSCILLATION`, `ORBIT`, `NOISE`, `LIFECURVE`, `GHOST`, `STRETCH`, `GLOW`, `UNIFORM`, `NORMAL`, `LOGNORMAL`, `BINOMIAL`, `BERNOULLI`, `GAMMA`.
- String literals — `"..."`, `'...'`, and `´...´` *(1.7)* — numbers, line comments (`# ...`).

Syntax highlighting only — extension version **0.6.0**, current as of SatyrAV **2.2.0**. Auto-completion, diagnostics, and snippets are intentionally deferred to a later cycle.

## Install — option 1: `.vsix` file ★ recommended

Every SatyrAV release on GitHub has the extension attached as `satyrav-ngk-<version>.vsix`. No Node, npm or terminal needed.

1. Download `satyrav-ngk-<version>.vsix` from the release's **Assets** on the [releases page](https://github.com/nickgismokato/SatyrAV/releases).
2. In VSCode, open the Extensions view (`Ctrl+Shift+X`), click **⋯** at the top and choose **Install from VSIX…**, then pick the file. Dragging the file onto the Extensions view works too.
3. Open any `.ngk` file — the grammar is active.

To update, install the newer `.vsix` the same way; it replaces the old one.

## Install — option 2: copy folder (no tooling needed)

VSCode auto-loads any folder dropped into its `extensions` directory.

**Windows (cmd or PowerShell):**

```cmd
xcopy /E /I /Y VSCodeExt %USERPROFILE%\.vscode\extensions\satyrav-ngk-0.6.0
```

**Linux / WSL / macOS:**

```bash
cp -r VSCodeExt ~/.vscode/extensions/satyrav-ngk-0.6.0
```

Restart VSCode.

> Running this command from WSL? VSCode on Windows reads from `%USERPROFILE%\.vscode\extensions` (the Windows side), not your WSL `~/.vscode`. Use the Windows command above.

## Install — option 3: F5 dev-load (for editing the grammar)

1. Open the `VSCodeExt/` folder in VSCode (`File → Open Folder…`).
2. Press `F5` to launch a new Extension Development Host window.
3. In that window, open any `.ngk` file. The grammar is active for that session only.

`Ctrl+R` reloads the host window so you see grammar changes immediately.

## Building the `.vsix` yourself

Needs Node 20+ and `@vscode/vsce` 3.x:

```bash
cd VSCodeExt
npm install -g @vscode/vsce
vsce package          # produces satyrav-ngk-<version>.vsix in this folder
code --install-extension ./satyrav-ngk-<version>.vsix
```

It packages without questions (the licence and repository are in `package.json`). On a GitHub release the workflow in `.github/workflows/vsix.yml` does this and attaches the file to the release.

## Files

- `package.json` — extension manifest (language registration).
- `language-configuration.json` — comment / bracket / auto-closing pair config.
- `syntaxes/ngk.tmLanguage.json` — TextMate grammar (the actual highlighting rules).

Edit any of these and reload (`Ctrl+R` in the Extension Development Host, or restart VSCode for option-1 installs) to see the change.
