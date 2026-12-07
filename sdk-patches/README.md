# SDK patches

Most Found Motive work is ordinary machines, and those live in `machines/` and
`extensions/`. A few things Kit 056 needs are changes to open-xy itself, not
machines. They cannot go into the open-xy catalog as machines. **They need upstream
open-xy changes, or they stay as patches that a personal kit applies.** Nothing in
this folder has been proposed to open-xy yet.

## Base

Every patch applies to open-xy `staging` at commit
`487db4cc2617d2327ac4fb0579aa973763debd68` (merge of pull request 665, open-xy
VERSION 0.0.7, SDK interface 1.38). That is the tree Kit 056 was built from. Kit 048 was
on an earlier open-xy (a2893dd, SDK 1.10) and was merged forward onto this commit for
Kit 056. open-xy `staging` has moved on since (SDK interface 1.42 as of 2026 12 07),
so these patches will need rebasing before anyone proposes them upstream.

## The patches, in order

| Folder | What it is | Needed by |
| --- | --- | --- |
| `0001-looper-live-input` | Extra live input features for the Looper (button, bar grid, side frames, project keys, screen mirror) | `extensions/looper`, `machines/loopview` |
| `0002-sdk-support-for-machines` | Small SDK additions the Found Motive machines call (device names, build flag, sine pass, drum page caption and hooks, preset hiding, synth tempo) | most machines in `machines/` |
| `0003-play-held` | A new opt in way for a machine to start a note so it holds for its whole length | `machines/conductor` |

Apply them in that order from a clean open-xy checkout:

```sh
git clone https://github.com/etcetc000/open-xy
cd open-xy
git checkout 487db4cc2617d2327ac4fb0579aa973763debd68
../found-motive-opxy/sdk-patches/apply.sh .
```

## What is left out on purpose

- The Kit 056 web builder (`builder/`), kit packaging scripts and per kit tests. Those
  make Kieran's personal fixed kit and are not SDK features.
- The Kit 036 to 046 track control experiments for Conductor. Kit 056 does not use them.
  The one track control change Kit 056 does need is `0003-play-held`.
- Any Teenage Engineering firmware. open-xy builds read the OS file from the user's own
  device and these patches never contain it.

## Verified

The three patches were applied in order to a fresh checkout of `487db4cc`. Every file
changed by 0001 and 0002 is byte for byte the same as the Kit 056 working tree, and
`0003` is the exact diff of Kit 056's `sdk-play-held.patch` converted to git format. The
machines in this repository then built and passed host checks against that tree
(see `docs/BUILD-CHECK.md`).

## Licensing

These are changes to open-xy, so they are MIT under the Open-XY contributors' notice
(`LICENSES/Open-XY-MIT.txt`). Found Motive's additions follow the same license.
