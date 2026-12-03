<p align="center"><img src="../assets/branding/frost_logo.webp" alt="GP-5 Frost" width="340"></p>

# Frost for Valeton GP-5 — User Guide

Website: [Frost GP-5 Studio](https://freelender.github.io/frost-gp5/)

Frost provides a nine-slot signal chain, amp heads, converted capture models,
cabinet IRs, editable presets, a tuner, and songs/setlist navigation. Once your
sounds and setlist are saved, the pedal works without the website connected.

The release firmware includes **USB audio and Bluetooth MIDI** alongside all
effect, preset and IR changes; see the [build guide](Build%20Firmware.md).
It adds stereo 16-bit recording/playback at 44.1 kHz and BLE MIDI control.
Short device checks cover USB recording/playback and BLE MIDI reception.
USB audio/BLE remains experimental; long-session stability and heavy-chain load
still need qualification. Bluetooth phone-audio streaming is not implemented.

## 1. Get started

Install the supplied firmware using the [Installation Guide](Installation%20Guide.MD). Connect your
guitar and normal audio output, starting with a low output volume. USB is used
by the website for pedal control and file transfers; listen through the pedal's
normal audio output and your headphones, interface, amplifier or powered speaker.

For website editing, use desktop Chrome or Edge. Open the website, connect the
powered GP-5 using a USB data cable, and click **Connect GP-5**. Allow MIDI,
including SysEx messages, when the browser asks. Close other pedal editors or
browser tabs using the device.

**Try the demo** lets you explore the live editor without changing a pedal.

### USB audio and BLE MIDI

Frost enumerates as **GP-5 Open FW** for USB audio and MIDI. Select
44,100 Hz / 16-bit stereo in the computer's recording/playback application.
The recording contains Frost's finished stereo effects output, before the
listening volume. Computer playback is mixed into the pedal outputs after
the effects; it does not feed back into the recording. Leave headroom in
patches: recording clips above digital full scale even with a low volume knob.

Bluetooth advertises as **Frost** with the BLE MIDI service. Connect through
a BLE MIDI client; normal Bluetooth audio pairing is not the MIDI connection.
Use the same CC/program-change mappings as USB. Firmware updates remain USB-only.
In **GLOBAL SETTINGS → SYSTEM → BLUETOOTH**, choose **ON** (default),
**CONTROLLER** or **OFF**. OFF stops advertising, disconnects the BLE MIDI
client and clears queued Bluetooth MIDI; USB MIDI and USB audio continue. ON
resumes advertising without a restart. Leave settings with BACK to save the
choice across restarts. This switch controls BLE MIDI; Bluetooth music playback
from a phone is not implemented in Frost.

**CONTROLLER** is for a Bluetooth footswitch that cannot connect by itself,
such as the original M-VAVE Chocolate: Frost looks for it, connects to it and
takes its MIDI like a USB controller's, with no cable, phone or computer in
between. Switch the Chocolate on near the pedal; its light stops blinking once
Frost has connected. Frost connects again by itself after the controller was
off or out of reach. In this mode Frost does not advertise, so a phone or
computer cannot connect over Bluetooth; choose ON for those. See
[Connect a controller](Midi%20Command.md#connect-a-controller) for the setup
and what has been checked so far.

For DAW monitoring, open **GLOBAL SETTINGS → AUDIO → DIRECT MONITORING**.
Choose **OFF** to hear only the computer's USB playback, including your VST
processing. **ON** (default) mixes the pedal's direct sound with USB playback.
Recording continues in either mode. Leave Global Settings with BACK to save
the preference across restarts; it applies to every preset. Without an open
USB playback stream, the pedal's direct sound remains audible.

Windows DAW/backend compatibility is still under test. WASAPI Exclusive
failures have been reported, and DirectSound can add substantial monitoring
latency. Selecting 44,100 Hz alone does not establish low-latency operation;
verify the full input/VST/output path in your own DAW.

The source utility `tools/probe_media.py --stage STAGE --direct off` (or
`--direct on`) can temporarily override the setting until restart or a menu
edit. It does not save the override.

## 2. Pedal controls

| Control | Normal use |
|---|---|
| PARA turn | Select a block, menu row, preset or song, depending on the screen |
| PARA short press | Open the selection or enter/leave a value edit |
| PARA hold on a home screen | Open Global settings |
| Footswitch tap on a home screen | Bypass the selected block (or toggle assigned effects in CTL mode), advance a preset, or advance a setlist part, depending on the home screen. The block switches when you lift your foot |
| Footswitch tap in a menu | Go back one level (same as **BACK**) |
| Footswitch hold | Open the tuner; Setlist view can instead use Previous Part. With TAP TEMPO → TAP TEMPO ON, on a tempo effect (Chain or Stomp view): a tap sets the tempo and a hold switches the effect on/off |

In parameter menus, turn to select a row, press to edit it, turn to change its
value, then press again to leave the value edit. Use **BACK** or tap the
footswitch to return one level. A parameter value is kept as you turned it;
an unconfirmed TYPE, POSITION, CAB or REMOVE choice is cancelled. In Global
settings the footswitch leaves a value edit, and from the settings list it
saves and returns home like **BACK**. Use the effect’s **ACTIVE** row to switch it on/off from this menu, or use
the footswitch on its home screen. ACTIVE edits apply as you turn PARA; press
again to leave the edit. Save the preset to keep the on/off state.
Some effects have their own momentary footswitch behavior on home screens.

<table><tr>
<td align="center"><img src="../assets/docs/pedal-parameters.png" alt="PARA press: the block's parameters" width="330"><br><sub>PARA press: the block's parameters</sub></td>
<td align="center"><img src="../assets/docs/pedal-value.png" alt="Press again: edit the value (blue)" width="330"><br><sub>Press again: edit the value (blue)</sub></td>
</tr></table>

### Control several effects with CTL

In GLOBAL SETTINGS → DISPLAY → **FOOTSWITCH**, choose **SELECTED** (default)
or **CTL**. SELECTED keeps the usual selected-block footswitch behavior.
CTL lets a Chain/Stomp footswitch tap toggle several effects in the current patch.

Open each effect with PARA, select **CTL**, press to edit, choose **ENABLE**
or **DISABLE**, and press to confirm. Every effect starts with CTL **DISABLE**,
including effects in older presets. Save the preset to keep its assignments.
Assignments stay with a block when reordered; a replacement effect starts disabled.

In CTL mode, a short tap toggles each assigned effect from its current state:
on becomes off, and off becomes on. For example, an enabled drive and bypassed
delay exchange states together; another tap restores them. Unassigned effects
keep their state. An empty CTL group does nothing. Loading a preset restores
its saved on/off states and assignments. The footswitch light is on when any
assigned effect is on.

CTL takes priority over footswitch tap tempo and the selected effect's
momentary footswitch modes on Chain/Stomp. A hold opens the tuner without
toggling the group. Preset and Setlist screens keep their navigation gestures,
and the footswitch still goes back in menus. MIDI tempo controls remain available.

### Tap tempo with the footswitch

Tap tempo is **off** by default: the footswitch then works as described above.
Turn it on in GLOBAL SETTINGS → TAP TEMPO → **TAP TEMPO**. That menu also holds
TAP NOTE, TAP TARGET and TEMPO LIGHT (see [section 8](#8-global-settings-and-tuner)).

Tempo effects are the delays (DIGI, BBD, DELAY, TAPE) and the modulation
effects with a rate in Hz (for example TREM, H-TREM, VIBE, WARM, PHASE). With
one of them selected on the Chain or Stomp screen:

- **Tap** the footswitch on the beat. The first tap opens the **TAP TEMPO**
  popup with the effect's current tempo in BPM and time in ms; from the second
  tap on it shows the tapped tempo. Taps never switch the effect. The popup
  closes 2.5 seconds after the last tap.
- **Press and hold** the footswitch (about half a second) to switch the effect
  on or off. On a tempo effect the hold does not open the tuner.

<p align="center"><img src="../assets/docs/pedal-tap-tempo.png" alt="TAP TEMPO popup: four taps at 120 BPM set a 500 ms delay" width="330"><br><sub>TAP TEMPO popup: four taps at 120 BPM set a 500 ms delay</sub></p>

The tempo is the average of your last taps (30–300 BPM); a very different tap
starts a new average, and a pause over 2 seconds starts over. GLOBAL SETTINGS
→ TAP TEMPO → **TAP NOTE** chooses what a delay repeats on: a quarter note, a
dotted eighth or an eighth. Modulation runs one cycle per that note. Values
outside an effect's range are clamped (BBD reaches at most 300 ms). The tapped
value is a normal edit: save the preset to keep it.

**TAP TARGET** chooses which effects a tap sets:

- **SELECTED** (default): only the selected effect.
- **GLOBAL**: every tempo effect in the chain at once, for example a delay
  and a tremolo together. The popup then reads **GLOBAL TAP TEMPO**.

<p align="center"><img src="../assets/docs/pedal-tap-tempo-global.png" alt="GLOBAL TAP TEMPO popup: 120 BPM sets every tempo effect" width="330"><br><sub>GLOBAL TAP TEMPO popup: 120 BPM sets every tempo effect</sub></p>

In both modes you tap with a tempo effect selected, and a hold switches only
the selected effect on or off. With a non-tempo block selected, the footswitch
works as usual. A MIDI controller can also tap the global tempo; see
[Tap tempo and MIDI Clock](Midi%20Command.md#tap-tempo-and-midi-clock).

While a tempo effect is on, the footswitch light flashes **yellow** on the
beat: on its usual mint colour, or on blue while the TAP TEMPO popup is open. An
effect that is off stays dim red. GLOBAL SETTINGS → TAP TEMPO → **TEMPO LIGHT**
turns the flashing off. On any other effect the footswitch works as usual (a
press switches it, a hold opens the tuner); select a non-tempo block first to
open the tuner.
DIGI with FOOT=HOLD and WARBLE with MODE=UNLATCH keep their own footswitch
behavior.

### Choose a home screen

Hold PARA on a home screen, open **DISPLAY**, select **HOME SCREEN**, press,
choose a view, then press again. Go back to GLOBAL SETTINGS and choose **BACK**
to save and return.

| Home screen | PARA turn | Footswitch tap |
|---|---|---|
| CHAIN | Select an effect block | Toggle the selected block |
| STOMP | Select an effect; show it prominently | Toggle the selected block |
| PRESET | Load previous/next stored preset | Load next stored preset; wraps at the end |
| SETLIST | Select previous/next song and load its first part | Advance to the next part |

<table><tr>
<td align="center"><img src="../assets/docs/pedal-chain.png" alt="CHAIN" width="330"><br><sub>CHAIN: filled blocks are on, outlined blocks are bypassed</sub></td>
<td align="center"><img src="../assets/docs/pedal-stomp.png" alt="STOMP" width="330"><br><sub>STOMP: the selected block, large</sub></td>
</tr><tr>
<td align="center"><img src="../assets/docs/pedal-preset-home.png" alt="PRESET" width="330"><br><sub>PRESET: number and name (* = edited)</sub></td>
<td align="center"><img src="../assets/docs/pedal-setlist-home.png" alt="SETLIST" width="330"><br><sub>SETLIST: setlist, song, part and its preset</sub></td>
</tr></table>

From CHAIN or STOMP, press PARA to open the selected effect's parameters.
From PRESET or SETLIST, press PARA to open the chain for editing. These views
return from the chain to the selected home screen after about 15 seconds idle.

## 3. Build and edit a sound

The signal runs from input through slots 1–9 to output. Empty slots do not
process the sound. One typical electric-guitar chain is:

**Compressor → Overdrive → Amp head → IR → Delay → Reverb**

On the pedal, select a block and press PARA. Use **TYPE** to choose its effect,
**POSITION** to move it in the signal order, and **REMOVE** to clear it after
confirmation. Effect parameter rows control its sound.

On the website, open **Editor**, select a block, and use its inspector to
change the effect, bypass state and available parameters. **Replace effect**
opens the Effects library; an empty block shows **Add Effect**. Changes affect
the sound immediately, but they are **not saved to a preset** until you use
**Save to pedal** in the Editor or save on the pedal itself. Selecting another
preset or switching off discards unsaved edits. The selector above the chain
shows the current preset; its arrows load the previous/next saved preset,
and clicking its name opens preset search.

<p align="center"><img src="../assets/docs/website-live-editor.webp" alt="Editor with preset selector, six-block chain, named NAM dropdown and right-aligned Replace effect button" width="760"><br><sub>Website Editor (local documentation demo with synthetic names)</sub></p>

There are nine slots, but processing capacity depends on the effects chosen.
An amp with several lighter effects fits; nine heavy effects together do not,
and long nine-block chains are still being checked on the pedal. A second amp
or a chain over the limit is refused. If a chain overloads, simplify it or
select a lighter preset.

Effects also share a fixed amount of effect memory on the audio processor.
Most chains fit, but several of the largest effects together (NAM capture,
OBSESS, OCTAVE, an amp head, ENVWAH, MOUSE) may not. The pedal then refuses the change
and shows **CHAIN TOO BIG**: the previous chain keeps playing, and a preset
that does not fit is not loaded. Replace one of the larger effects.

The pedal also estimates the processing load of a chain before it plays, from
costs measured for each effect while playing guitar. A chain estimated above
about 83% of the DSP is refused with **DSP LIMIT**, so it does not overload,
crackle or mute. The rest is kept for the work around the effects and for
knob edits: on a fuller chain, turning a knob could make the cabinet IR drop out. The heaviest effects are OCTAVE (about 52% on its own), NAM
capture (about 28% at 2X), the UK-800, CALI and BROWN heads (about 29%) and the
reverbs (REVERB 25%, SPRING 24%). SPACE depends on its MODE: ROOM and HALL
about 15%, PLATE 19%, MOD 25% and SHIMMER 33%. Changing SPACE to a costlier
MODE on a full chain is refused with DSP LIMIT and the old mode keeps
playing. NAM's QUALITY works the same way: LITE costs about 14%, and
switching back to 2X on a full chain is refused. Both refusals appear as a popup for about 2.5 seconds.

### Delay and reverb tails

DIGI, BBD, TAPE, PING, SPACE and SPRING have a **TAIL** setting (OFF by default):

- **TAIL OFF:** switching the effect off fades it out within a few
  milliseconds. While it is off it uses no DSP, and when you switch it on
  again it starts fresh, without echoes of what you played meanwhile.
- **TAIL ON:** switching the effect off stops feeding it your playing, but the
  echoes or reverb already in it keep ringing out naturally. Once the tail has
  died away, the effect rests and uses no DSP.

TAIL is saved with the preset. The generic DELAY and REVERB behave as TAIL OFF.
On a preset change, tails are cut and the output fades through a silent gap.

### Stereo and the ping-pong delay

The GP-5 has a stereo output. With **GLOBAL SETTINGS → AUDIO → OUTPUT MODE**
set to **STEREO**, the **PING** delay bounces its echoes between the left and
right outputs; **WIDTH** sets how far (0 = the same echoes on both sides).
Everything else in the chain stays mono, so stereo costs no extra DSP until a
stereo effect plays.

- With OUTPUT MODE **MONO**, PING is an ordinary delay with every echo at full
  level, so it sounds right through a single amp or speaker.
- Put PING near the end of the chain, after the amp and cab. Delays, reverbs
  and modulation may follow it and keep the stereo spread. If an amp, drive,
  cab, pitch or dynamics block comes after PING, it plays mono (the stereo
  echoes would skip that block otherwise); move PING after it to get stereo.
- PING's TIME is the time between echoes, up to 400 ms: each side repeats at
  twice that. (DIGI and TAPE go up to 800 ms; they share the same delay memory.)

### Read the DSP meter

The DSP percentage on the Chain screen shows a **recent peak**, rather than
an average. It updates every 2.5 seconds. A preset change includes loading,
resetting effect histories and fading between sounds, so a brief switching
spike can remain on the meter for several seconds. Repeated preset changes
can keep that peak visible even when the settled presets run below 100%.

Above 100% means at least one measured audio block exceeded its processing
budget. Let the preset settle before judging its normal load. A brief high
reading alone does not mean the preset stays overloaded, but clicks or short
noise during the change are still switching issues worth reporting. If the
reading stays high while playing one preset, simplify the chain and report
the preset and effects used. Include whether the noise happens only during
switching or continues afterwards.

## 4. Amp heads and capture models

The algorithmic amp heads are Frost's own models, inspired by these familiar
amp styles (trademarks of their owners; see the notice in the [Effects list](Effects%20list.md)):

- US-DLX: Fender '65 Deluxe Reverb
- US-DBL: Fender Twin Reverb
- CHIME: Vox AC30 Top Boost
- JAZZ: Roland JC-120
- UK-800: Marshall JCM 800
- CALI: Mesa/Boogie Dual Rectifier
- BROWN: EVH 5150
- SL-100: Soldano SLO-100

### SL-100 channels

SL-100 has three channels on its **MODE** control:

- **CLEAN:** one gain stage, open and glassy; stays clean at moderate GAIN.
- **CRUNCH:** two stages, mid-forward rock crunch.
- **LEAD:** three cascaded stages with a tight low end, for singing leads.
- **CLEAN BRT / CRUNCH BRT:** the same channels with the bright cap on, a
  treble lift that is strongest at low GAIN and fades as GAIN rises (as on
  the real amp; LEAD has none).

At the default settings LEAD and CRUNCH play about as loud as UK-800 and
CLEAN about 2 dB quieter, so switching channels in a preset needs little
LEVEL change. The power amp's low-end resonance is set per channel: more
thump on LEAD, less on CLEAN. Add an IR block after it, as with every head.

### Single coils and humbuckers

The factory presets and amp voicings are balanced for a medium-output guitar.
Single-coil pickups put out less signal, so high-gain amps (UK-800, CALI,
BROWN, SL-100 LEAD) and drives sound cleaner and thinner, and clean patches quieter.
Humbuckers put out more, so cleans break up sooner.

The high-gain heads cut deep bass before their gain stages and restore it
afterwards, like the amps that inspired them, so neck pickups stay tight on
power chords and triads. If a neck pickup still sounds woolly, lower BASS on
the amp rather than INPUT GAIN on every preset.

Match your guitar once with GLOBAL SETTINGS → AUDIO → **INPUT GAIN**, rather
than raising GAIN on every preset:

| Guitar | Try INPUT GAIN |
|---|---|
| Vintage-style single coils (Strat, Tele) | +3 dB; up to +6 dB for cleans and drives |
| Hot single coils, P-90s | 0 to +3 dB |
| Medium humbuckers | 0 dB |
| High-output or active humbuckers | -3 to -6 dB |

A quick check: on the Deluxe Clean preset, a hard strum should just begin to
break up.
INPUT GAIN affects every preset and is saved with your global settings.

These are **amp heads only**. Use a separate IR block for the cabinet when
listening through headphones, an audio interface or a full-range speaker.
With a physical guitar cabinet, choose whether to bypass the IR for your setup.

Drive/gain affects distortion; master and level affect the amp's response and
output balance. As a starting point for a newly added US-DLX or CHIME block,
MASTER 60 and LEVEL 57 are the current defaults. High-gain models may need
different levels. Match sounds by listening rather than copying knob values.

The block labelled **NAM** uses Frost FCM capture models. Frost converts
supported NAM A2 captures into approximations; it does not run native NAM.
BASS, MIDDLE and TREBLE adjust the model output by -12 to +12 dB, with
0 dB neutral. They are saved per preset and do not change the capture file.
**QUALITY** chooses how the capture is computed. **2X** (default) runs the
model's saturation at twice the sample rate with anti-alias filters. **LITE**
runs it at the normal rate without those filters: it costs about half the
DSP, so a long chain with NAM fits more easily. High notes played with a lot
of gain can sound slightly harsher in LITE; most playing sounds the same.
Switching QUALITY makes a short click, so set it before the gig rather than
while playing. Switching back to 2X on a full chain is refused with DSP LIMIT.
A NAM block added to a chain with no room for 2X starts in LITE.

### Wah with an expression pedal

**WAH** (MODULATION) is a foot-controlled wah in the style of the classic
inductor wah pedals. **PEDAL** sets its position from heel (0, about 350 Hz)
to toe (100, about 2.2 kHz), **Q** its resonance (50 is the classic setting),
**LEVEL** the output (50 = unity). With **EXP ON** an expression pedal on MIDI
CC 11 moves it, for example one plugged into an M-VAVE Chocolate Plus; see
[MIDI commands](Midi%20Command.md#expression-pedal-and-wah). With EXP OFF,
or before the pedal has moved, PEDAL holds it in place.

### Add a capture model

1. Open **NAMs & IRs → Amp models → Add model** on the website.
2. Choose a supported `.nam` capture or a ready-made `.fcm` file.
3. For a NAM conversion, optionally choose the recommended training `input.wav`
   described on the page. Click **Convert** and allow a few minutes.
4. Choose a name and MODEL number, then click **Write to pedal** and confirm.
5. Choose **Use in this block** when offered, or select the model by name in
   the Editor's NAM **MODEL** dropdown. Save the preset on the website or pedal.

MODEL 00 is built in; MODEL 01–63 are user model positions. Conversion quality
depends on the capture. Replacing a model number changes all presets using it.

To rename a stored capture, find it in **NAMs & IRs → Amp models**, click
**Rename**, edit the prefilled name (up to 15 characters), and choose **Save**
or **Cancel**. Renaming keeps its MODEL number and audio data, so existing
presets keep using it. **Add a model…** in the Editor's MODEL dropdown opens
the import form directly.

## 5. Cabinet IRs

An IR adds the frequency response of a captured cabinet/microphone setup. It
does not replace an amp head. Place IR after the amp for a typical direct tone.

- **CAB 00:** the built-in cabinet. Release firmware uses "Cookie Monster"
  from the Jesters Brutal Pack (CC0, credited in THIRD_PARTY_NOTICES.md);
  custom source builds may use a different cabinet or the synthetic diagnostic FIR.
- **CAB 01–42:** custom cabinets written from the website (nine-slot firmware;
  the six-slot versions had 01–63).
- **VOL 80:** default for a newly added IR block; adjust by ear for your chain.
- **LOW CUT:** removes low end below the set frequency (12 dB/octave),
  10–400 Hz. **0 HZ** is off (the default).
- **HIGH CUT:** removes treble above the set frequency (12 dB/octave),
  1,000–19,750 Hz. **20000 HZ** is off (the default).

Presets saved before these controls existed load with both cuts off and sound
unchanged. LOW CUT and HIGH CUT act on the cabinet sound before VOL and the
bypass fade.

### Add and select a cabinet

1. Open **NAMs & IRs → Cabinet IRs → Add cabinet** and choose a cabinet
   `.wav` file.
2. Choose a name and CAB number, then **Write to pedal** and confirm.
3. Choose **Use in this block** when offered, or open the IR block in the
   Editor and select its name in **CAB**. On the pedal, select its CAB number.
   Uploading a file alone does not select it in the active chain.
4. Save the preset on the website or pedal to retain the CAB selection and IR settings.

The cabinet list also offers **Rename**: edit its prefilled name and choose
**Save** or **Cancel**. This preserves its CAB number, audio data and preset
references. **Add a cabinet…** in the Editor's CAB dropdown opens the import
form directly. Names are limited to 15 characters.

The website converts supported WAV files to a mono, 44.1 kHz, 512-tap response.
Long reverberation tails are not retained as a full room impulse response.
Replacing a CAB number changes every preset referencing it. If a referenced
custom cabinet is missing, Frost uses the built-in cabinet until it is replaced.

Preset recall uses the compact fast transaction even when custom IRs differ.
Matching controller/DSP builds fade the final stereo output to silence before
decoding and committing a preset, then warm the new path for two audio blocks
and fade back in. This includes a brief silent gap and cuts effect tails.
If the same unchanged custom IR is already loaded in the same block, its
coefficients are reused with no upload. A different cabinet still transfers
and prepares its coefficients after the preset route change; it does not
repeat the slower multi-frame preset transaction first. Until the new IR is
ready, the previous cabinet follows the established loading/fade behavior.
Changed or missing files and older DSP firmware retain the normal recovery
and loading paths. Preset changes still cut effect tails; this is not gapless
switching and there is no multi-cabinet RAM cache.

You can select another preset while an IR is loading using MIDI, website Load,
PRESET home-screen rotation or a PRESET footswitch tap. The latest selection
wins; repeated next/previous actions advance from the queued selection. An
obsolete transfer stops at a safe request boundary and restores a valid cabinet
before handing off. An IR already finishing preparation/restoration is allowed
to complete that final step. Loading the newly selected cabinet still takes
time; the pedal no longer has to finish an obsolete full upload first.

If IR seems bypassed, check that the block is enabled and Global **CAB OVERRIDE**
is OFF. If the tone is quiet, check amp level, IR VOL, Global OUTPUT LEVEL and
the physical volume control before adding more gain everywhere.

## 6. Save and manage presets

Frost has **60 editable preset slots**. On first use with empty Frost preset
storage, slots 01–20 receive factory sounds and 21–60 remain empty. Factory
sounds use ordinary slots: rename, overwrite or delete them to use all 60 for
your own sounds. Updating firmware preserves an existing Frost bank.

### Upgrading from six slots

The first start of nine-slot firmware converts the stored presets once, before
the first preset loads. **Back up everything first** (section 9).

- All 60 presets keep their names, effects, settings and CTL choices; blocks
  7–9 start empty.
- Cabinet slots shrink from 63 to 42 to make room. **CAB 43–63 are erased**;
  a preset that used one plays the built-in cabinet (CAB 00) instead.
- Delay times are unchanged: DIGI and TAPE up to 800 ms, PING up to 400 ms.
- Going back to a six-slot version finds no presets: restore your backup.
  Presets that use blocks 7–9 cannot move back to six slots.

### Save the current sound

1. Finish editing on the pedal or website.
2. On the pedal, open a block's parameters and select **PRESETS**. The list
   opens on the preset you are playing, marked with `*`.
3. To keep the preset's number and name, turn PARA one step back to the top
   row, **SAVE CURRENT PRESET**, and press PARA. It saves at once.
4. To save under another number, choose that number, press PARA, select
   **SAVE** and press PARA again. Saving to an occupied number replaces it.

SAVE CURRENT PRESET is greyed out until a preset has been loaded or saved. To
load through this menu, choose the preset number, press PARA, select **LOAD**
and press again. PRESET home offers quicker footswitch/PARA navigation.

The website's **Presets** page can rename, reorder and delete stored presets.
To store Editor changes from the website, choose **Save as preset**, enter a
name and click **Save to pedal**. Confirm the destination; an occupied number
is replaced. The on-pedal SAVE workflow remains available.

The pedal remembers the preset you are on and starts with it after a power
cycle. It stores your choice once you have stayed on a preset for about two
seconds and stopped playing for a moment, because saving briefly interrupts
the cabinet IR. Quickly browsing through presets stores only the one you stop
on. Unsaved edits are not kept: SAVE the preset to keep them.

### Factory sounds

| Slot | Preset | Slot | Preset |
|---|---|---|---|
| 01 | Acoustic | 11 | Classic Crunch |
| 02 | Deluxe Clean | 12 | Arena Rock |
| 03 | Twin Sparkle | 13 | Brown Crunch |
| 04 | Jazz Club | 14 | Modern Rhythm |
| 05 | Nashville Snap | 15 | Tight Metal |
| 06 | Brit Jangle | 16 | Singing Lead |
| 07 | Edge of Chime | 17 | Fuzz Sunset |
| 08 | Blues Breakup | 18 | Liquid Vibe |
| 09 | Texas Drive | 19 | Funk Filter |
| 10 | Vintage Trem | 20 | Ambient Bloom |

Acoustic uses compression, acoustic simulation and reverb, without an amp head
or electric cabinet. Factory reverb mix/effect level stays at or below 25%.
Factory amp master and output levels are set individually for each sound;
your guitar and playing can still produce differences. Vintage Trem starts
with Classic Tremolo at 2.10 Hz. Updated factory settings apply when an empty
bank is initialized; firmware updates preserve your existing saved presets.

## 7. Songs and setlists

A song contains named parts such as Intro, Verse and Chorus. Each part refers
to an existing preset number. A setlist arranges songs in performance order.

1. Save the presets you want to use first.
2. Open **Setlists** on the website. If preserving an existing pedal
   setlist, use **Read from pedal** before editing your draft.
3. Create a song, name its parts, and assign a preset number to each part.
4. **Add the song to the setlist order.** A song in the library alone will not
   appear in the pedal's performance setlist.
5. Name the setlist, arrange the songs, and choose **Save to pedal**. Confirm
   and wait for the transfer and display refresh to finish.
6. On the pedal, choose Global **HOME SCREEN → SETLIST**, then **BACK**.

The display shows the setlist, song position, song, part and referenced preset.
Tap the footswitch to advance a part. From a song's last part, the next tap
loads the next song's first part. It stops at the end of the setlist.

Global **SETLIST HOLD** chooses **PREV PART** (default) or **TUNER**. Previous
part crosses song boundaries and stops at the beginning. Turning PARA selects
songs. Rebooting in Setlist view starts at the first part of the first song.

There is one active setlist on the pedal. Use JSON export/import on the website
to keep alternatives on your computer. Browser drafts are separate from pedal
storage and are not transferred until you save.

The limits are up to 64 library songs, 16 parts per song and 64 performance
entries, subject to shared storage. For example, 44 songs with four parts or
32 songs with six parts fit. The website checks the storage limit.

Parts reference slot numbers, not copies of presets. Moving, deleting or
replacing a preset changes what referencing parts play. Check your setlist
after reorganizing presets. Preset changes reset effect histories; delay and
reverb tails do not spill over. Avoid editing/writing storage while performing,
as saving can briefly interrupt audio.

## 8. Global settings and tuner

Hold PARA on a home screen to open **GLOBAL SETTINGS**. It lists four
menus: **AUDIO**, **DISPLAY**, **TAP TEMPO** and **SYSTEM**. Turn to select a row and press to
open a menu or edit a setting; turn to change the value and press again.
**BACK** (or the footswitch) goes up one level; BACK in GLOBAL SETTINGS saves
and exits.

<table><tr>
<td align="center"><img src="../assets/docs/pedal-settings.png" alt="GLOBAL SETTINGS: AUDIO, DISPLAY, TAP TEMPO and SYSTEM" width="330"><br><sub>GLOBAL SETTINGS: AUDIO, DISPLAY, TAP TEMPO and SYSTEM</sub></td>
<td align="center"><img src="../assets/docs/pedal-settings-tap-tempo.png" alt="TAP TEMPO: on/off, note, target and tempo light" width="330"><br><sub>TAP TEMPO: on/off, note, target and tempo light</sub></td>
</tr></table>

| Menu | Setting | Purpose |
|---|---|---|
| AUDIO | INPUT GAIN | Adjust input level from -20 to +20 dB; match your pickups (single coils about +3 to +6 dB, see section 4) |
| AUDIO | OUTPUT LEVEL | Scale overall output, 0–100% |
| AUDIO | OUTPUT MODE | MONO sends the same signal to both outputs. STEREO lets stereo effects (PING) spread across the left and right outputs; everything else stays mono |
| AUDIO | CAB OVERRIDE | ON bypasses IR blocks globally without changing presets |
| AUDIO | DIRECT MONITORING | ON (default) mixes the chain with USB playback; OFF hears USB playback alone. Recording is unchanged; without USB playback, direct sound remains audible |
| AUDIO → GLOBAL EQ | GLOBAL BASS / MIDDLE / TREBLE | Three-band output EQ, -12 to +12 dB; 0 dB is flat |
| DISPLAY | HOME SCREEN | Choose CHAIN, PRESET, STOMP or SETLIST |
| DISPLAY | SIGNAL CHAIN | Size of the CHAIN home screen. SMALL: every block in a 3×3 grid. MEDIUM (default): the 2×3 grid; with more than six blocks, turning PARA past the last block shows the next page (dots at the bottom right). LARGE: the selected block large in the centre with its category, its neighbours either side and a dot per block below. PARA and the footswitch work the same in all three |
| DISPLAY | BRIGHTNESS | Adjust screen brightness |
| DISPLAY | FOOTSWITCH | SELECTED (default): selected-block behavior. CTL: tap toggles the current preset’s CTL-enabled effects on Chain/Stomp |
| DISPLAY | SETLIST HOLD | Choose previous part or tuner for a Setlist footswitch hold |
| DISPLAY | LED ON | Footswitch light while the selected effect is on: MINT (default), GREEN, BLUE, ICE, PURPLE, PINK, RED, ORANGE, YELLOW, WHITE, or EFFECT (the colour of the selected effect's category). The footswitch shows the colour while you choose it |
| DISPLAY | LED OFF | Footswitch light while the selected effect is off: DIM RED (default), DARK, DIM BLUE, DIM WHITE or DIM EFFECT. Both can also be chosen on the website's Controller page |
| TAP TEMPO | TAP TEMPO | OFF (default): usual footswitch. ON: on a delay or modulation effect, taps set the tempo and a hold switches it on/off; the light flashes on the beat |
| TAP TEMPO | TAP NOTE | The note a tap sets: 1/4 (default), DOTTED 1/8 or 1/8. Also applies to MIDI tap and MIDI Clock |
| TAP TEMPO | TAP TARGET | SELECTED (default): a footswitch tap sets the selected effect. GLOBAL: it sets every tempo effect in the chain |
| TAP TEMPO | TEMPO LIGHT | With TAP TEMPO ON: ON flashes the footswitch light yellow on the beat of a tempo effect |
| SYSTEM | FIRMWARE | FROST (read-only; first System row) |
| SYSTEM | VERSION | The installed Frost version (read-only) |
| SYSTEM | BLUETOOTH | ON (default) enables BLE MIDI for a phone or computer; CONTROLLER makes Frost connect to a Bluetooth footswitch (M-VAVE Chocolate) instead; OFF stops Bluetooth and disconnects. Saved globally |
| SYSTEM | RESET SETTINGS | Reset global preferences while retaining stored sounds and songs |
| SYSTEM | FACTORY RESET | Erase user presets, models, cabinets, songs and settings after confirmation |

Global EQ follows the complete effect chain, consumes no effect slot and stays
the same when switching presets. It also remains active during MIDI global
bypass, as an output correction. Flat global EQ skips its audio processing.
Leave GLOBAL SETTINGS with BACK to save it with the other settings.

To use the tuner, hold the footswitch on a home screen where the tuner gesture
is available. Holding never switches the selected block: bypass happens only
when a short tap is released. In Setlist view, choose TUNER for SETLIST HOLD first. Tap the
footswitch to exit. In the tuner, press PARA to unlock reference adjustment,
turn to choose 425–450 Hz, and press to lock again; the usual reference is 440 Hz.

### MIDI performance control

USB MIDI controllers can recall presets, switch blocks, control parameters
and expression, tap tempo, open the tuner, change scene masks, bypass globally
and supply MIDI Clock. Blocks 7–9 have their own CC numbers (block on/off
CC 26–28, a second scene CC 118). Use channel 1 and the mappings in
[MIDI commands](Midi%20Command.md). A Chocolate Plus uses its USB host port;
an original Chocolate can connect over Bluetooth (SYSTEM → BLUETOOTH →
CONTROLLER); other controllers without a host need a computer or compatible
MIDI host/router.
These new functions require physical testing with your controller setup.

The website's **Presets → Load** button also recalls a saved sound without
touching the pedal. Save current live edits first if you want to keep them.

## 9. Backups

Connect the pedal, open **Presets**, and choose **Back up everything**. Keep the
downloaded `.frostbackup` file. Current backups include stored presets, models,
IRs, global settings and songs/setlist; they do not include unsaved live edits.

**Restore backup** replaces pedal data with the backup's contents after
confirmation. Back up the current contents first. Restart after restoring
global preferences. A Frost backup is separate from Valeton stock data and is
not a firmware image.

## 10. Troubleshooting and preview feedback

| Symptom | Check |
|---|---|
| Cannot connect | Desktop Chrome/Edge, USB data cable, MIDI permission, other editors/tabs closed; reconnect and reload |
| Old page or unexpected website error | Hard reload with Ctrl+Shift+R |
| Edits disappear | Save the chain with on-pedal PRESETS → destination → SAVE |
| Uploaded IR has no effect | Select its CAB number, enable IR, and turn CAB OVERRIDE OFF |
| NO SETLIST | Add library songs to performance order and Save to pedal |
| Part will not load | Check that its referenced preset exists |
| Quiet or distorted sound | Check input/output gain, amp/IR levels, physical volume and downstream input level |
| High-gain amps sound thin with single coils, or cleans break up with humbuckers | Match your pickups with INPUT GAIN (section 4, "Single coils and humbuckers") |
| Overload or repeated cuts | Select a lighter preset; report the exact chain and reproduction steps |
| CHAIN TOO BIG | The chosen effects do not fit together; replace one of the larger effects (see section 3) |
| DSP LIMIT | The chain would overload the audio processor; replace a heavy effect (see section 3) |
| The computer sees no GP-5 audio device | The release includes USB audio. Check the installed version, USB data cable and computer audio-device settings |
| A phone cannot find the GP-5 over Bluetooth | Set SYSTEM → BLUETOOTH to ON (not CONTROLLER) and connect through a BLE MIDI client to Frost; ordinary Bluetooth audio pairing is not supported |
| The Chocolate keeps blinking in CONTROLLER mode | Move it next to the pedal and switch it off and on. Forget it in the Bluetooth settings of any phone or computer that connected to it before: a device that holds its connection hides it from Frost. Its name must start with FootCtrl |

This is the initial preview firmware. Not every hardware setup and heavy chain has been
qualified. Report firmware version, OS/browser, guitar/pickups, audio
routing, preset/chain/CAB, exact steps and whether a reboot changes the problem.
Include a recording or backup when useful, and send it directly to the person
who supplied your preview firmware.

## 11. Effects

All effects and amps, their controls and the pedals that inspired them are in
the [Effects list](Effects%20list.md).

## 12. A simple first session

1. Load Deluxe Clean at low listening volume.
2. Choose Chain view, turn PARA to IR, and tap the footswitch to compare
   cabinet on/off. Only that selected block is toggled.
3. Press PARA on an effect, adjust one value and use BACK to return.
4. Save to an unused preset using PRESETS → destination → SAVE.
5. Choose Preset home and use PARA/footswitch to change saved sounds.
6. Hold the footswitch to tune, then tap it to return.
7. Back up the saved bank from the website before making larger changes.

More detail: [Website Guide](Website%20Guide.md) ·
[Installation Guide](Installation%20Guide.MD).
