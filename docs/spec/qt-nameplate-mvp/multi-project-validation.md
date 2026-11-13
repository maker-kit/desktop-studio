# Retained Project Tabs Validation

Status: WIP checkpoint, 2026-11-13. Implementation follows section 4.4 of README.md.

Completed checks for this checkpoint:

- `cavo-studio` builds with the retained-context and QML Tab changes.
- `cavo-agent-image-tests`: 9 passed, including rejection retention and old ABI handling.
- `cavo-prototype-contract`: passed.

Still required before declaring the feature complete:

- Real simultaneous SDK handles, independent history, canonical path deduplication,
  failed opens, close/save/exit and hidden contexts.
- Actual Main QML offscreen events, input/confirmation generation guards and close hit targets.
- Independent Agent taskdirs, drafts, images and same-ID host-tool completions.
- Mixed 2D/glass/furniture contexts, camera restoration and paused hidden playback.
- Source-bound cover callbacks, CAM guards, shared device workflow ownership and unknown terminal handling.

The working tree also contains inherited layout/session-test changes and separate design
updates. Those are excluded from this checkpoint. The indexed controller/context preserve
the previous layout behavior, while local validation uses the inherited layout binding.
No visible UI, recording, real model request or machining validation is claimed.
