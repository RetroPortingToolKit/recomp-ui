# Additional system files

A host that needs more original firmware or system inputs can append a
`RecompLauncherCSystemFiles` provider to `RecompLauncherCGameInfo.system_files`.
The API is declared when `RECOMP_LAUNCHER_HAS_SYSTEM_FILES` is available.
A null provider preserves the existing launcher.

`count(ctx)` returns zero to sixteen rows. `get(ctx, index, out)` supplies a
stable unique ID, a readable label, the current path, a status message,
comma-separated picker patterns, and required/verified flags. `set(ctx, id,
original_path)` validates the original selected file and persists the choice;
an empty path forgets it. The host owns validation, extraction and persistence.
Callbacks execute on the launcher thread and must remain alive until it returns.

Rows appear in normal Settings with Select and Clear controls. Required inputs
block normal Play until their path is present and the host reports verification.
Invalid callback tables, counts, duplicate IDs or failed reads also prevent Play.
This provider does not enable a setup wizard or any generation/build workflow.
Selection is disabled while playing or preparing a launch.

For unattended qualification, the existing launcher script accepts
`system-file:ID|PATH`; it invokes the same model action as the picker result.
Follow it with the existing `wait-ready;play` commands. Normal file dialogs
remain under the player's control.
