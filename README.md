# Player Link

A Logic Pro Audio Unit (audio effect, listed under Tim Gosden) for the Kemper Profiler Player.
Put it on a guitar track and it remembers which rig, effects and knob settings that song
uses on the Player, then sends them when the project opens or playback starts.

- **Rigs**: 10 banks x 5 slots, picked on the panel or in the RIGS browser (click the display).
  READ NAMES loads each rig in turn to read its name from the Player.
- **Effects**: FX 1-4, delay, reverb, tuner and tap, as footswitches.
- **Knobs**: gain, amp EQ, volume and wah pedals, delay and reverb. Only knobs you move are
  sent on recall ("lit"); the rest stay as the rig has them. Every control is a host
  parameter, so Logic can automate rig changes and knobs.
- **Follow**: changes made on the pedal come back to the plugin (turn on the Player's option
  that sends its own changes out over MIDI).
- **Learn**: right-click a knob, then move a knob on the pedal, if an address is wrong.
- **MIDI clock** while Logic plays, so tempo-synced delays follow the song.
- Audio passes straight through for now. Next: send the track to the Player over USB and
  bring the amp sound back (reamp insert).

Talks to the Player over USB MIDI directly (CoreMIDI), because Logic doesn't route plugin
MIDI to hardware. Not affiliated with Kemper; personal use.

## Unchecked on hardware

Kemper hasn't published a Player MIDI spec. The message formats follow the Profiler MIDI
Parameter Documentation and forum reports (see `Source/KemperProtocol.h`). The amp EQ NRPN
addresses, the FX 1-4 CCs and the rig-name SysEx reply still need checking on a real Player.

## Build

GitHub Actions builds on push to main, runs `PlayerShot selftest` and auval, and publishes
release `latest` (PlayerLink-mac.zip, with install.command).

Locally: `cmake -B build -DPLAYER_BUILD_SHOT=ON -DJUCE_DIR=...`, then
`PlayerShot selftest` or `PlayerShot panel.png [browser|setup]`.
