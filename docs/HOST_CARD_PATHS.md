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
`SaveSpec.slots` does not control this mode, and `memcard_enabled` does only when
the host opts into the Enabled switch (below).

The required `validate` callback accepts or refuses a path before settings change.
It receives empty paths too, so the engine defines whether empty means ejected
or another supported state. Return zero to accept, or nonzero with a UTF-8 error.
Validation must not open dialogs, create files or persist settings. Rejection
keeps the current selection and displays the error beside that slot.

The optional `create` callback is called only after the player selects a New
destination. The engine owns the format and must refuse overwriting an existing
card. A successful creation is validated before the path is adopted. The launcher
does not manufacture blank bytes, infer capacity, or modify a card itself.

## Optional: Enabled switch and inspector

Two appended members bring the PlayStation card screen's meanings to this mode.
A host that leaves both zero gets exactly the behaviour above.

- `enable_switch` (nonzero): each slot has a section heading matching the player
  panel, with the Enabled switch underneath.
  The state is `Settings.memcard_enabled[slot]` with that field's encoding (in:
  1 on, -1 off, 0 unset = on; read it back as `> 0`). Three states, as on the
  PlayStation screen: enabled with a card (the guest sees the card); disabled
  (the path is kept, the slot is dimmed but still editable, the host presents no
  card to the guest); empty (no path: the host's `empty_label` meaning). The
  switch disconnects the card in place of an Eject button. Browse and New remain
  usable while off. Hosts without a switch retain Eject to clear the path.
  The switch is locked in session.
- `inspect`: reads the card at a non-empty path and fills `RecompLauncherCCardInfo`
  (`valid`, `capacity`, `used`, `status`). Return 0 when filled; nonzero when the
  host has nothing to report. The slot draws `used / capacity` beside its switch
  (or its name when there is no switch), a
  usage bar and the status line (in the warning colour when invalid). An enabled
  slot whose card is invalid disables PLAY, and PLAY's tooltip gives the status.
  A disabled or empty slot never blocks. It runs at launcher start, after each
  accepted path, after Restore Defaults and again before a launch.

Descriptors, strings and callback context are borrowed throughout the launcher
call, including file-picker callbacks. Keep them alive until that call returns.
Paths remain staged in the ordinary settings snapshot; existing host persistence
owns saving those choices. All host-card path actions, including model API calls,
are rejected while `in_session` is true. Older hosts leave `card_paths` null and
retain their existing save behavior.

## Optional automatic default card

`resolve_empty(ctx, slot, path, path_size, error, error_size)` lets a host prepare
its default card for an enabled slot with no selected path. Return 0 and a
non-empty UTF-8 path after reusing a valid default or exclusively creating an
unused image; return nonzero and an error to block Play. The launcher validates,
adopts and inspects the result. This runs at startup, when enabling an empty
slot, after Restore Defaults and before launch, never in session. It never runs
for disabled slots or explicit paths, so a missing selected file is not replaced.
Hosts without the callback keep their existing behavior and empty-label meaning.
