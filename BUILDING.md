# Building the samples

## Raylib benchmark

`MOTOR_AI_BUILD_RAYLIB=ON` adds raylib under `externals/raylib` and the regular
`00_raylib_benchmark` executable under `suites/suite_raylib`. Build and start it
like a motor sample, using the same solution and configuration. No nested builds
are used. Other frameworks have their own opt-in flags; see the
[raylib guide](suite_raylib/README.md) and [reference guide](suite_reference/README.md).

## Wire console tests

Build `00_wire_slots`, `01_wire_bridges`, `02_trigger_filters`, `03_wire_graph_reuse`,
`04_kick_clip` (when available) and `05_wire_graph_cost`, then run:

```sh
ctest --test-dir build -C Release -L wire --output-on-failure --no-tests=error
```

To run only the scheduled graph test (no graphics or assets), replace `-L wire`
with `-R "^wire_graph_reuse$"`. It switches from timeline ticks to clip-local ticks after 500 runs.

The slot test covers initial values, fan-out, explicit exchange, independent
change flags, disconnect/reconnect, type rejection and release. The bridge
test covers input transfer, output-to-two-subsets transfer, staged updates,
independent variable ownership and rebinding. Assertions remain active in
Release through explicit checks, and remaining motor allocations fail the run.

motor is pinned to `52b0177`, with separate input/output bridges. All bridge
tests run without a compatibility/skip path. Additional scenarios verify
replacement of whole variable sets while preserving same-type connections,
and float-to-int slot replacement with disconnection of old endpoints.
Run `01_wire_bridges input`, `output`, `rebind`, `replacement`,
`input_type_change` or `output_type_change` for an individual scenario.

`00_wire_slots borrow` / `wire_sheet_borrow` checks that repeated `borrow_or_add`
does not acquire an extra reference. At `52b0177` its existing-entry path calls
`motor::share`, so this regression test is expected to report a memory leak.
It remains a normal failing test, not a skipped or inverted test.

### Wire graph cost

`05_wire_graph_cost` measures CPU latency for a single animation update, without
a window, assets or scene traversal. For a multi-config build:

```sh
cmake --build build --config Release --target 05_wire_graph_cost
ctest --test-dir build -C Release -R "^wire_graph_cost$" -V
build/bin/Release/05_wire_graph_cost
build/bin/Release/05_wire_graph_cost --sweep
```

CTest runs only `--smoke` (1, 4 and 16 light tracks plus 11 tracks at two
nonzero loads); there is no speed threshold.
Run the executable without arguments for timings, including 64 and 256 tracks.
For single-config generators use `build/bin/05_wire_graph_cost` in a Release build.

Each track maps the same clock to an offset phase, a pulse and a scale.
The graph has one clock, three nodes per track and a final merge that writes
the results in track order. All paths use the same arithmetic and time sequence:

- **Direct:** a plain loop. The compiler can inline, fuse or vectorize the work.
- **Serial:** the same connected wire nodes as the pool path, executed in a
  precomputed topological order with `execute()` and `outputs().exchange()`.
- **One task:** run that serial evaluation inside a single motor pool task.
- **Pool:** schedule the root and let the pool dispatch individual nodes.
- **Chunks:** schedule the clock, then one task per contiguous group of
  independent tracks, then the merge. There are at most as many groups as
  logical CPUs. Groups use the original nodes and slots, not the direct loop.
  All scheduled variants wait for the completed merge before the next tick.

After a warm-up block, the default run rotates path order across 31 blocks of
32 updates. Columns are median and p95 of **block averages** in microseconds
per update, not individual frame percentiles. Graph construction, pool startup,
output comparison and teardown are outside the timer. Every track and tick
is checked against the direct result. The test also checks motor's memory report.

`--sweep` varies the number of sine harmonics per phase, pulse and scale node
from 0 to 3072. Each sum affects the next value. The same graph is reused
across loads at each width (1, 4, 16 and 64 tracks). Each load gets a warm-up
and 25 blocks of 4 updates per path. `us/stage` estimates work from the direct
loop divided by the number of computational stages, not an instrumented node
duration. A `serial/pool` or `serial/chunks` ratio above 1 means that path beat
serial wire. Compare several consecutive levels and repeat runs. A single
track is a dependency chain with no parallel branches. These are synthetic
compute kernels, not scene or frame times. See [measurements and shutdown
diagnostics](ENGINE_NOTES.md#wire-graph-cost-and-pool-shutdown).

## Concurrent console tests

```sh
cmake --build build --config Release --target 00_threads_parallel_for --parallel 4
ctest --test-dir build -C Release -L concurrent --output-on-failure --no-tests=error
```

The five scenarios cover four native threads, motor's thread pool, empty/small/
threshold/large parallel ranges with nonzero offsets, repeated remainder ranges,
and nested `parallel_for` calls. Atomic visit counters and a serial checksum
detect missing, duplicate and out-of-range work. Checks remain active in Release.
motor's final memory report must be empty. CTest enforces a 90-second timeout per
scenario and runs them serially to avoid competing pools.

No window, graphics backend, audio device or assets are used. The Windows and Linux
CTest workflows run these tests in Debug and Release, separately from the full
build workflows. They are correctness smoke tests, not
performance benchmarks or proof of race freedom. See the remainder-capture
finding in `ENGINE_NOTES.md` even if all tests pass.

To run one case directly, pass `threads`, `pool`, `ranges`, `remainder` or `nested`
to `build/bin/Release/00_threads_parallel_for.exe` (CTest supplies the timeout;
direct execution does not). Substitute Debug for Release to test a Debug build.

## Initial setup

Initialize the engine and its dependencies:

```sh
git submodule update --init --recursive
```

Generate a Visual Studio solution (select the generator installed locally):

```sh
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release --target 00_triangle --parallel
```

Run `build/bin/Release/00_triangle.exe` for an OpenGL window, or pass `--dual`
for OpenGL and D3D11 windows rendering the same geometry with the same msl
shader. Closing either window ends this first sample. `--frames 180` provides
a bounded smoke-test run; it is not an image correctness test.

Open the generated solution to build and debug in Visual Studio. Add another
`.cpp` to `suite_graphics` and list it in that directory's `CMakeLists.txt` to
create another application target.

The motor submodule pins an engine commit. This application does not modify
the engine or use the separate development checkout in `motor_suites`.

## Runtime window lifecycle

```sh
cmake --build build --config Release --target 01_window_lifecycle --parallel
```

Run `build/bin/Release/01_window_lifecycle.exe`. The OpenGL window contains
an ImGui checkbox for opening/closing a D3D11 window and a shared color editor.
The D3D11 window can also be closed using its title-bar close button, then
reopened from the checkbox. Closing the OpenGL window ends the application.
Geometry, msl and the color variable set are shared between the windows.

On Linux, run `build/bin/01_window_lifecycle`. Both windows use GL4 with
independent GLX contexts. An X11 display (including XWayland/WSLg) with OpenGL 4
support is required.

UI edits are staged in application data and applied to the shader variable
once in `on_graphics`, before either window's render commands are recorded.
Each new frontend configures the shared objects on its first frame and
requests their backend release on its last frame. The application retains
the objects until shutdown.

For a bounded automated lifecycle check:

```sh
build/bin/Release/01_window_lifecycle.exe --smoke
build/bin/Release/01_window_lifecycle.exe --smoke --gl-only

# Linux, single-configuration build
build/bin/01_window_lifecycle --smoke
```

This opens/closes the secondary window twice, changes colors between steps, checks that the
shader becomes ready after both openings, and exits. It returns a nonzero
code if the sequence fails, times out after 30 seconds, or leaves entries in
motor's memory manager. On Windows the default requires OpenGL and D3D11 support;
`--gl-only` uses OpenGL for both windows, including the reopened secondary window.
On Linux only OpenGL is used. It does not compare rendered pixels or certify
that native graphics resources are leak-free.

## Dynamic geometry and variable sets

```sh
cmake --build build --config Release --target 02_dynamic_geometry --parallel
build/bin/Release/02_dynamic_geometry.exe --dual
```

One msl object renders a triangle and an optional square with separate color
and position variable sets. Toggle Square to link/unlink its geometry and
create/drop its variable set at runtime. The shader is configured only once
per backend. Square geometry remains allocated until shutdown; toggling tests
links and variable sets, not repeated geometry allocation.

Omit `--dual` for OpenGL only. `--smoke` performs two add/remove cycles and
changes square parameters between cycles, with a 30-second timeout. Its exit
code checks lifecycle progress only, not pixel correctness. Closing either
window ends the application.

For the geometry-handle regression, run:

```sh
build/bin/Release/02_dynamic_geometry.exe --smoke --geometry-lifecycle
build/bin/Release/02_dynamic_geometry.exe --smoke --geometry-lifecycle --dual
```

This optional mode reconfigures the triangle on each link change without
reconfiguring the shader. It releases the square geometry after unlinking,
then configures it again when added. Per backend it checks four completed
geometry reconfigures and two releases, including the reported ready/raw
states and results. The memory-manager dump must also be empty.
Rendering resumes between changes; pixels and driver-side allocations
are not automatically verified.

[Regression results (2026-10-20)](docs/results/geometry-lifecycle-2026-10-20/summary.md)

Known failure on the pinned engine: after removing the square, change its
color and add it again. Both backends still display the old color. See
`ENGINE_NOTES.md`; the sample deliberately retains this regression case.

## Optional native rendering references

The [reference guide](suite_reference/README.md) describes individually optional
bgfx, Cinder and direct OpenGL benchmarks, including their dependency downloads,
Visual Studio targets and smoke tests. These are normal targets in this build,
not the removed nested comparison builds. All three options default to OFF.
