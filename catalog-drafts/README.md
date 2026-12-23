# Catalog drafts

These are starting points for open-xy catalog pull requests, in the format of
`catalog/machines.json` and `catalog/extensions.json` upstream (see open-xy
`docs/catalog.md`, "Submit a machine", and an example such as pull request 448). They are
not submitted anywhere.

Each real entry needs, before it is ready:

1. **A repository and release tag.** The drafts assume this repository will live at
   `https://github.com/KieranWS/found-motive-opxy`. That address is a placeholder until
   the repository exists. The `commit` field (the full SHA of the tagged commit) is left
   out on purpose. Add it from the tag once the repository is pushed.
2. **A hardware CPU record.** Every draft or published instrument or effect entry needs
   the `cpu` member from `sdk.py profile report` on a real OP-XY, with both
   `block_percent` and `peak_percent`. None exist yet, so every entry here is
   `reserved`, which is allowed while hardware evidence is pending.
3. **Free IDs.** Two IDs are already taken in the catalog:
   `choir` (kristapskristaps) and `conductor` (mmockett). The drafts propose `fmchoir`
   and `fmconductor`. **Changing an ID changes how saved projects find the machine, and
   it is a change from the Kit 056 build, so it has not been made in the source.** The
   source folders and `definition.json` still say `choir` and `conductor`. Decide before
   submitting.
4. **Keywords.** One to five words from open-xy's keyword list. The ones here are
   suggestions only.

The Looper (an extension) goes in `catalog/extensions.json`. It also needs hardware
timing evidence because it runs on the audio path, and it depends on the SDK changes in
`sdk-patches/0001-looper-live-input`, which are not in open-xy.

The machines that also need SDK changes (see `sdk-patches/0002-sdk-support-for-machines`
and `0003-play-held`) have to wait for those changes. open-xy's rule is that changes
the SDK needs are a separate pull request, and a machine that needs unreleased SDK
changes targets `staging`.
