# Looper Screen for SDK 2

Select **Looper** on an instrument track to see the four loops on Aux 5.
The builder lists this machine as **Looper Screen**. It makes no sound.
Install the matching Found Motive Looper extension in the same build to record
and control loops. Without the extension the screen shows **no link**.
The browser preview has no live Looper connection.

## How the screen gets updates

Use an SDK build with companion display support. Both packages use the same private `mirror.hpp` protocol. Each processor
has separate memory. The audio processor writes 14 words after each block.
The silent track stage adds a block count and a marker. It runs even when no
notes play. SDK 2 sends the 16 words to the display. The display ignores
incomplete snapshots.

If the audio updates stop, the screen can use the extension's copy of the
state from the card. Each frame publishes a counter and the state on display
for the extension's encoder controls. A reversed loop has a left-facing play
symbol. Half bars show as **1/2 bar**.

## Drawing and tests

Drawing (docs/display.md): 305 authored nodes, all filled closed outlines of M, L and Z
(at most 40 points each, every edge at least 2 px, no sharp reversals) or circles, eleven
text slots, two palette entries, no mutable paths. Per ring: a full band and a thin ring
(each two overlapping 200 degree arcs, so no seam), two band halves and two thicker
halves that turn to fill clockwise, one black mask they share, 24 + 12 + 8 dashes for
empty, armed and muted, 16 bar ticks turned to 360 / bars, a dot, triangle, square,
cross and hollow circle, and a haloed playhead. Angles move in whole degrees, so a slow
loop redraws only when its playhead visibly moves; at rest nothing changes.

Run `python sdk.py test --machine <path-to-loopview>` from Open-XY.
The host test checks the silent voice, snapshots, the display for each loop
state and 200,000 frames of random data. It does not exercise a live Aux 5
connection. The Four Rings design is based on concept A approved by Kieran.
