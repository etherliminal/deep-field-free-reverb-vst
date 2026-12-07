DEEP FIELD 1.3.1
Deep space reverb by EtherLiminal
@if windows
Windows, 64-bit VST3
@endif
@if mac
macOS (Apple Silicon and Intel): VST3, Audio Unit and CLAP
@endif
@if linux
Linux, 64-bit (x86_64): VST3, CLAP and LV2
@endif
===============================================================================

EXPERIMENTAL SOFTWARE - USE AT YOUR OWN RISK
Deep Field is experimental and is provided as is, without any warranty.
EtherLiminal is not responsible for any damage to your files or system.
Back up your projects before you use it, and read LICENSE.txt first.

Deep Field is free and open source (MIT License). The source code is at
https://github.com/etherliminal/deep-field-free-reverb-vst


WHAT IT IS
----------
Deep Field is a reverb for vast, slowly moving ambient spaces. It offers decay
times from 1.5 seconds to 2 minutes and a slow swell that makes sound seem to
arrive from far away. It also has an octave shimmer, "twinkle" star glints,
and a Freeze that holds the reverb tail for as long as you like.


WHAT'S IN THE ZIP
-----------------
@if windows
  DeepField.vst3            The plugin. It is a folder: keep it in one piece.
@endif
@if mac
  DeepField.vst3            The VST3 plugin.
  DeepField.component       The Audio Unit (for Logic Pro and GarageBand).
  DeepField.clap            The CLAP plugin.
@endif
@if linux
  DeepField.vst3            The VST3 plugin. It is a folder: keep it in one
                            piece.
  DeepField.clap            The CLAP plugin.
  DeepField.lv2             The LV2 plugin, also a folder.
@endif
  README.txt                This file.
  LICENSE.txt               License and disclaimer.
  THIRD-PARTY-NOTICES.txt   Licenses of the open-source parts Deep Field uses.
@if mac

Each plugin is a bundle, which Finder shows as a single file. You only need
the formats your DAW uses.
@endif
@if linux

You only need the formats your DAW uses.
@endif


REQUIREMENTS
------------
@if windows
  - Windows 10 or 11, 64-bit.
  - A 64-bit host that loads VST3 plugins, such as FL Studio, Ableton Live,
    Reaper, Cubase, Studio One or Bitwig Studio.
  - Graphics drivers with OpenGL 2.0 or later (any PC with current drivers).

Nothing else needs to be installed. Deep Field was developed and tested in
FL Studio. Other VST3 hosts should work, but they have not been tested.
@endif
@if mac
  - macOS 10.15 (Catalina) or newer, on an Apple Silicon or Intel Mac.
  - A host that loads VST3, Audio Unit or CLAP plugins, such as Logic Pro,
    GarageBand, Ableton Live, FL Studio, Reaper or Bitwig Studio.

Nothing else needs to be installed. The Mac version is new: it is built and
checked automatically, but it has not been tried in a DAW yet. If something
goes wrong, please report it on the GitHub page above.
@endif
@if linux
  - A 64-bit (x86_64) Linux with glibc 2.34 or newer: Ubuntu 22.04,
    Debian 12, Fedora 35, RHEL 9 or later, and most other distributions
    from 2022 on.
  - X11 or XWayland, and graphics drivers with OpenGL 2.0 or later.
  - A host that loads VST3, CLAP or LV2 plugins, such as Bitwig Studio,
    Reaper, Ardour, Carla or Qtractor.

Nothing else needs to be installed. The Linux version is new: it is built
and checked automatically, but it has not been tried in a DAW yet. If
something goes wrong, please report it on the GitHub page above.
@endif


@if windows
INSTALLATION (there is no installer: you copy one folder)
---------------------------------------------------------
1. Close your DAW.

2. Unzip the download.

3. Copy the whole DeepField.vst3 folder into this folder:

       C:\Program Files\Common Files\VST3

   Windows will ask for administrator permission. Click Continue.
   Copy the folder itself, not just the file inside it. If the VST3 folder
   does not exist yet, create it.

   When you are done, this file should exist:
   C:\Program Files\Common Files\VST3\DeepField.vst3\Contents\x86_64-win\DeepField.vst3

4. Start your DAW and scan for new plugins.
   - FL Studio: Options > Manage plugins > Find installed plugins.
     Deep Field is listed under EtherLiminal. Tick its star (favorite) so
     it appears in the menu of a mixer effect slot.
   - Most other DAWs scan for new VST3 plugins when they start, or have a
     "rescan plugins" button in their settings.

5. Load Deep Field into an effect (insert) slot on a mixer track.


UPDATING
--------
Close your DAW. Delete the old DeepField.vst3 folder from
C:\Program Files\Common Files\VST3, then copy in the new one. Your projects
keep their Deep Field settings.


UNINSTALLING
------------
Close your DAW and delete this folder:
C:\Program Files\Common Files\VST3\DeepField.vst3
Deep Field installs nothing else: no other files and no registry entries.
@endif
@if mac
INSTALLATION (there is no installer: you copy the plugins)
----------------------------------------------------------
1. Quit your DAW.

2. Unzip the download (double-click it).

3. Copy the plugins you want into these folders:

       DeepField.vst3         ~/Library/Audio/Plug-Ins/VST3
       DeepField.component    ~/Library/Audio/Plug-Ins/Components
       DeepField.clap         ~/Library/Audio/Plug-Ins/CLAP

   To open them in Finder, choose Go > Go to Folder..., type
   ~/Library/Audio/Plug-Ins and press Return. If a folder does not exist
   yet, create it.

4. Allow the plugins to run. Deep Field is not signed by Apple, so macOS
   blocks it until you allow it once. Open Terminal (in Applications >
   Utilities), paste these lines and press Return:

       xattr -dr com.apple.quarantine \
         ~/Library/Audio/Plug-Ins/VST3/DeepField.vst3 \
         ~/Library/Audio/Plug-Ins/Components/DeepField.component \
         ~/Library/Audio/Plug-Ins/CLAP/DeepField.clap

   This removes the "downloaded from the internet" mark from the plugins
   and changes nothing else. If you skipped a format, Terminal reports that
   it cannot find that file; that is fine.
   Without Terminal: start your DAW, and when macOS says Deep Field cannot
   be opened, go to System Settings > Privacy & Security, click Open Anyway
   next to the message about Deep Field, then restart your DAW.

5. Start your DAW and scan for new plugins.
   - Logic Pro and GarageBand find the Audio Unit when they start. Deep
     Field is listed under Audio Units > EtherLiminal.
   - Most other DAWs scan for new plugins when they start, or have a
     "rescan plugins" button in their settings.

6. Load Deep Field into an effect (insert) slot on a mixer track.


UPDATING
--------
Quit your DAW. Delete the old Deep Field plugins from the folders in step 3,
copy in the new ones, then do step 4 again. Your projects keep their Deep
Field settings.


UNINSTALLING
------------
Quit your DAW and delete DeepField.vst3, DeepField.component and
DeepField.clap from the folders in step 3. Deep Field installs nothing else.
@endif
@if linux
INSTALLATION (there is no installer: you copy the plugins)
----------------------------------------------------------
1. Close your DAW.

2. Unzip the download.

3. Copy the plugins you want into these folders in your home folder:

       DeepField.vst3    ~/.vst3
       DeepField.clap    ~/.clap
       DeepField.lv2     ~/.lv2

   Copy the .vst3 and .lv2 folders as a whole. Create a folder if it does
   not exist yet. In a terminal, from the unzipped folder:

       mkdir -p ~/.vst3 ~/.clap ~/.lv2
       cp -r DeepField.vst3 ~/.vst3/
       cp DeepField.clap ~/.clap/
       cp -r DeepField.lv2 ~/.lv2/

   To install for all users, copy them into /usr/lib/vst3, /usr/lib/clap
   and /usr/lib/lv2 instead (as root).

4. Start your DAW and scan for new plugins. Deep Field is listed under
   EtherLiminal.

5. Load Deep Field into an effect (insert) slot on a mixer track.


UPDATING
--------
Close your DAW. Delete the old Deep Field plugins from the folders in step
3, then copy in the new ones. Your projects keep their Deep Field settings.


UNINSTALLING
------------
Close your DAW and delete DeepField.vst3, DeepField.clap and DeepField.lv2
from the folders in step 3. Deep Field installs nothing else.
@endif


HOW TO USE IT
-------------
Deep Field's output is 100% wet: you hear only the reverb. There are two ways
to use it:
  - On a send (aux/return) track. Send your instruments to the track that
    holds Deep Field, then set the amount of reverb with that track's fader.
@if windows mac
  - On an instrument's own track. Blend the reverb in with your DAW's
    dry/wet control. In FL Studio, that is the small Mix knob next to the
    effect slot.
@endif
@if linux
  - On an instrument's own track. Blend the reverb in with your DAW's
    dry/wet control.
@endif

The controls:

  DEPTH      Decay time, from 1.5 seconds to 2 minutes. Deeper also sounds
             farther away.

  BLOOM      How slowly the reverb swells in. Each sound keeps flowing into
             the reverb, louder and louder, for up to 6 seconds (about 1
             second at 40 %), so the reverb blooms long after the note.
             Bloom also adds pre-delay (20 to 300 ms) and softens the first
             reflections, so the sound seems to arrive from far away.

  MOVEMENT   Makes the tail morph and move: its tone colour sweeps, and its
             low, mid and high parts swell, ebb and drift across the stereo
             field, each on its own slow cycle. Low settings drift gently;
             100 % is a strong, constant motion. It never detunes the sound.

  SHIMMER    An octave halo in the tail. The three buttons below it choose
             octave up, octave down, or up plus a sub octave.

  TWINKLE    Star glints: short, pitched sparkles picked out of the tail and
             scattered across the stereo field. The Twinkle panel sets the
             shape of each glint with its four small knobs (the curve above
             them shows it):
               ATTACK     how fast a glint rises, 1 ms to 2 s
               DECAY      how fast it falls to the sustain level, 10 ms to 4 s
               SUSTAIN    the level it holds for a moment (0 = a short ping)
               RELEASE    how long it takes to fade out, 10 ms to 6 s
             and the glints' echoes and tone:
               REVERB     how much of the glints goes back into the reverb
               DELAY      echo time for the glints, 60 ms to 1.5 s
               ECHOES     how strong and how long the echoes are (0 = none)
               CUTOFF     brightness of the glints, 1.2 to 18 kHz
               INTERVAL   the interval the glints are tuned to above the
                          tail: octaves, fifths, fourths or major thirds
                          (always with some octaves mixed in)

  FREEZE     Holds the current reverb tail for as long as it is on, and keeps
             new sound out of it, so you can play over a frozen pad. Sound
             you played just before still blooms into the held tail. Click it
             again and the tail fades out.

The mouse:
  - Drag a knob up or down. Hold Shift for fine adjustment.
  - Or turn the mouse wheel over a knob. Hold Shift for finer steps.
@if windows linux
  - Double-click a knob, or Ctrl+click it, to reset it to its default.
@endif
@if mac
  - Double-click a knob, or Cmd+click it, to reset it to its default.
@endif
  - Click a button to choose it. Click FREEZE to switch it on or off.
Your DAW can automate every control, and every control is saved with your
project.

Starting points:
  - Big ambient wash: Depth 30 to 60 seconds, Bloom 50 to 70, Movement 40
    to 60.
  - Glassy halo: add Shimmer at 30 to 50, with octave up.
  - Frozen pad: play a chord, switch Freeze on, then play over it.
  - Slow bloom: Bloom 80 to 100 and Depth 40 seconds or more. Leave space
    between phrases and the reverb keeps swelling after you stop.
  - Singing glints: Twinkle 30 to 50, Attack around 60 %, Sustain 50 %,
    Release 70 %.


GOOD TO KNOW
------------
  - Long tails and Freeze keep sound going long after you stop playing. Keep
    your monitoring volume at a safe level, especially on headphones.
  - Stereo in, stereo out. No added latency.
  - Tested at sample rates from 44.1 to 192 kHz.
@if windows
  - Light on CPU: a few percent of one core on a modern PC.
@endif
@if mac linux
  - Light on CPU: a few percent of one core on a modern computer.
@endif


TROUBLESHOOTING
---------------
@if windows
  - Deep Field does not show up: check that the file shown in step 3 of the
    installation is in the right place, then rescan your plugins. Deep Field
    is 64-bit only, so 32-bit hosts cannot load it.
  - Windows will not let you replace the old version: your DAW still has it
    loaded. Close the DAW and try again.
  - The plugin window is black or empty: update your graphics drivers. The
    interface needs OpenGL 2.0 or later.
@endif
@if mac
  - macOS says Deep Field "cannot be opened", "is damaged" or "could not be
    verified": do step 4 of the installation, then restart your DAW.
  - Deep Field does not show up: check that the plugins are in the folders
    shown in step 3, then rescan your plugins.
  - Logic Pro does not list it: open Logic Pro > Settings > Plug-in Manager,
    select Deep Field and click "Reset & Rescan Selection".
@endif
@if linux
  - Deep Field does not show up: check that the plugins are in the folders
    shown in step 3, then rescan your plugins. Deep Field is 64-bit (x86_64)
    only.
  - The plugin window is black, empty or does not open: the interface needs
    X11 (XWayland works) and OpenGL 2.0 or later. Check your graphics
    drivers.
@endif


CREDITS
-------
Deep Field by EtherLiminal. Version 1.3.1, December 2026.
Follow EtherLiminal on YouTube: https://www.youtube.com/@etherliminal
and Spotify: https://open.spotify.com/artist/16GgH5ESvGMWz34Mm7M5hu

Built with DPF (DISTRHO Plugin Framework), Pugl and NanoVG. The interface
font is Montserrat. See THIRD-PARTY-NOTICES.txt.

VST is a trademark of Steinberg Media Technologies GmbH, registered in Europe
and other countries. All other product names are trademarks of their
respective owners.
