# Happy Buddha: OpenGL 4 and Direct3D 11

Run `35_backend_buddha.exe` on Windows. Two equally sized windows show the same
Stanford Happy Buddha: OpenGL 4 on the left, Direct3D 11 on the right. Their
visible frames meet in the middle of the primary monitor's work area. Both
views start at 840 x 840 client pixels, or smaller if needed to fit. The
[reduced OBJ](../assets/frustum_models/) is loaded once with the same importer
as the frustum test. Each frontend compiles the same MSL and draws the same mesh.

Click the base-color swatch or drag the Y rotation slider in either window.
Auto-rotate advances the shared angle by 25 degrees per second. Collapse the
panel with its arrow for an unobstructed view. Closing either window exits.

`35_backend_buddha.exe --smoke` exits after both backends have executed draw
commands for at least three frames. It checks both pipelines, not pixel equality.
