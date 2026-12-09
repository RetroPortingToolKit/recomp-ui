# PSX native peripheral choices

A PSX host can advertise native Mouse, GunCon and neGcon capabilities separately
in `RecompLauncherCGameInfo`. The launcher hides unsupported choices. Consumers
must rebuild against the matching header; appended fields are not an ABI promise
for an older binary.

The controller card has two lists. **Type** is the device the PlayStation
sees in the port; **Input** is the physical device the player holds.

| Type | Input choices | Stored as |
|------|---------------|-----------|
| Auto (DualShock) | None, Keyboard, each gamepad | `pad_mode` 1 |
| DualShock (Analog) | None, Keyboard, each gamepad | `pad_mode` 4 |
| NeGcon | None, Keyboard, each gamepad | `pad_mode` 3 |
| PS1 Mouse | None, Mouse | `player_src` 3 |
| GunCon | None, Mouse | `player_src` 4 |

Auto (DualShock) is a DualShock that starts in digital mode; the game or the
Analog button switches it to analog, and a steering wheel as the Input is
presented as a JogCon. DualShock (Analog) holds the DualShock in analog mode
for that seat (the per-seat form of a title's analog lock; the Analog button
does nothing); a host offers it with `has_analog_hold_mode`. A title that locks its pad type shows the locked device
instead (DualShock (Analog) or Digital Pad, from `ControllerSpec.locked_modes`).
NeGcon, PS1 Mouse and GunCon appear only when the host advertises them.

The PS1 Mouse and GunCon are driven by the host mouse alone, so their Input list
offers only None and Mouse; choosing one makes Mouse the Input, and choosing a
pad Type afterwards makes Keyboard the Input. Only one visible seat may use the
host mouse: the pointer Types and the Mouse Input are disabled, with the reason
as a tooltip, while another seat holds it. Choosing a pointer Type changes
only that player: the mouse stays in the port it was chosen for, and nothing
moves into another port. A one-player title shows a second port only while a
saved setting keeps the mouse there (pad in port 1, mouse in port 2).

Storage did not change when the pointer devices moved from Input to Type, so a
seat saved by an earlier build loads into the same choice (`p1_device =
"guncon"` reads as Type GunCon, Input Mouse). `tests/launcher_port_type_test.c`
pins the lists and that mapping. Other consoles keep their own mode lists and
an Input list without pointer devices.

The matching psxrecomp runtime provides native SIO devices and settings
persistence. Its default Mouse capture toggle is Ctrl+F10; its GunCon controls
are configured in `keybinds.ini`'s `[guncon]` section. Merely selecting a PSX
profile does not assert that a host implements either device.
