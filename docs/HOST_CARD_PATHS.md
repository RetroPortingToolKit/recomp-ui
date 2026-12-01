# Host-managed card paths

Use `SAVE_HOST_MEMCARD` when the engine owns its card-image format and the shared
launcher should select paths. The ordinary save panel provides Browse and Eject;
New appears only when the host provides a creation callback. This mode never
calls the PS1 card inspector, editor or formatter.

The host supplies `GameInfo.card_paths`, a `RecompLauncherCCardPaths` descriptor.
It declares one or two slots, matching the existing `Settings.memcard_path[2]`
storage. Each slot supplies its label, empty-path label and file-picker patterns
and description. The host's active `SystemProfile` selects `SAVE_HOST_MEMCARD`
and includes `"save"` in `panels_dashboard`. Set `controller.player_tabs` to use
the existing player/card tab composition. Slot count comes from the provider;
`SaveSpec.slots` and the PS1 `memcard_enabled` fields do not control this mode.

The required `validate` callback accepts or refuses a path before settings change.
It receives empty paths too, so the engine defines whether empty means ejected
or another supported state. Return zero to accept, or nonzero with a UTF-8 error.
Validation must not open dialogs, create files or persist settings. Rejection
keeps the current selection and displays the error beside that slot.

The optional `create` callback is called only after the player selects a New
destination. The engine owns the format and must refuse overwriting an existing
card. A successful creation is validated before the path is adopted. The launcher
does not manufacture blank bytes, infer capacity, or modify a card itself.

Descriptors, strings and callback context are borrowed throughout the launcher
call, including file-picker callbacks. Keep them alive until that call returns.
Paths remain staged in the ordinary settings snapshot; existing host persistence
owns saving those choices. All host-card path actions, including model API calls,
are rejected while `in_session` is true. Older hosts leave `card_paths` null and
retain their existing save behavior.
