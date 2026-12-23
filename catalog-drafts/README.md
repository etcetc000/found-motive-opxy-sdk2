# Catalog preparation for SDK 2

The two JSON files are private Kit 056 planning notes. Their example repository,
release tag and combined format are historical. Do not submit them as pins.
The archived patches apply only to SDK 1. Use the SDK 2 services listed in
the machine and extension guides.

## Prepare each machine

1. Confirm the maintainer, license, sample rights and permission to publish.
   Run `python tools/check_notices.py ../open-xy` with a trusted SDK 2 checkout.
   The browser kit reads each machine's `LICENSE` and `vendor/LICENSE`. Keep
   those copies in sync with the original notices. Conductor retains its
   original license and includes the additional credits in `vendor/LICENSE`.
   Include the recorder's `LICENSE` separately with standalone distributions.
   Loopview also includes these credits for paired browser kits. The checker
   checks notice text only. Confirm rights with the contributors.
2. Match the ID and kind to the SDK 2 source. Use `fmchoir` and `fmconductor`
   to avoid existing entries. Check project numbers separately against the
   saved layout. See the [migration notes](../README.md#use-an-old-project-safely).
3. Check the submission rules on the target Open-XY branch. For the current
   SDK 2 catalog, use one object in `catalog/machines/<id>.json`. Leave the
   initial order unchanged. A reservation holds an ID and does not pin a build.
4. For a draft or published entry, use the authorized source repository, release
   tag, full tagged commit and relative folder. Select one to five supported
   keywords. Include the required device CPU record for each audio machine.
   Measure the track stage where applicable. Note players do not need an
   audio-render CPU record.
5. Test the pinned source, presets, project recall and sound with the SDK
   dependencies on the target branch. Keep SDK changes in separate pull requests.
   For unreleased SDK changes, target `staging` and run
   `python sdk.py catalog check --base origin/staging`. Otherwise target `main`
   and use `--base origin/main`.

## Submit the recorder separately

Use `catalog/extensions/looper.json` in a pull request that changes only that file.
Include hardware timing evidence in the pull request. The extension does not
use a machine CPU field. Submit the Loopview display as a separate machine.
Test both together with the Aux 5 input, project saves and workspace recovery.
