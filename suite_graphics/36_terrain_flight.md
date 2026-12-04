# Terrain flight: Alpine basin

![OpenGL capture from the F2 shore camera: moraine boulders, lake reflections and low cumulus clouds along the mountain slopes.](assets/36_terrain_flight_shore.png)

The flight circles a lake, wooded islands and multiple watersheds in a finite 9.6 km square landscape. The cockpit samples the same seeded motor heightfield for ground clearance. Free flight is limited to the inner 7.76 km square; the outer rim provides a distant skyline.

The terrain has 12 x 12 tiles. Each selects one of four resident index ranges, with grid spacings of 12.5, 25, 50 and 100 units. Shared borders keep their full-resolution vertices so mixed levels meet. Distance hysteresis avoids toggling at a threshold. Both water reflection and main view use the same selection. This is geometric LOD, not disk streaming: vertex data stays resident.

Seeded groves use slender and broad crowns, exposed trunks and separate drooping boughs at the nearest level, tiered crowns at the next level and five-sided silhouettes in the distance. F1 shows the live tile counts per level.

Two landscape draws share the mesh: first the mirrored ranges and trees, then the actual basin. Ripple distortion, view-dependent transparency and depth tint give the lake a moving reflection. Slope, elevation and rock strata distribute meadow, exposed rock and snow. The sky integrates up to 40 samples through a drifting 3D cloud layer; the ground uses a cheaper projected noise approximation for cloud shadows.

- F1: show/hide the flight deck. The opening shot runs without UI.
- W/S: forward/back, A/D: steer, Q/E: descend/climb, arrows up/down: pitch. Flight input takes over from autopilot.
- Flight deck: resume the camera route, change speed, scrub the hour, pause the day/night cycle, change cloud cover or adjust light intensity before HDR tone mapping.
- GL4 by default; use `--d3d-only` on Windows. Both support `--smoke`, `--youtube-short vertical` and `--youtube-short square`.

## Ridge and surface detail

### What motor provides

The demo submits geometry directly through motor's graphics frontend, without the scene graph. It uses motor's camera, gradient noise, vertex and index buffers, image importer, framebuffer and render-state objects, MSL shaders and existing HDR post-processing pipeline. The application uses the same rendering code on OpenGL 4 and Direct3D 11. No terrain-specific engine changes or native graphics API calls were needed. A separate validation program used OpenGL readback for the screenshot above; that is not part of the demo.

### What the sample implements

The sample generates the heightfield, tile LODs, boulders and vegetation. A camera-local 2048 x 2048 sun shadow map captures nearby casters before the reflection and main passes. The land shader filters the shadow with nine depth comparisons, leaving ambient light intact. Near shore, the water reveals gravel according to depth and viewing angle; a moving waterline meets a narrow band of wet gravel. Separate, bounded cumulus volumes drift across the slopes below the high cloud layer. Their integration stops at the visible surface so foreground ridges occlude them.

### Texture filtering workaround

The image-object path used here supplies a single mip level. The sample therefore downsamples each imported map on the CPU, packs the levels side by side in one atlas and blends adjacent levels in MSL. This is sample code, not native mip-chain support in motor. The source images are external assets; the terrain, shaders and rendering do not use a third-party terrain engine.

### LOD and assets

Distance selects the forest level. Terrain uses a separate level capped by the tile's measured height error: project that error into pixels at the current camera distance, refine above 3.8 px and coarsen below 3.1 px. Reflections use exactly the same terrain selection. Two sampled terrain horizons per vertex approximate the occlusion of the demo's moving sun.

Both landscape passes sample local 1K color and OpenGL normal maps from Poly Haven: [Rock Face 03](https://polyhaven.com/a/rock_face_03) and [Forest Floor](https://polyhaven.com/a/forest_floor), distributed under [CC0](https://polyhaven.com/license). Motor imports the six JPEGs and builds filtered atlases. The shader blends neighboring levels, projects the rock on three axes and overlays a smaller physical texture scale near the camera. No network connection is needed to run the demo.

F2 (or `--shore` at startup) places the camera beside a seeded moraine outcrop; re-enable Autopilot in the F1 panel to resume the lake route. A dedicated [Gravel Floor](https://polyhaven.com/a/gravel_floor) color/normal pair (Poly Haven, CC0) shades the wet and dry shingle. Bedrock ledges use a narrower material transition, and grouped asymmetric boulders share the existing land and reflection draws.
