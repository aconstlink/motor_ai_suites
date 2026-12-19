# First integration observations

## Concurrent tests (2026-09-30)

Added `suite_concurrent/00_threads_parallel_for.cpp`, based on the existing
motor suites' thread-pool and parallel-for usage, with bounded workloads and
explicit correctness checks rather than timing assumptions or Release-disabled
assertions. All five scenarios passed locally in Windows x64 Debug and Release.
Linux execution is left to CI. No motor source changes were made.

### Remainder task borrows a range past its scope

In the pinned `motor/concurrent/parallel_for.hpp`, the remainder branch creates
`range_t lr` at line 61 and captures it with `[&]` in the scheduled task.
The scope ends before the final wait. If the worker has not consumed the range
by then, it accesses an object outside its lifetime. The other split tasks
correctly capture their range by value with `[&, lr]`; the remainder needs the
same lifetime guarantee. This is a source-level finding, not a reproduced
runtime failure: the repeated remainder test passed on this machine.

The test rejects `hardware_concurrency() == 0` with a diagnostic because the
current pool and parallel-for implementations require a nonzero count. Tests
do not assert how many workers actually ran: OS scheduling need not distribute
short tasks evenly. Passing these tests does not establish race freedom.

## Wire graph cost and pool shutdown

Windows x64, MSVC 19.52 Release, 8 logical CPUs, motor `d8c7891`. Three
[load sweeps](BUILDING.md#wire-graph-cost) completed with matching outputs
and empty memory reports. Selected medians of the three run medians in
microseconds per update, rounded:

| Tracks | Nodes | Harmonics per stage | Direct | Serial | One task | Pool | Chunks |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 4 | 14 | 3072 | 371 | 356 | 427 | 301 | 290 |
| 16 | 50 | 448 | 332 | 216 | 272 | 202 | 182 |
| 64 | 194 | 0 | 1.4 | 7.8 | 53 | 349 | 149 |
| 64 | 194 | 192 | 415 | 508 | 480 | 336 | 257 |
| 64 | 194 | 1024 | 2314 | 2403 | 2530 | 736 | 911 |

These are not universal dispatch thresholds. With 64 tracks, grouping helped
for moderate loads, but the per-node pool path won at some high loads.
At 64 tracks, the regular graph generates 257 queue insertions per update
(one root plus four edges per track). The eight-group alternative generates
17 (one root plus two edges per group). In `concurrent/thread_pool.hpp`,
`add_task` locks the shared queue and notifies a worker per insertion. Workers
dequeue before `task::will_execute` checks the incoming count. In the regular
graph only the last of 64 merge arrivals executes the merge. Task references
also pass through `memory/manager/manager.cpp`, where `share_entry` and
`release_entry` lock the same mutex. These are source observations, not a
profile attributing elapsed time to individual locks.

**Observed separately:** a default light run hung during teardown. The two
remaining threads were the caller in `global::deinit` waiting in `Thrd_join`
and a worker in `Cnd_wait`. The worker's return site in this build matched
the empty task queue wait, `shared_data::wait_for_tasks`. The process had to
be stopped. The benchmark now prints and flushes markers around `deinit`.

**Likely mechanism, not a captured interleaving:** `thread_pool::shutdown`
sets `threads_max` to zero and notifies both condition variables without
holding the waiters' mutexes. Both wait loops check for zero only *after*
waking. A worker can miss the notification and park with no future work.
The plain counters also have unsynchronized reads. A shutdown fix should
coordinate the stop predicate with both waits, including the decision to
sleep; changing a counter to atomic alone would not close the wakeup gap.
This is a lifecycle problem, distinct from the measured per-update overhead.

## Graphics integration

Tested on 2026-09-28 with motor `ff2211c`, Visual Studio 2026 / MSVC 19.51,
Windows x64, Release. No motor source changes were made.

## Verified

- Fresh recursive submodule checkout and CMake generation succeeded.
- The `00_triangle` target built successfully.
- OpenGL-only bounded run exited with code 0.
- Corrected dual-backend bounded run also exited with code 0.
- OpenGL and D3D11 rendered the same triangle and gradient in separate windows;
  both windows were visually inspected and both shader compilations succeeded.
- Closing the OpenGL window ended the dual-window application with code 0.
- motor's final memory-manager report contained no entries in these runs.

These are smoke tests, not a GPU leak audit or pixel-exact regression test.
Debug builds and other platforms are not tested yet. Runtime window recreation
is covered by the subsequent lifecycle sample below.

## Findings

### Scalar vector construction in msl

The original expression `in.pos.xy * 0.5 + vec2_t( 0.5 )` compiled on OpenGL,
but the D3D11 vertex shader failed with HLSL error X3014 (incorrect number of
arguments to a numeric-type constructor). The sample now uses
`vec2_t( 0.5, 0.5 )`, which works on both backends. This records a portability
limitation encountered by the sample, not a diagnosis of the generator.
The engine author confirmed that `as_vec2`, `as_vec3`, etc. are the existing
helpers for scalar-to-vector construction; no generator change is requested.

After shader compilation failed, render calls repeatedly logged an invalid
render-object ID; the application still exited with code 0. A process exit
code alone therefore cannot establish rendering correctness.

### Shutdown diagnostics

OpenGL-only and corrected dual-backend frame-limited runs logged
`[WGL Context] : wglMakeCurrent(00)` at shutdown. The initial failed dual-backend
run also logged a D3D11 resize failure while closing. The corrected dual run
closed manually without either message. These observations do not yet
establish the underlying cause.

### Integration footprint

The platform/application dependency chain also builds tool, scene, format
and audio code for this small sample. This affects the first-build cost;
no dependency restructuring was attempted.

The current engine requires C++20, so the application explicitly requests it
instead of carrying over the older C++17 setting from `motor_suites`.

Window titles supplied through `window_info` were replaced by backend/timing
titles during the test. The backend labels still allowed comparison.

## Runtime window lifecycle sample

`01_window_lifecycle` adds runtime D3D11 creation/destruction while the original
OpenGL window continues rendering. Neither motor nor `00_triangle` was changed.

- Release build succeeded.
- The automated `--smoke` run opened and closed D3D11 twice, observed successful
  shader readiness twice, and exited with code 0 and `smoke test passed`.
- The ImGui checkbox opened D3D11 during an interactive run.
- Changing the color through the ImGui picker produced matching turquoise
  triangles in OpenGL and D3D11, verified visually.
- Closing D3D11 through its native close button left OpenGL running and reset
  the checkbox. Reopening displayed the same chosen color, verified visually.
- The interactive run ended with code 0 and no motor memory-manager entries.

D3D11 logged `D3D11 context resize failed` during secondary-window teardown,
including in the successful smoke test. Automatic application shutdown also
logged the previously observed WGL message. These remain engine follow-ups;
the sample does not attempt to repair either backend or hide those diagnostics.

UI automation could operate the color picker, but synthetic numeric typing
did not change its numeric fields in an earlier run. Physical keyboard input
has not been verified; this is not established as an engine defect.

## Dynamic geometry sample

`02_dynamic_geometry` uses one msl object, two geometries and independent
variable sets. Initial triangle rendering, first square addition, and square
removal worked visually. The dual-backend lifecycle smoke completed with exit
code 0, without reconfiguring the shared shader, and with no final motor
memory-manager entries. This does not certify rendering correctness.

### Reused variable-set ID retains old data

Reproduced interactively on both OpenGL and D3D11 at motor `ff2211c`:

1. Enable Square: it appears blue beside the orange triangle.
2. Disable Square: its link is removed and its variable set dropped.
3. Change Square color to magenta while it is absent.
4. Enable Square again: it incorrectly remains blue in both windows.

The application creates a new variable set and writes the new color before
adding it to the msl object. The free variable-set index is reused. Suspected
cause from code inspection: backend caches detect missing sets, but do not
reconnect an existing index when its variable-set hash changes. Relevant code:
`graphics/object/render_object.cpp` (`add_variable_set`, `drop_variable_set`),
`platform/graphics/gl/gl4.cpp` (`has_not_variable_set`, `update_variables`), and
`platform/graphics/d3d/d3d11.cpp` (variable-set update path).

No backend fix or full-reconfigure workaround was added. The sample is a small
reproducer for investigating cache invalidation. The automated smoke's success
message explicitly requires visual checking; it cannot detect this pixel error.
The known WGL and D3D11 shutdown diagnostics also appeared during this test.
