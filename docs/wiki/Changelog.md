# Changelog

All versions are on the [Releases page](https://github.com/allenrobberson/dropocalypse/releases). Each release has Mac, Windows and Linux downloads plus the PDF guide.

## Web version (December 2026)
- ▶️ **Dropocalypse in the browser**: [allenrobberson.github.io/dropocalypse](https://allenrobberson.github.io/dropocalypse/). The Linux renderer, the shared audio analysis and projectM compiled to WebAssembly and WebGL 2, with all 32 styles and 9 MilkDrop presets. See [[Web Version]]. The desktop apps are unchanged.
- 💬 **Tour**: on a first visit, speech bubbles point at each button and explain it. The **Tour** button shows them again.

## 1.10.0
- 🌀 **New style 32: Contour Tunnel** (Mac, Windows, Linux). A full-frame shader field in the warp pass (like Liquid Chrome): nested contour bands on a log-depth tunnel with a corkscrew twist, squarish lobes, a mid-driven bend, treble ripples and value-noise lumps. Constant-width black outlines (`fwidth`), a drop shadow from each nearer band (the depth function sampled again at an offset), flat saturated candy / acid / neon palettes that switch band by band, and soft diagonal light sweeps.
- 🔇 **No bass.** The style reads only mids, highs and transients. `TunnelMotion` (`shared/core/tunnel_motion.h`, `Sources/DropocalypseCore/TunnelMotion.swift`) integrates travel and twist from mids/highs and fires a transient on a sharp mid/high rise (kicks speed and twist, steps colors every 4 hits). The bass beat flash is also left out while this style is on. Tests on both sides.
- 🔢 MilkDrop presets now start at style 33 (Windows/Linux settings store the style by number, so a saved MilkDrop choice moves up by one).

## 1.9.2
- 🧱 **Shared C++ core.** The audio analysis (band filters, envelopes, auto-gain, beat detection) moved from identical copies in `windows/src/audio.cpp` and `linux/src/audio.cpp` into `shared/core/audio_analysis.{h,cpp}`; the platform files keep only WASAPI / PulseAudio capture. The platform-free headers Linux borrowed from `windows/src` (`core_logic.h`, `scenes.h`, `logo_layers.h`, `logo_anim.h`, `remote_json.h`) moved to `shared/core`. Verified bit-identical output on the same input at 44.1 and 48 kHz.
- 🎚 **Named audio tuning constants.** Every tuning number lives in `shared/core/audio_tuning.h` (Windows/Linux) and `Sources/DropocalypseCore/AudioTuning.swift` (Mac), including Sensitivity and Beat threshold defaults and ranges. `scripts/check-tuning.py` fails CI if the two differ.
- ⌨️ **Shortcut tables.** Keyboard shortcuts come from one table per platform (`shared/core/key_bindings.h`, `KeyBindings.swift`); the Windows/Linux Keys help reads the same file. Same keys as before.
- 🪵 **Logging.** Windows and Linux write `dropocalypse.log` beside `settings.ini` (last run only, max 1 MB), plus stderr and OutputDebugString; `DROPOCALYPSE_LOG=debug` adds debug lines. The Mac logs through `os.Logger` (Console.app, subsystem `io.github.allenrobberson.dropocalypse`). Logged: start-up, audio source and status changes, graphics/MilkDrop failures, update checks, recording. Nothing per frame.
- ✅ **More tests.** `shared/core/tests` (beat detection on a synthetic kick, refractory limit, band separation, sample ring, shortcuts, logger) runs on Windows and Linux; Swift tests cover the shortcut table and tuning ranges.

## 1.9.1
- 📜 **License: PolyForm Noncommercial 1.0.0 plus an Additional Permission** for use at paid gigs, venues and streams; no reselling or bundling in paid or ad-supported products without written permission. 1.9.0 and earlier stay MIT. See [LICENSE](https://github.com/allenrobberson/dropocalypse/blob/main/LICENSE).
- 📦 **License files in every download.** `LICENSE.txt` and the new `THIRD-PARTY-NOTICES.txt` (projectM LGPL-2.1 text and exact source commit, Dear ImGui, QR Code generator, GLFW, stb) ship in the Mac app bundle and .dmg, the Windows zip and Store package, the Linux tar.gz and the AppImage (`usr/share/doc/dropocalypse`).
- ℹ️ **In-app license.** Mac: Dropocalypse menu → License and Third-Party Notices, plus a copyright line and credits in the standard About window. Windows and Linux: copyright, license summary and buttons for both files at the bottom of the Updates menu.

## 1.9.0
- 🎞 **Animated GIF logos** (Mac, Windows, Linux). A shared decoder (`shared/remote/logo_gif.cpp`) composes every frame the way browsers do (transparency, disposal, interlace, local palettes), scales to the logo size limit and crops all frames to one box. Items and corner logos animate by swapping frames into their texture (Metal uses a 3-texture ring). Logo layers (wave/explode/scatter) skip animated logos.
- 🧽 **Transparent backgrounds for GIFs.** The background color from the first frame is cleared from every frame. The kept result is the original GIF renamed `.clear1.gif` / `.clear2.gif` and cleared again on load (GIF can't store soft edges).
- 🚫 **Size limits.** GIFs over 32 MB, over 400 frames, or needing more than 384 MB of frames at logo size are refused with a message saying how many frames fit. The phone remote doesn't take GIFs.

## 1.8.4
- 🏪 **Version on the Microsoft Store page.** Store releases now start the listing description with `Version X.Y.Z` (replacing the previous line) and fill **What's new in this version** with the last three versions from `docs/whats-new.md`, newest first, shortened to fit the 1,500-character limit. No app changes.

## 1.8.3
- 🐛 **Menu bar and toolbar hide again in full screen (Mac).** The 30-second user-activity declaration from 1.8.2 is gone: it woke the pointer and kept revealing the hidden bars. The `PreventUserIdleDisplaySleep` assertion alone keeps the display on (no dimming, sleep, screen saver or idle lock), as video players do.

## 1.8.2
- 🖥 **Screen stays on in full screen (Mac).** While the window is full screen, Dropocalypse holds a `PreventUserIdleDisplaySleep` power assertion and declares user activity every 30 seconds, so the display doesn't dim or sleep and the screen saver and idle lock don't start. Released as soon as full screen ends. On by default; **Look › Keep the screen on in full screen** turns it off.

## 1.8.1
- ⚡ **Faster GPU rendering (Mac, Windows, Linux).** Kinetic Text draws in a single instanced Metal pass on Mac (replacing up to 280–560 draw calls per frame); logo glows and solid logos batch cleanly without pipeline ping-pong; MilkDrop skips the unused feedback pass and Liquid Chrome skips the unused 5-tap blur; built-in styles no longer fetch the unused MilkDrop texture on Windows and Linux; Linux MilkDrop uses GPU fences (`glFenceSync`/`glWaitSync`) instead of per-frame `glFinish()` CPU stalls; Windows fixes the D3D11 input layout signature for `vs_geom` and skips mapping the vertex buffer for GPU-signal styles; Linux now skips Dear ImGui when the toolbar and notices are hidden.
- 🖼 **Smoother logo and text editing.** Removed synchronous `waitUntilCompleted()` GPU waits on Mac, made Logo Layers splitting lazy (only computed when a layer slider is active) with lower memory use, debounced item/corner JSON saves off the main thread, cached font files on Linux so typing doesn't spawn `fc-match` per keystroke, sped up background removal, and fixed double-premultiplied semi-transparent edges on Windows and Linux.
- 🎬 **Steadier recording and real-time audio.** Mac recording uses a lock-free SPSC audio ring buffer (zero locks or allocations on Core Audio's real-time thread), isolates each recording session to eliminate Stop/Start races, flushes `CVMetalTextureCache`, respects encoder backpressure, and keeps recording even if the window is hidden. Mac spectrum decay is now refresh-rate independent (120 Hz ProMotion matches 60 Hz) and `ProcessTap` follows the default audio output device. Windows recording copies directly from staging textures into `IMFMediaBuffer` (cutting video copies in half), initializes COM on the encoder thread, drains staged frames on Stop, and caps queued video memory. Linux flips video in hardware during `glBlitFramebuffer`, shares repeated frames without deep copies, and opens pipes/FIFOs with `O_CLOEXEC` so child processes can't hang Stop.
- 🔒 **Hardened phone remote and updates.** `shared/remote` switches from `select()` to `poll()`/`WSAPoll()`, generates pairing codes and tokens with OS CSPRNGs and constant-time comparisons, bounds pending HTTP connections and queues, parses upload headers once, and refreshes local IPs on the server thread without blocking the render loop. Mac fixes a potential `codesign` pipe deadlock, enforces GitHub HTTPS hosts across redirects, caps untrusted remote image dimensions, guards JSON numeric conversions, and prevents remote modal dialogs during full-screen shows. Windows saves settings atomically and escapes PowerShell quotes; Linux streams SHA-256 without duplicating the update buffer and percent-encodes `file://` URIs.

## 1.8.0
- 🏷 **Corner logos** (venue, sponsors, watermark). Top left, top right, bottom left and bottom right each have a switch, their own picture (a private copy, like other logos) and their own **Size**: the longer side as a share of the frame's height, 4% to 60%. The outer edges always sit the same distance from the frame's edges, whatever the size, and a corner logo never grows past a quarter of the frame. Drawn last, untinted and without motion, so they sit on top like a watermark and appear in recordings. **Remove background…** (and the automatic offer for pictures with a solid background) uses the same transparent-background tool as the other logos. One **Corner logos** checkbox shows or hides the whole section and the corner logos themselves (pictures and sizes are kept). Shared layout math in `cornerRect` (C++ core and `OverlayLayout`), with tests. Mac, Windows and Linux; not on the phone remote yet.

## 1.7.0
- 📏 **A Size slider for each logo and text item.** Under every item in the Logo menu (and the detached controls), from 25% to 300%. It multiplies the Logo panel's Size, now labelled **Size (all)**. The row (or column, in Portrait) is shared out by these sizes, so a bigger item also gets a wider slot instead of being squeezed by its neighbors; equal sizes give the same layout as before. Saved with each item. The phone remote shows the same slider under each item. Mac, Windows and Linux.

## 1.6.9
- 🔍 **Bigger logos.** The logo **Size** slider goes from 0.08 to 2.4 (was 0.8), about 3 times the old maximum. The longer side of the logo is fitted to the size, so wide and text-style logos gain the most; every item is still fitted inside its slot (the edges of the screen, or its share of the row with several logos). Same range in the phone remote. Mac, Windows and Linux.

## 1.6.8
- ✂️ **Transparent backgrounds on the computer.** Adding a picture with a solid background (Add image, drag and drop, or Replace) now asks **Make the background transparent?** **Yes** previews the result live on the visuals, with **Also clear enclosed areas** for the inside of letters; **Use it** saves it as a PNG so it stays transparent, **Use the original** goes back. With the controls detached the question shows in the controls window. Phone uploads don't ask twice. One shared implementation (`shared/remote/logo_background.cpp`) on Mac, Windows and Linux, matching the phone remote.
- 🐧 The Linux app adds image files passed on its command line as logos.
- 🎨 A cleaner app icon: the teardrop and bars without the neon glow, at every size.

## 1.6.7
- 🎙 **Mac recording off the real-time audio thread.** The audio callback only copies samples into a fixed buffer; a separate queue writes them to the video, so recording can't cause audio dropouts.
- 🐧 **Linux audio.** "What this computer is playing" (and the default microphone) follow a change of output or input within about 2 seconds. The device list loads in the background instead of freezing the window for up to 3 seconds.
- ⏺ **Recording.** Linux Stop and Quit can't hang when ffmpeg fails early or stops reading. On Windows and Linux, a long pause (for example a sleeping laptop) fills the gap in small steps instead of building minutes of silence in memory.
- 🎚 **Audio.** Windows reconnects after repeated capture errors, not only when a device is unplugged. A Mac microphone restart can't revive an old audio engine. The Mac spectrum bars use the input's real sample rate (44.1, 48 or 96 kHz).
- 🔒 **Updates.** Update now downloads only from GitHub (checked again after redirects). On Windows, the program and all its DLLs must be replaced, with retries, before the new version starts.
- 🧰 **Releases.** The Mac notarization step keeps the full checksum list, the AppImage packager is pinned and checked, and workflow inputs no longer reach shell commands directly.

## 1.6.6
- 📱 **Logos from your phone.** In the phone remote, **Add logo** opens the phone's photos or camera. The phone turns the picture (HEIC, JPG, PNG, rotated camera shots) into an upright PNG up to 1600 pixels and sends it to the app, where it's added like a dropped file (or swapped in with **Replace...**). The 4-item limit applies.
- ✂️ **Background removal.** When a picture has no transparency, the phone asks whether to make its background transparent and shows a preview on a checkerboard, with an option to also clear enclosed areas such as the inside of letters. Works best for logos on a plain background.
- 🎛 **More on the phone.** Text items (words, font, color), reorder and remove; **Logo look** (size, glow, tint, trails, show logos); **Audio** (source, refresh, restart, sensitivity, beat threshold); **Look** (beat flash, brightness, Landscape/Portrait, frame rate). Visuals, Record, Updates and Keyboard shortcuts stay on the computer. Mac, Windows and Linux.

## 1.6.5
- 📱 **Phone remote (preview).** Control Dropocalypse from your phone's web browser, no app to install. Turn on **Phone remote** in the new **Phone** toolbar menu (or the detached controls), press **Show QR code to pair a phone** and scan it. The phone gets the style picker and arrows, auto-cycle and its timer, the style list with auto-cycle checkboxes, your MilkDrop presets folder with search, and the Motion and Logo layers sliders. Changes show up on both sides instantly. Each pairing code works once, the QR hides itself after a phone pairs, and paired phones reconnect after a restart until you press **Disconnect phones**. LAN only. Mac, Windows and Linux. See [Phone Remote](Phone-Remote).

## 1.6.4
- ⏱ **Change style every moved to the top of the style list.** Click the style name: the timer (5 seconds to 6 minutes) is the first thing in the list, with the Auto-cycle switch under it. The ⟳ Auto key's right-click menu is gone; the key just turns auto-cycle on and off. In the detached controls it's at the top of the style list too (Windows and Linux: the **Styles and auto-cycle** section). Mac, Windows and Linux.

## 1.6.3
- 🐧 **AppImage name and update information.** The Linux AppImage is now `Dropocalypse-<version>-x86_64.AppImage` (no "Linux", as the AppImage catalog asks) and embeds `gh-releases-zsync` update information; each release publishes the matching `.zsync` file, so AppImageUpdate and similar tools can update it. The in-app updater accepts both names.
- ⚠️ **One manual step on Linux:** 1.6.2 and older look for the old file name, so their **Update now** can't find 1.6.3. Download 1.6.3 once from the [latest release](https://github.com/allenrobberson/dropocalypse/releases/latest); updates work in one click again after that.

## 1.6.2
- 🖼 **User guide with pictures.** The PDF guide, the README and the wiki now show a preview of all 31 styles and the 9 MilkDrop presets, a demo of each logo layers move (Wave, Explode, Bands, Scatter) and the current Motion menu. The new style, logo layers and MilkDrop previews were recorded in the Mac app with real music. The guide bundled in the downloads is the new one.
- 🔗 Every "PDF guide" link points to the guide on the latest release, the same file as the download list, and that file is kept up to date automatically.

## 1.6.1
- 🎚 **Logo layers sliders.** The single Off/Wave/Explode/Bands/Scatter choice and the Layer jump slider are replaced by four sliders, **Wave**, **Explode**, **Bands** and **Scatter**, each 0 (no movement) to 100 (super wild). They mix: turn up several at once. A move picked in 1.6.0 starts at 50. Mac, Windows and Linux.
- 🧩 **Logo layers move far more.** Moves now scale with the logo's longer side and kick harder, so letters in a wide logo or text item visibly fly apart (in 1.6.0 they moved only a few pixels). At high values Explode also fires on softer beats and Wave flips the shapes.
- 🎞 **README previews** for the five new styles and the MilkDrop presets, recorded in the Mac app; `scripts/make-style-previews.sh` and a **README previews** workflow can record them from the Linux app.

## 1.6.0
- 🌀 **MilkDrop presets, through projectM.** Nine classic presets are built in as styles 32 to 40: Acid Mandala, Flame Face, Mind Blob, Geiss Lightning, Dark Galaxy, Hypraxis, Planar Travel, Box of Tricks and Lorenz Chaser. They crossfade like every other style. The open-source [projectM](https://github.com/projectM-visualizer/projectm) engine (LGPL) ships beside the app and is loaded at run time. Mac, Windows and Linux.
- 📂 **Your own MilkDrop folder.** In the style list, under **Your MilkDrop presets**, choose a folder of `.milk` files (subfolders too, up to 20,000 presets). Search them, rescan, open or remove the folder. A `Textures` folder next to it is used for presets that need pictures. Your own presets stay out of auto-cycle unless you include them. The 9 bundled presets can be downloaded as a zip from the [milkdrop folder](https://github.com/allenrobberson/dropocalypse/tree/main/milkdrop).
- 🎨 **Five new styles** (27 to 31): **Monstercat Bars**, **Lo-fi Chill**, **Glitch VHS** (tape tears, colour fringes, scanlines and grain on the beat), **Liquid Chrome** (flowing polished metal) and **Kinetic Text** (rows of your first logo or text item sliding across, the beat lighting a row).
- 🧩 **Logo layers.** Logos are split into their separate shapes, which jump on the beat in four ways: **Wave**, **Explode**, **Bands** and **Scatter**, in the **Motion** menu; off by default.

## 1.5.3
- 📊 **Mirror Equalizer fills the screen.** The bars grow nearly twice as tall, reaching almost the top and bottom edges at full volume (capped just short so they're never cut off). Mac, Windows and Linux.

## 1.5.2
- ⚡ **Mac: faster drawing.** Less work per frame on the CPU and the graphics card: no throwaway lists or repeated colour and trig maths in the styles, the audio analysis uses the Mac's fast vector maths, logo trails are drawn in the main pass instead of a second one, and the screen pass uses 16-bit colour maths. The picture is unchanged.
- 🛠️ **Mac: steadier waveforms.** The wave and spectrum samples are copied into each frame's own commands, so a frame still being drawn can never pick up the next frame's samples.

## 1.5.1
- 🎨 **Mac: the style list uses the 3D menu look**, like every other menu.
- 🧹 **Mac: the detached controls window** no longer repeats each menu's title under its section bar.

## 1.5.0
- 🎛️ **New 3D toolbar and menus.** Raised keys, mixer-style faders with a value display, on/off switches and segmented keys, on Mac, Windows and Linux, in the drop-downs and the detached controls window. Every key has the same height and label line, pressed or not.
- 🔤 **Letters on small screens.** When the full names don't fit, the menus show **L M A V** and **S U ?**, with the name on hover and as the title of the open menu. **Detach** always shows its full name.
- 🧭 **New layout.** Left: ‹ style ›, the **Auto** key (green while on; right-click for its timer), Logo, Motion, Audio, Look and Record. Right: Detach, Screen, Updates and Keys. The two logo buttons are now one **Logo** menu, and full screen moved into the **Screen** menu (**F** still works).

## 1.4.0
- 🏟️ **New style: Main Stage** (style 26). The view from an arena floor: truss columns run back to a stage of glowing LED frames, and fans of moving-head beams meet overhead like a cathedral ceiling, blooming open on every kick from the front pair back. Lasers spray from the stage on the beat (more beams when the hi-hats are busy) and scan over the crowd during the laser cue, blinders flash, and a crowd with phones up bounces to the bass. The lighting changes look every 8 beats: amber, teal, lavender lasers and deep blue.
- 🆕 **What's New window.** The first time Dropocalypse starts after an update, it shows what changed in plain words. Open it again any time from the **Updates** menu (on Mac, also from the Dropocalypse menu).

## 1.3.2
- ✨ **Neon glow icon.** Richer colours and a soft glow on every platform. The smallest sizes (32 px and below) skip the glow so they stay crisp.
- 🛠️ **Safer Mac updates.** If the new version can't be copied into place, the updater now always keeps your current version instead of risking a half-installed app.
- 🔁 **Auto-cycle fix (Mac).** Style cycling handles an out-of-range position safely, so it can't get stuck or crash.

## 1.3.1
- 💧 **New app icon.** The drop with its rainbow bars, now on a transparent background with a crisp outline, on the Mac Dock, the Windows taskbar and Start menu, and Linux app launchers. Small sizes use fewer, bolder bars so the icon stays sharp.

## 1.3.0
- 🖼🖼 **Up to 4 logos at once.** Add a headliner, support acts or sponsors. In landscape they sit side by side; in **Portrait** they stack top to bottom. Each one reacts to the same beat with its own small offset in timing and direction, so they don't move like clones.
- 🔤 **Text items.** Add a DJ name, a night or a hashtag as text: pick **Bold**, **Heavy**, **Serif** or **Mono** and one of six colors. Text gets a dark outline so it reads over bright visuals, and it glows, tints and trails like a logo.
- The **Logo menu** lists every item, with **Replace…**, move left/right (up/down in Portrait) and **Remove**. Type and style text in the **Logo** panel (or the detached controls window). Drop several images on the window to add them all. Your current logo becomes item 1.

## 1.2.12
- 🐧 **Dropocalypse for Linux.** A new AppImage download (one file, nothing to install) for Ubuntu, Debian, Fedora, Mint, Arch and other 64-bit distributions, plus a plain .tar.gz. Same 25 styles, logo motion, two-screen mode, recording and one-click updates as Mac and Windows. By default it listens to **what the computer is playing**; works with X11 or Wayland and PulseAudio or PipeWire. Recording needs ffmpeg.

## 1.2.11
- ⚡ **Lower CPU, same picture.** The simple waveform styles (tunnel, lines, bars, dots, Lissajous) are drawn on the GPU. The app sleeps while its window is minimized or covered, and it skips the toolbar work while the toolbar is hidden. **Look → Frame rate** stays on **Display** (the monitor's refresh). Choose **60** or **30** to use less CPU. While the toolbar is showing, the status line includes a frame time such as **6.2 ms**.

## 1.2.10
- 🪟 **Windows: Update now leaves one copy running.** The old Dropocalypse closes before the new version starts, so you no longer end up with two windows. Opening the app again while it is already running brings that window forward.

## 1.2.9
- 🪟 **Windows: other apps keep playing.** System audio is shared-mode loopback only. Dropocalypse no longer opens a silent playback stream or changes the output's period, so Windows Media Player and other apps can play while it is open. The status line shows a buffer of about 10 ms.

## 1.2.8
- 🔮 **Full Kaleidoscope** (style 25), on Mac and Windows: a mandala that fills the frame. Strong 4-way mirroring that sometimes tightens into an 8-way radial pattern, in saturated neon cyan, magenta, electric blue, gold and acid green. Bass zooms, pulses and turns it; mids and highs change the color and detail. It is in the style list and in auto-cycle, and the logo still sits on top.
- 📱 **Frame** in the Look panel (toolbar and the detached controls): **Landscape** fills the window, as before. **Portrait** centers a 9:16 frame, including in full screen on a landscape display, and recordings match it: 720×1280, 1080×1920 or 2160×3840. The choice is saved. It can't be changed while a recording is in progress.

## 1.2.7
- 🔏 **Update now** still checks the release's SHA-256 checksum, and it now checks the download's code signature before replacing the app. On Mac the new app must be validly signed with the same Developer ID team as the copy you're running, and macOS Gatekeeper must accept it. On Windows that signature check turns on once the copy you're running is itself code-signed; unsigned builds keep updating after the checksum matches.
- If a check fails, Dropocalypse shows the reason in the **Updates** menu and leaves the current version in place. Use **Download page** in that same menu, or try again later.
- Automatic checks, **Check now** and **Update now** are in the **Updates** menu in the toolbar and in the detached controls window (not in the Look panel).
- 🪟 A **Microsoft Store** edition. The Store installs its updates, so that copy has no GitHub updater and no **Update now**. The portable zip on the Releases page is the edition that updates from GitHub.

## 1.2.6
- 📸 The printable User Guide now has screenshots of the toolbar, the Motion, Audio and recording panels, the style list and the detached controls window.
- The guide shows its version number on the cover and every page, and its "What's new" lists just the two latest releases.

## 1.2.5
- 📖 Refreshed README, wiki and User Guide: signed Mac app (no more "Open Anyway"), two screens, recording, the Updates menu and new troubleshooting tips.

## 1.2.4
- ⏱ Auto-cycle can now hold each style for up to 6 minutes (360 seconds), up from 2 minutes.

## 1.2.3
- 🖥 Mac: in full screen on a MacBook with a camera notch, the toolbar now sits just below the notch so no buttons hide behind it. The visuals still fill the whole screen.

## 1.2.2
- 🛠 Mac: fixed the stutter in the first few minutes after opening the app. Audio-system change notices no longer rebuild the audio engine on the drawing thread, so the visuals stay smooth from the start.

## 1.2.1
- ⬇ A dedicated **Updates** menu, always in the toolbar and in the detached controls window (moved out of the Look panel). It turns pink when a new version is out.
- 🔴 The **Record** button is grey until you record, and red only while recording.
- 🎞 Smoother: the Mac version presents frames the fast way again (recording now draws its own copy of the picture), and recordings use an exact 60/30 fps timeline.

## 1.2.0
- 🔴 Record the visuals and the music to an MP4 video (H.264 + AAC) with the **Record** / **Stop** button or **R**. The toolbar is never in the video.
- Choose 720p60, 1080p60 or 4K30, and where recordings are saved (Movies / Videos by default, or any folder).
- In the toolbar and the detached controls window, on Mac and Windows. "Saved …" messages appear in the controls window when it's detached, so the audience doesn't see them.

## 1.1.0
- 🖥️🖥️ Detachable controls: **Detach** (or **D**) moves the toolbar into its own window with every control stacked top to bottom, so it can stay on the main screen while the visuals play full screen on another display. **Attach** or closing the window puts it back; the choice is remembered (Mac and Windows).
- 📺 Screen picker: send the visuals full screen to any connected display in one click.
- Mac: the menu bar and Dock stay usable when the visuals are full screen on a second display. Windows: full screen stays exact when moving between displays with different scaling.

## 1.0.1
- 🎨 New app icon (Mac and Windows).
- 🔏 Mac download signed with Developer ID and notarized by Apple: no more "unidentified developer" warning.
- 🍎 Mac App Store edition (sandboxed, updates through the App Store) built and uploaded automatically.

## 1.0.0
- 🚀 **One-click updates:** **Update now** downloads the new version, verifies it against the release's SHA-256 checksums, installs it over the old one and reopens (Mac and Windows). Releases now include `SHA256SUMS.txt`.

## 0.9.2
- ⚡ **Faster reactions:** the logo's squash, bounce, slide and wobble now hit on the frame the beat is detected; Mac audio buffers halved to ~2.7 ms; Windows *System audio* delivered in ~3 ms chunks instead of 10 ms (low-latency helper stream).

## 0.9.1
- 🧪 Rebuild to test update notifications.

## 0.9.0
- 🔔 **Update notifications:** a daily check for new versions, with an **Update available** button in the toolbar (**Download** or **Ignore for 24 hours**) (Look panel: on/off and **Check now**; Mac: **Check for Updates…** menu item).

## 0.8.0
- 🧊 New **Tesseract** style (24): a glowing neon 4D hypercube rotating through the fourth dimension, spinning harder on every beat.

## 0.7.0
- ☑️ **Style list with checkboxes**: choose which styles auto-cycle rotates through (All / None, saved between launches).
- 🌇 **Outrun Grid**: the horizon spectrum meter now runs the full width of the screen in sunset colors, with a reflection on the floor.

## 0.6.0
- 🌈 Three new styles: **Mirror Equalizer**, **LED Meter** and **Rainbow Peaks** (23 in total).
- 🌅 **Outrun Grid**: the sun is smooth instead of stair-stepped.

## 0.5.1
- 📖 "What's new" sections in the README and PDF guide.

## 0.5.0
- 🎧 **Mac: listen to Spotify or any app** directly, or all Mac audio, with no mic (macOS 14.2+, Core Audio process taps). The Audio panel's source picker became a drop-down of open apps.

## 0.4.4
- 📖 Documentation updates for full screen, Pulsar Ridges and Discussions.

## 0.4.3
- 🖥 **Mac full screen covers every pixel**, including beside the MacBook notch, with the menu bar and Dock hidden. Esc exits full screen.

## 0.4.2
- 〰️ **Pulsar Ridges** stretch edge to edge.
- ❤️ GitHub Sponsors button and support section.

## 0.4.1
- 📄 A printable, full-color **PDF user guide** in every download.

## 0.4.0
- ✨ **10 classic-favorite styles**: Bass Ring, Neon Equalizer, Pulsar Ridges, Outrun Grid, Hyperspace, Particle Storm, Lightning Storm, Digital Rain, Lava Lamp and Inferno (20 in total).

## 0.3.0
- 🪟 **Portable Windows version**: no install and no admin rights, with system-audio capture.

## 0.2.0
- 🔥 Renamed to **Dropocalypse**, with a full user guide in the README.

## 0.1.1
- 🎯 Tunnel, Starburst, Kaleido Bloom, Liquid Plasma and Vortex now burst from the exact center (no hollow circle).

## 0.1.0
- 🎉 First release for Mac: 10 Winamp/MilkDrop-style styles, a bass-reactive logo (pulse, squash, bounce, slide, wobble), an auto-hiding top toolbar and low-latency audio.
