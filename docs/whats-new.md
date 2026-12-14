# What's new

<!--
This file is shown inside the app, in the "What's New" window that opens once after an update.
Write for people who aren't technical: short, friendly bullets, no file names or code.

- Newest version first. Each "## x.y.z" heading is one version; each "- " line is one bullet.
- **Bold** works. Nothing else (no links, no emoji, no headings inside a version).
- After editing, run: python3 scripts/make-whats-new.py
  That rewrites Sources/Dropocalypse/WhatsNewNotes.swift and windows/src/whats_new_notes.h.
  CI fails if you forget, and the release fails if the version being released has no section here.
-->

## 1.10.0
- **New style: Contour Tunnel.** A tunnel of warped, outlined bands in bright, bold colors, stacked like paper cut-outs with soft shadows. It flies forward and twists the whole time.
- **It dances to everything but the bass.** Vocals, synths, snares, claps and hi-hats bend the walls, add ripples, speed it up and change its colors. Your logo still bounces to the bass on top.

## 1.9.2
- **Behind-the-scenes cleanup.** Dropocalypse looks, sounds and works exactly as before. Under the hood, the Windows and Linux versions now share one copy of the code that listens for the beat, which makes future updates faster and safer on every computer.
- **Easier to troubleshoot.** Dropocalypse now keeps a short log of what it did, such as which audio it is listening to or why a recording couldn't start. If something goes wrong, the log helps track it down.

## 1.9.1
- **New license, same free app.** Dropocalypse is still free to use, change and share, including at paid gigs, venues and streams. What's new is that selling it, or building it into a paid or ad-supported product, now needs permission. Versions up to 1.9.0 stay under the old MIT license.
- **License and credits in the app.** On Mac, open the Dropocalypse menu and choose License and Third-Party Notices. On Windows and Linux they're at the bottom of the Updates menu.

## 1.9.0
- **Animated GIF logos.** Add a GIF as a logo or a corner logo and it plays on its own loop, using the GIF's own timing. Add them on the computer: Add Logo, Replace or drag and drop.
- **Transparent backgrounds for GIFs.** A GIF with a solid background gets the usual offer to make it transparent, and every frame loses the same color, so nothing flickers. It stays transparent after a restart.
- **Too-large GIFs are refused with a clear message.** Up to 32 MB and 400 frames (fewer for very big GIFs: the message says how many fit).

## 1.8.4
- **Maintenance update.** No changes to how the app works. The Microsoft Store page now shows which version is live and the notes for the last three updates.

## 1.8.3
- **The menu bar and toolbar hide again in full screen (Mac).** 1.8.2 kept bringing them back every so often. The screen still stays on in full screen.

## 1.8.2
- **The screen stays on in full screen (Mac).** While Dropocalypse is full screen, your Mac won't dim, go to sleep, start the screen saver or lock, so the visuals keep running through a whole set without anyone touching it. Leave full screen and your usual settings come back. You can turn this off in **Look**.

## 1.8.1
- **Faster, smoother visuals.** Kinetic Text, Liquid Chrome, MilkDrop presets and logo overlays now do far less work per frame on Mac, Windows and Linux. Linux also skips drawing the hidden toolbar when it's tucked away, and MilkDrop no longer stalls the graphics pipeline between frames.
- **Zero-wait logo and text editing.** Adding logos or typing text on Mac no longer pauses the visuals, and typing text on Linux no longer reloads fonts from disk on every keystroke. Transparent background removal on Windows and Linux now keeps semi-transparent edges crisp.
- **Steadier recording and audio.** Mac recording uses a lock-free audio ring buffer so sound can't drop out, keeps recording even if the window is hidden, and avoids duplicate work when the encoder is busy. Windows recording cuts video memory copies in half and saves the final frames on Stop; Linux flips video on the graphics card and avoids Stop hangs.
- **Harder, safer phone remote and updates.** The phone remote now uses stronger random pairing codes, handles network checks without stuttering the visuals, and guards against malformed requests. Mac updates check GitHub hosts across redirects and can't deadlock during signature verification.

## 1.8.0
- **Corner logos.** Put a still logo in any corner: your venue, a sponsor, a watermark. Each corner has its own switch, its own picture and its own **Size**, so you can use one corner, two or all four. They don't move with the music, and the gap to the edges stays the same at every size. **Remove background…** makes a plain background transparent. Check **Corner logos** at the bottom of the **Logo** menu to show them and their settings.

## 1.7.0
- **A size for every logo.** Each logo and text item now has its own **Size** slider, right under it in the Logo menu. Make the headliner big and the sponsors small. A bigger one also gets more room next to the others. **Size (all)** still makes them all bigger or smaller together. Works from the phone remote too.

## 1.6.9
- **Bigger logos.** The logo **Size** slider now goes up to 3 times further than before. Wide logos and text-style logos can now fill much more of the screen; every logo still stops at the edges of the screen. Works from the phone remote too.

## 1.6.8
- **Transparent backgrounds on the computer too.** When you add a picture with a plain background (with Add image, drag and drop or Replace), Dropocalypse asks whether to make the background transparent. Say **Yes** to see it on the visuals, then **Use it** or keep the original. You can also clear the inside of letters like O and A.

## 1.6.7
- **Smoother recordings on the Mac.** Recording no longer does its work on the audio system's own thread, so the sound can't stutter or drop while you record.
- **Linux follows your speakers.** Switch between speakers, headphones or HDMI and Dropocalypse follows within a couple of seconds. The device list no longer freezes the window while it loads.
- **More reliable recording and audio.** Stopping a recording on Linux can't get stuck, long pauses (a sleeping laptop) no longer use lots of memory, and on Windows the audio reconnects by itself if the input stops working.
- **Safer updates.** Updates only download from GitHub, and on Windows every part of the app must be replaced before the new version starts. On the Mac, the spectrum bars now match your input's sample rate.

## 1.6.6
- **Add your logo from your phone.** In the phone remote, **Add logo** opens your photos or camera, and the picture shows up in Dropocalypse right away. You can also add text, change its words, font and color, move items around, replace or remove them.
- **Transparent background in one tap.** If your picture has a plain background, the phone offers to remove it and shows you a preview first.
- **More on the phone.** **Logo look**, **Audio** and **Look** are on the phone remote too.

## 1.6.5
- **Phone remote (preview).** Control Dropocalypse from your phone's web browser, with no app to install. Turn on **Phone remote** in the new **Phone** menu (or in the detached controls), press **Show QR code** and scan it with your phone's camera. This first version has the styles, auto-cycle, your MilkDrop presets and the Motion sliders; more is coming.
- **Same Wi-Fi.** Your phone and computer need to be on the same Wi-Fi, or the computer can join your phone's hotspot. Phones you've paired reconnect on their own, even after a restart, until you press **Disconnect**.

## 1.6.4
- **The style timer moved.** **Change style every** (how long each style stays up when auto-cycle is on) is now at the very top of the style list: click the style name in the toolbar. The Auto key just turns auto-cycle on and off.

## 1.6.3
- **Linux AppImage updates.** The AppImage is now named Dropocalypse-<version>-x86_64.AppImage and carries update information, so AppImageUpdate and similar tools can update it. Mac and Windows are unchanged.

## 1.6.2
- **A picture for every style.** The printable PDF guide in each download now shows each of the 31 styles and 9 MilkDrop presets, how each logo layers move looks, and the Motion menu with its Logo layers sliders.

## 1.6.1
- **Logo layers are sliders now.** In the **Motion** menu, **Wave**, **Explode**, **Bands** and **Scatter** each go from 0 (no movement) to 100 (super wild), and you can mix them. If you used logo layers in 1.6.0, your move starts at 50.
- **The shapes really move.** Letters and pieces now fly well apart, even on wide logos and text, where 1.6.0 barely moved them.

## 1.6.0
- **MilkDrop presets.** Nine classic MilkDrop presets are now styles, after the built-in ones: Acid Mandala, Flame Face, Mind Blob, Geiss Lightning, Dark Galaxy, Hypraxis, Planar Travel, Box of Tricks and Lorenz Chaser.
- **Add your own presets.** Open the style list and, under **Your MilkDrop presets**, choose a folder of .milk files. Every preset in it becomes a style you can search for and pick.
- **Five new styles.** **Monstercat Bars**, **Lo-fi Chill** (a snowy night town under the moon), **Glitch VHS** (the picture tears and glitches on the beat), **Liquid Chrome** and **Kinetic Text** (rows of your logo or text sliding across the screen).
- **Logo layers.** In the **Motion** menu, every separate shape in your logo can jump on its own: **Wave**, **Explode**, **Bands** or **Scatter**.

## 1.5.3
- **Taller Mirror Equalizer.** The bars now stretch almost to the top and bottom of the screen when the music is loud.

## 1.5.2
- **Smoother on Mac.** Dropocalypse does less work for every frame it draws, so it uses less of your Mac's power and runs cooler, especially on busy styles like Digital Rain, Inferno and LED Meter. Everything looks the same.

## 1.5.1
- **Style list in 3D (Mac).** Clicking the style name now opens the list in the same 3D style as the other menus.
- **Tidier controls window (Mac).** When the controls are detached, each section no longer repeats its own title.

## 1.5.0
- **A brand-new toolbar.** Every button is now a raised key and every slider a mixer fader, the same on Mac, Windows and Linux.
- **Letters on small screens.** When the window is narrow, each menu shows one letter: **L** Logo, **M** Motion, **A** Audio, **V** Look, **S** Screen, **U** Updates and **?** Keys. Hold the mouse over a letter to see its name. **Detach** always shows the whole word.
- **A few things moved.** Your logos and their size, glow and trails are now in one **Logo** menu. Full screen is in the **Screen** menu (the **F** key still works). Right-click the **Auto** key to choose how long each style stays up.

## 1.4.0
- **New style: Main Stage.** Stand on an arena floor. Fans of stage lights meet overhead like a cathedral ceiling and bloom open on every kick, lasers spray from the stage and sweep over the crowd, and a crowd with phones up bounces to the bass. The lighting changes look every 8 beats.
- **What's New window.** After each update, Dropocalypse shows you what changed, like this. You can open it again any time from the **Updates** menu.

## 1.3.2
- **Neon glow icon.** Richer colours and a soft glow on every platform.
- **Safer Mac updates.** If the new version can't be copied into place, your current version is always kept.
- **Auto-cycle fix (Mac).** Style cycling can no longer get stuck.

## 1.3.1
- **New app icon.** The drop with its rainbow bars, now crisp on the Dock, the taskbar and Linux launchers.

## 1.3.0
- **Up to 4 logos at once.** Add a headliner, support acts or sponsors. Each one reacts to the beat in its own way.
- **Text items.** Add a DJ name, a night or a hashtag as glowing text, in four styles and six colours.
