# Additional system files

A host that needs more original firmware or system inputs can append a
`RecompLauncherCSystemFiles` provider to `RecompLauncherCGameInfo.system_files`.
The API is declared when `RECOMP_LAUNCHER_HAS_SYSTEM_FILES` is available.
A null provider preserves the existing launcher.

`count(ctx)` returns zero to sixteen rows. `get(ctx, index, out)` supplies a
stable unique ID, a readable label, the current path, a status message,
comma-separated picker patterns, required/verified flags, and optionally a
`noun` for the Browse button ("Patch" gives "Browse For Patch"; declared when
`RECOMP_LAUNCHER_HAS_SYSTEM_FILE_NOUN` is available). List both spellings of an
extension (`*.ips,*.IPS`): Linux file dialogs match case. `set(ctx, id,
original_path)` validates the original selected file and persists the choice;
an empty path forgets it. The host owns validation, extraction and persistence.
Callbacks execute on the launcher thread and must remain alive until it returns.

Rows appear in normal Settings with Select and Clear controls. Required inputs
block normal Play until their path is present and the host reports verification.
Invalid callback tables, counts, duplicate IDs or failed reads also prevent Play.
This provider does not enable a setup wizard or any generation/build workflow.
Selection is disabled while playing or preparing a launch.

## On Home

A console opts in with `SystemProfile.home_system_files` (SNES does, for the
patch of a fixed-content executable: a ROM hack built in memory from the
player's ROM and patch). Home then has a row for every required file right
below the ROM's, in the provider's order and drawn like it: the verdict, the
file name and a Browse button. A game without required files, or a console
that has not opted in, has the Home it had. The keyboard and the gamepad go
from the ROM through the rows to Play, starting at the first file still
missing, and a disabled Play says which files it waits for and why one was
refused.

Home, the Settings card and the script read the same row
(`launcher_model_system_file_row`), so they cannot disagree. `status` should be
a whole sentence: one that contains `label` ("Some patch verified.") is the
row's headline, any other goes under the label. A verified file is the one
exception on Home, where its name stands in the line below: the headline is the
file's `noun` and "verified." ("Patch verified.").

## Scripts

For unattended qualification, the existing launcher script accepts
`system-file:ID|PATH`; it invokes the same model action as the picker result.
`home-file:ID|PATH` does the same for a row of Home (`rom` is the ROM's), and
is refused for a file Home has no row for. `home-files` prints every row of
Home (state, headline, reason, file name, noun) and why Play is off to stderr.
Follow them with the existing `wait-ready;play` commands. Normal file dialogs
remain under the player's control.
