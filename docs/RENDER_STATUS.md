# Render status: the scale the last session really ran at

The scale row in Settings is what the player asked for. When a session ran at
something else, for example when the upscaler refused and the picture fell
back to native, or a lower scale was admitted, the launcher shows one amber
line under that row. Examples:

- `Last session: 6x requested, ran at native 1x (refused: the picture's readback timed out)`
- `Last session: 3x of 6x requested (GPU memory limits)`
- `Last session: 6x, but 12.1 s at native 1x (1 refusal; refused: ...)`

If the launcher is opened from the running game, the line starts with
"This session".

## Host side

Set `RecompLauncherCGameInfo.render_status_path` (guard it with
`#ifdef RECOMP_LAUNCHER_HAS_RENDER_STATUS`) to a file that the game's engine
writes in the title's state directory. The launcher reads the file once, when
its window opens. Nothing is shown if the path is NULL, the file is missing,
it has another format, or it cannot be read.

## The file

Plain UTF-8 `key=value` lines. Lines starting with `#` are comments, and
unknown keys are ignored, so any engine can write the file and the launcher
needs no knowledge of a particular engine. Write it atomically (a temporary
file, then a rename) when the session starts, when what it says changes, and
when the session ends. Never write it per frame.

| key | meaning |
| --- | --- |
| `format` | `1` |
| `requested` | render scale asked for, as a multiple of native |
| `ran_at` | scale being drawn now (at the end: the one the session ended at). `1` is native; `0` means not yet known |
| `state` | `starting`, `as_requested`, `reduced`, `refused` or `unavailable` |
| `reason` | why, in the player's words (empty when nothing to say) |
| `refusals` | refusals this session |
| `native_seconds` | time those refusals kept the picture at native |
| `session` | `running` or `ended` |
| `updated` | Unix seconds (informational) |

The launcher shows a line only for `refused`, `unavailable`, `reduced`, and
`as_requested` with `refusals` above 0. It shows nothing for `starting` or
for `as_requested` without refusals. A session that ran as asked must
therefore rewrite the file, so that an earlier refusal never lingers.

n64llr writes this file as `<state dir>/render-status.txt`
(`observability/upscale.rs`).
