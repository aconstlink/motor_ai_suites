# Ink Channel

A 256 x 256 GPU flow tank. Two oscillating dye inlets feed a wedge and three
staggered cylinders. Drag the left mouse button through the channel to add
momentum and dye. The inlets run without input, including in capture mode.

    34_ink_channel --gl-only
    34_ink_channel --d3d-only
    34_ink_channel --demo --youtube-short vertical
    34_ink_channel --gl-only --smoke

Square and vertical capture use the shared suite window options. Portrait
rotates the channel (and the mouse mapping) rather than stretching the flow.
The simulation resolution stays fixed on resize.

MSL fullscreen passes store velocity and two dye concentrations in a float
render target. Each tick backtraces the field, injects momentum and dye,
computes divergence, performs 18 warm-started Jacobi pressure iterations, and
subtracts the pressure gradient. A static mask closes faces against obstacles.
The outlet has a pressure reference. This is dye carried by an incompressible
2D flow, not free-surface water. The smoke mode checks resource readiness
and submits 120 simulation ticks before normal shutdown.
