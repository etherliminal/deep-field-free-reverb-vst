DEEP FIELD 1.3.0
Deep space reverb by EtherLiminal
Windows, 64-bit VST3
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
  DeepField.vst3            The plugin. It is a folder: keep it in one piece.
  README.txt                This file.
  LICENSE.txt               License and disclaimer.
  THIRD-PARTY-NOTICES.txt   Licenses of the open-source parts Deep Field uses.


REQUIREMENTS
------------
  - Windows 10 or 11, 64-bit.
  - A 64-bit host that loads VST3 plugins, such as FL Studio, Ableton Live,
    Reaper, Cubase, Studio One or Bitwig Studio.
  - Graphics drivers with OpenGL 2.0 or later (any PC with current drivers).

Nothing else needs to be installed. Deep Field was developed and tested in
FL Studio. Other VST3 hosts should work, but they have not been tested.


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


HOW TO USE IT
-------------
Deep Field's output is 100% wet: you hear only the reverb. There are two ways
to use it:
  - On a send (aux/return) track. Send your instruments to the track that
    holds Deep Field, then set the amount of reverb with that track's fader.
  - On an instrument's own track. Blend the reverb in with your DAW's
    dry/wet control. In FL Studio, that is the small Mix knob next to the
    effect slot.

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
  - Double-click a knob, or Ctrl+click it, to reset it to its default.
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
  - Light on CPU: a few percent of one core on a modern PC.


TROUBLESHOOTING
---------------
  - Deep Field does not show up: check that the file shown in step 3 of the
    installation is in the right place, then rescan your plugins. Deep Field
    is 64-bit only, so 32-bit hosts cannot load it.
  - Windows will not let you replace the old version: your DAW still has it
    loaded. Close the DAW and try again.
  - The plugin window is black or empty: update your graphics drivers. The
    interface needs OpenGL 2.0 or later.


CREDITS
-------
Deep Field by EtherLiminal. Version 1.3.0, December 2026.
Built with DPF (DISTRHO Plugin Framework), Pugl and NanoVG. The interface
font is Montserrat. See THIRD-PARTY-NOTICES.txt.

VST is a trademark of Steinberg Media Technologies GmbH, registered in Europe
and other countries. All other product names are trademarks of their
respective owners.
