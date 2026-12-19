# Planet approach

The flight starts 32 km above a small procedural planet and automatically descends into the alpine basin over about 32 seconds. The terrain tiles, lake reflections, vegetation, shadow map, weather and HDR pipeline are shared with `36_terrain_flight`. The basin is the one detailed flight region; the rest of the globe is a procedural far view, not streamed terrain.

- F1 opens the flight deck. **Approach** scrubs the camera path; **Orbit: restart approach** replays it.
- W/S fly forward/back, A/D steer, Q/E descend/climb, and up/down change pitch. Flight input takes over from the automatic descent. Climb and travel speeds scale with altitude.
- F2 jumps to the shore. Use `--shore` to launch there directly.
- OpenGL by default; `--d3d-only` selects Direct3D 11 on Windows.
