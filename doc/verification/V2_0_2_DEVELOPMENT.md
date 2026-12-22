# v2.0.2-beta development audit

Status: static implementation review completed for v2.0.2-beta.
This log preserves historical checkpoints; release identity is recorded by Git branch/tag references.
Baseline verified by git fetch: remote main and annotated v2.0.1-beta resolve to
16823a2edfc215f743aa01834b66fabfbf938d1a. User sample.srt changes remain excluded.
Only static source inspection is authorized: no build, configure, tests, GUI,
FFmpeg, ffprobe, benchmark or installation. No subagents used.

Checkpoint 1:
- project_tests includes QDir/QFile/QJsonDocument/QJsonObject/QJsonArray directly.
- undo_tests includes QJsonDocument/QJsonObject; export_tests includes QDir.
- Other Qt filesystem/JSON use sites have direct includes; model duplicate includes removed.
- Commit has one-shot guard, job serial, published latch, post-notification active/cancel/path
  checks, callback serial guards and launch validity checks. Cancel after publication is ignored.
- Regression source reproduces cancellation/reentry at progress 98 and cancellation after
  publication at 100; never executed. git diff --check passes at this checkpoint.

Historical outstanding work after checkpoint 1:
- Unified ffprobe-derived audio menu and absolute stream mapping; timing origin and
  source/output audio offset/duration validation; VFR and subtitle timeline review.
- Eliminate redundant packet scan; bounded/adaptive timeout and useful decode progress.
- Review existing-target atomic replacement to reduce duplicate storage safely; identity
  snapshot checks, all Stage transitions and stale callbacks/cleanup.
- ASS text limits and preview/output consistency review (no unsafe literal workaround).
- Final standalone headers/build target/MOC/UIC dependencies and regression source audit.
- Clean historical v2.0.1 checkpoint wording; version/docs/TEST_REPORT update.
- Required commit, annotated v2.0.2-beta, push branch/tag and verify remote references.

Checkpoint 2 (source changes only; no execution):
- Audio menu now uses asynchronous exporter inspection from ffprobe with absolute
  stream index/language/title, auto-first-valid and mute. Qt audioTracks ordering is
  no longer used. Changing executable invalidates selection until reinspection.
- Source metadata records origin, video/audio starts and audio durations. Encoding
  uses copyts/start_at_zero and VFR passthrough, without shortest, trims or stretching.
- Output metadata compares normalized starts, relative audio/video offsets and
  known durations within explicit encoder/timestamp tolerance; not perceptual sync proof.
- Removed redundant count_packets full scan. Fast container metadata probe remains,
  followed by cancellable full decode with machine-readable progress.
- Encoding/decode inactivity protection restarts only on advancing timestamps, bounded
  120–900 seconds based on size/duration. Metadata checks retain a 30-second bound.
- Progress allocation: source/check/preparation milestones, encoding 10–75,
  metadata 76, decode 80–97, commit 98, completion 100. Phase labels describe work.
- Regression source covers offset/duration mismatch and inactivity bounds; not run.
Remaining: identity/atomic replacement and all-stage lifetime review; final headers,
ASS/preview limits, version/docs cleanup, static gates and release Git operations.

Checkpoint 3:
- Native target/parent identities now supplement size and modification time. Regression
  source includes same-size/same-mtime file replacement detection.
- Local NTFS/ReFS same-volume replacement and POSIX rename avoid a whole-file copy;
  other Windows filesystems retain the cancellable QSaveFile fallback. No unsafe
  in-place write or copy-on-failure fallback is introduced in native publication.
- Preparation rechecks cancellation after notifying GUI, inspection guards stale
  mediaReady delivery, and process launch guards synchronous failure/reentry.
- Direct geometry/value includes added to standalone headers; model includes grouped.
- Version constants/build/UI now read 2.0.2; guide/architecture/changelog updated.
- Historical v2.0.1 audit now leads with its actual released commit and labels its
  checkpoint work lists as history. Remaining release audit and TEST_REPORT update
  must precede commit/tag/push. No runtime checks have been executed.

Final source-review checkpoint:
- Version/build/UI and current docs now identify v2.0.2-beta; SSP schema remains 1.
- Detailed requirement/evidence matrix, test-source coverage and runtime limitations
  are recorded in TEST_REPORT.md. Earlier outstanding lists are historical checkpoints.
- Custom header count and local include paths checked mechanically; diff whitespace
  checked. Final staged changes and remote references are release gates below.
- No compilation, runtime test, FFmpeg, ffprobe or GUI execution occurred.

Release gates: remote main matched baseline before staging; v2.0.2-beta did not exist.
The release stages only task-related changes, excludes sample.srt, checks staged
whitespace/version/inventory, then commits and atomically pushes branch and tag.
