# v2.0.1-beta historical development audit

Released as annotated v2.0.1-beta at 16823a2edfc215f743aa01834b66fabfbf938d1a.
The checkpoint text below records development history, not the current release state.
Issues identified after release are tracked in v2.0.2-beta TEST_REPORT and development log.

## Historical checkpoints (preserved)

Only static source review is authorized. Do not compile, configure, run tests,
launch the GUI, FFmpeg or ffprobe. At this historical checkpoint, no release commit/tag had yet been created.

Completed source changes so far:
- Merge subtitle item/track/time policy headers into subtitlemodel.h; rename model implementation.
- Rename remaining custom .hpp headers to .h; 13 custom headers now become 10.
- Move EditCommand into the MainWindow anonymous namespace.
- Extract ProjectFile and SubtitleLookup methods into .cpp translation units.
- Update includes and consolidate CMake common core/window source inventories.
- Share subtitle priority between preview/export (top track, latest start, later row).
- Replace full-cue scans at every ASS interval with ordered sweep events and active set.
- Merge adjacent identical cue positions into continuous ASS runs.

Historical outstanding work at that checkpoint:
- Review all extracted declarations/definitions, standalone includes and build lists.
- Final review of background generation and cooperative cancellation/destruction (initial implementation added).
- Final review of Unicode ASS handling, automatic line wrapping and bounds (initial implementation added).
- MP4 target normalization, protected project/subtitle paths, symlink/alias and commit races.
- Asynchronous metadata probe and output verification, stream/audio selection, rotation/SAR,
  even-size compatible yuv420p output and preservation of timeline relationships.
- Robust process stages, monotonic progress, failure/cancel cleanup, safe atomic submission.
- Success open-video/open-folder actions, regression source coverage and final static audit.
- Version/docs update, prescribed commit, annotated tag and verified branch/tag push.

Baseline remote main: 773075bd1358693fc43539b68f616373f0d77a39.
Remote v2.0.1-beta did not exist at read-only check.
User's existing SubtitleStudio/tests/sample.srt modification must remain excluded.
No build or runtime results exist for these changes. git diff --check passed for
tracked changes at this checkpoint; untracked newly extracted files still need final audit.

Second checkpoint: background QThread generation uses copied settings/cues/tracks and
shared atomic cancellation; QTextLayout wraps long paragraphs without QWidget access.
ASS unsafe brace and backslash-N/n/h literals now fail explicitly rather than being
silently replaced. Target normalization enforces .mp4 and canonical parent paths;
symlink targets and protected source/project/imported/exported SRT aliases are rejected.
Progress updates are monotonic and status signals name preparation/check/encode/commit.
Regression source cases added for these helpers; none executed. ffprobe metadata and
validation, audio stream choice, atomic rename strategy, teardown and race review,
success actions and final documents/release remain outstanding.

Third checkpoint: source ffprobe JSON probe now precedes capability checks and
background preparation. It excludes attached pictures, chooses a real video stream,
resolves valid audio stream indices, derives duration/SAR/right-angle rotation and
padded even output dimensions. Encoding uses yuv420p, explicit stream maps and DAR.
Output ffprobe packet/container/duration checks precede an FFmpeg error-fatal decode
pass; these are implementation changes only, not executed validation results.
UI offers audio ordinal selection, phase text, and success open-video/open-folder.
New destinations use no-replace native publication without copying; confirmed existing
targets retain QSaveFile safety with bounded event-loop copies. Target size/mtime and
canonical parent are rechecked. Full race/teardown review remains required.
Probe fixture regression source added; tests remain unexecuted.
Still required: final source/build/include audit, improve phase enum/readability,
Unicode literal coverage/limitations review, process and filesystem race review,
additional lifecycle/commit regression sources, version/docs and release gates.

Final static review checkpoint: implemented phases now use a scoped enum. Native file
identity checks cover hardlinks and Windows aliases; cancellation guards launch, and
output checks include H.264/AAC/yuv420p and DAR. Regression transaction-source cases
cover no-replace new targets, cancelled replacements, changed targets and duplicate
completion. Version is v2.0.1-beta. Full evidence matrix and unexecuted acceptance work
are in TEST_REPORT.md; previous 'still required' checkpoint lists above are historical.
Release Git gates are performed after this source/document review; no runtime result
is asserted. User sample.srt changes remain excluded.
