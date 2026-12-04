# Kick-driven clip playback

Headless integration test. Two glTF clips target a ring with identity rest rotation.
`Orbit` turns it 90 degrees around Z in two seconds on the global clock.
`Tilt` uses the animation extra `"motor.mix_mode": "additive"` and rotates around
local X: 0 degrees at 0 ms, 30 degrees at 125 ms, back to rest at 500 ms. No Blender,
audio capture device or graphics backend is required.

Synthetic low-band power feeds motor's onset detector. Its events trigger a
filter that supplies clip-local seconds to the imported animation graph. The
test checks local time and the composed Z/X rotation after the merger over
105 fixed ticks: silence, a sustained kick, retrigger before expiry, reset
and playback after silence. The three kicks use weights 0, 0.5 and 1;
the base rotation must advance continuously in all three cases. This tests
clip playback, not FFT calibration or additive blending against a rotated rest pose.

Build target `04_kick_clip` and run `ctest -C Debug -R "^wire_kick_clip$" -V`.
The target is enabled when the motor submodule has animation clips. To test
against a separate motor build instead, configure this directory directly with
`-Dmotor_DIR=<motor build directory containing motor-config.cmake>`. Use the
same build configuration and make that build's runtime libraries available.
