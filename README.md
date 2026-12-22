# Dirt Town - Mod Controls

A **library mod** that lets other mods add **keys and gamepad buttons** to Dirt Town without touching the game's own input system.
A mod registers a control (name, default key, callback); Mod Controls reads the keyboard, the mouse and the gamepad, runs the callback,
and shows the control to the player:

- in the game's **Controls** page, in a **MODS** accordion at the end of the list, grouped by mod, where you can rebind it;
- in the game's **controls HUD** (the key widget), as a row for each control that is active right now, on foot or in a machine.

![The MODS accordion at the end of the game's Controls page, with the controls of Road Works and Simple Sprint](assets/preview.webp)

*The Controls page of the game with the MODS accordion at the end: the controls of Road Works and Simple Sprint, each with a keyboard/mouse field and a gamepad field.*

Because nothing is added to the game's action table, mods cannot break the game's bindings or each other. On its own it adds nothing
you can use: install it when a mod asks for it (Road Works, Simple Sprint) or if you write mods.

## Requirements
- **[Dirt Town Mod Loader](https://www.nexusmods.com/dirttown/mods/87)** (loader 4.1.1 or newer) on Dirt Town v0.2.0 (game id `8bc760ee0dcf`).
- No other mod.

## Installation
1. Install the [Dirt Town Mod Loader](https://www.nexusmods.com/dirttown/mods/87) and check that the game starts with it.
2. Copy this folder (`mod_controls`, with its `mod.toml`, DLL and `lang` folder; the `src` folder is only needed to build) into `<Dirt Town>/mods/`.
3. Start the game. `mods/modloader.log` says what the mod did (its lines start with ` mod_controls:`).

## For players
**Rebinding in the game.** Open Controls, scroll to the end, open **MODS**. Each control shows its keyboard/mouse column and its gamepad
column:
- click a field, then press the key, mouse button or gamepad button you want (Esc cancels, 10 s without input cancels). A click on
  the left mouse button is a valid binding;
- **+** (on hover) adds another key to the same control, **x** removes one, the circular arrow puts the default back (only shown when
  the binding differs from the default).

**Editing the file.** Bindings are in `<Dirt Town>/mod_configs/mod_controls.ini`, read again about once a second:
```
road_works.grade_reset = Mouse2
road_works.grade_reset.pad = X (tap)
```
- Keyboard and mouse: letters and digits, `F1`..`F24`, `Space`, `Tab`, `Enter`, `Backspace`, `Escape`, arrows, `Home`, `End`, `PageUp`,
  `PageDown`, `Insert`, `Delete`, `Numpad0`..`Numpad9`, `Shift`, `Ctrl`, `Alt` (alone or as a prefix: `Ctrl+G`), `Mouse1`..`Mouse5`
  (also `LMB`, `RMB`, `MMB`), several keys with ` or ` (`Up or O`), `none` for no key.
- Gamepad (XInput): `A B X Y LB RB LT RT Back Start`, `LS click`, `RS click`, `d-pad up`, `d-pad down`, `d-pad left`, `d-pad right`;
  several with ` or `. A ` (tap)` suffix fires on a short press (released within 350 ms) instead of on press.

**Conflicts.** When two active controls use the same key, the first one registered (controls of a mod stay together) wins; the log says so once.

**HUD.** The HUD row shows the key, or the gamepad button when the gamepad was the last device you used.

## For mod authors
Copy [`include/mod_controls.h`](include/mod_controls.h). The library is found at run time (no linking); if it is not installed
the calls return 0.

```c
static void GradeReset(void* user) { /* once per press, on the frame thread */ }
static int  CanReset(void* user)   { return stakeInHand; }   /* asked every frame; 0 = ignored and hidden */

static MCControl c = { "road_works",                 /* your mod's folder name */
                       "grade_reset",                /* id, unique in your mod */
                       "grade_reset.label",          /* label: a key of your lang/en.txt, or plain text */
                       "grade_reset.desc",           /* description: same */
                       "ON FOOT",                    /* category */
                       "Mouse2",                     /* default key ("none" for none) */
                       GradeReset, CanReset, 0,      /* on_press, is_active (0 = always), user */
                       1,                            /* hud: 1 = a row in the controls HUD while active, 0 = not shown */
                       "X (tap)" };                  /* default gamepad button, or 0 */

if (!done) done = MC_Register(&c);   /* each frame or in a short thread, until it returns 1 */
```
- `MC_Held(mod, id)`: 1 while the key or button is held and `is_active` says yes (hold actions such as a sprint).
- `MC_KeyName(mod, id, out, n)`: the key the player set, for your own on-screen text.
- Your mod decides **when** the control makes sense (`is_active`); the library only fires it then.
- Texts are keys of your `lang/en.txt` / `lang/<language>.txt`; the key `mod.name` is the title of your group in the page (else the `name` of your `mod.toml`).

## Limits
- Up to **128 controls**, **4 keys** per control and column.
- The gamepad is read through **XInput** only (Xbox-style pads and anything Steam/XInput-wrapped); other APIs are not read.
- Keys fire only while the game's window is in front.
- A control appears in the controls HUD only if it sets `hud = 1` and has a key bound; the HUD shows at most 16 mod rows.
- The accordion is drawn in the game's ImGui window and follows the game's UI scale (`ui_scale`); it is only drawn on the Controls page.
- Mod controls are not part of the game's own action table: they are not listed in the game's own binding sections or action wheel, and the game's bindings are never changed.

## Technical notes
In the main menu the loader has no frame event, so the library finds the game's ImGui context from the executable's data and keeps
its address in `mods/mod_controls/imgui_cache.txt` (created by the mod).

## Compatibility
The mod hooks the game at fixed addresses found in **one build** of Dirt Town (game id `8bc760ee0dcf`, v0.2.0). On another build it
switches itself off and says why in `mods/modloader.log` instead of hooking the wrong code. After a game update it may need to be checked again.

## Languages
The texts are in `lang/en.txt` (the source) and `lang/fr.txt`, as lines `key = text`. The language is the game's own setting; a text
missing from a language is shown in English. To add a language, copy `en.txt` to `<language>.txt` (`de.txt`, `es.txt`...) and
translate what is after each `=`; pull requests are welcome.

## Troubleshooting
- The MODS accordion is missing: check `mods/modloader.log` for `mod_controls:` lines (hooks `in`), and that a mod registered a control (`registered ...`).
- A gamepad button is not detected: the log prints `pad capture waiting: ... xinput loaded|missing`.
- A mod's key does nothing: it may be inactive (the mod's own condition) or shadowed by an earlier control on the same key (see the log).

## Uninstall
Delete the folder from `<Dirt Town>/mods/`. The settings files in `<Dirt Town>/mod_configs/` can stay or go; nothing is written to the game's own files.

## Building from source
This repository is meant to live as the `src` folder of the mod's own folder (`<Dirt Town>/mods/mod_controls/src`), but it builds anywhere.

1. Install Visual Studio with the C++ desktop tools (MSVC, x86-64).
2. Copy **`modloader.h`** from the Dirt Town Mod Loader SDK (`sdk/modloader.h` in the loader's package) to `include/modloader.h`:
   the file belongs to the loader and is not part of this repository.
3. Run `build.bat` (the result is in `dist/mod_controls/`: the DLL, `mod.toml` and `lang/`), or `build.bat deploy` to put it straight in the
   parent folder. If Visual Studio is not in its default place, set the `VCVARS` environment variable to your `vcvars64.bat` first.

`third_party/imgui` is Dear ImGui 1.92.9 (docking branch, MIT): the game is built with that version and the loader draws in the game's own ImGui context, so the version must match. `imconfig_game.h` there is the loader's build configuration.

Layout: `mod_controls.cpp` (the mod), `include/` (headers of the libraries it talks to, Dear ImGui in `third_party/imgui`), `lang/` (texts), `mod.toml` (the loader's manifest).

## AI disclosure
This mod was written with the help of an AI assistant (Anthropic's Claude, through Claude Code): the code, the documentation and the translations were drafted by the AI, from my requests, game analysis and feedback. I reviewed and tested the result in the game, but it may still contain mistakes: please report any problem you find.

## License
GPL-3.0, see [LICENSE](LICENSE).

## Support
If you enjoy this mod, you can support my work by buying me a coffee. It is never expected, and the mod stays free either way. Thank you!

<p align="center">
  <a href="https://buymeacoffee.com/TontonSamael"><img src="assets/buymeacoffee.png" alt="Buy me a coffee" width="200"></a>
</p>
