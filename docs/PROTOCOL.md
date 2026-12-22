# myLIFTER BLE protocol

Worked out from the Android app (MY LIFTER 1.6.0) and checked against a Bluetooth capture of the iPhone app driving a
two-lifter locked group. Items marked *(app only)* come from the app's code and haven't been seen on the air.

## GATT

| | UUID |
|---|---|
| Advertised service | `2d88fb13-e261-4eb9-934b-5a4fea3e3b25` |
| Service | `56d5862a-0899-4eeb-a5a7-af43c5ccf11e` |
| Command characteristic (write without response) | `a886c7ec-31ee-48d6-9aa8-35291b21780f` |
| Response characteristic (notify) | `00eff2b2-e420-4d23-9bdd-802af59aeb6f` |

The lifters use **static random** addresses. There is no BLE bonding or encryption. A connected lifter stops advertising.

## Framing

`[command][payload length][payload…]` in both directions, little-endian.

Notifications are always 20 bytes. Bytes after the declared length are leftovers from earlier replies: ignore them.

- ACK: `01 01 <command>`
- NACK: `00 len <command> <reason>` *(app only)*: `00` invalid command, `01` invalid length, `10` wrong passkey,
  `11` passkey not ready (pairing button not pressed), `20` file not ready, `21` file busy

## Authentication

Each lifter has a 6-byte passkey.

- **Get it:** press the lifter's pairing button, then send `03 00`. Reply: `03 06 P0…P5`. *(app only)*
- **Use it:** send `03 06 P0…P5` on every connection. Reply: `01 01 03`.

Members of a locked group store each other's address and passkey (command `44`), which suggests passkeys don't change.

## Telling lifters apart

iOS hides Bluetooth addresses, and every lifter advertises as `myLIFTER`. The name read with command `08` is the
lifter's own address unless someone has renamed it (`C0:00:00:00:00:01`). It comes in two 16-byte halves: ask with
`08 02 00 10` and `08 02 10 10`; replies are `08 12 <offset> 10 <16 bytes, zero padded>`. The app reads it before
sending the passkey.

After logging in to one member of a group, `40` and `44` give the size of the group and every member's address and
passkey.

## Move: `23`

`23 06 <code> <speed> <average position: i32>`

| Code | |
|---|---|
| 0 | Stop (speed 0) |
| 1 / 2 | Up / down |
| 3 / 4 | Smart Up / Smart Down: go to the high / low Smart Point |
| 5 | Move to reference *(app only)* |
| 6 | Stop on error *(app only)* |
| 7 / 8 | Up / down **ignoring the limits** *(app only)* |

Speed is 0-100. Average position is the mean of the positions the group last reported.

Reply: `23 08 <status> <error> <position: i32> <load: u16>`, status 0 = stopped, 1 = moving.

Position is in encoder counts, decreasing as the lift goes down. The unit of load is unknown. The app's
gauges run from 0 to 125 *(app only)*: one lifter's bar is green to 75, orange at 100 and red at 125; the dial for a
group shows the average.

### Timing

- While its control screen is open, the app sends this to every lifter each 200 ms, using Stop when idle. Replies took
  56 ms (median), 199 ms at most.
- The first frames after connecting are Stop frames; that is how the app learns the positions.
- For Smart moves the app repeats code 3 or 4 until every lifter reports stopped, then goes back to Stop.
- After Stop, the lift took about 0.9 s to come to rest.
- An authenticated lifter that got no more frames hung up after about 5 s.

App-side limits *(app only)*: stop if a lifter hasn't replied for 1000 ms, or if positions differ by more than 800 for
5 cycles.

### Errors

| | | | |
|---|---|---|---|
| 1 | Overweight | 11 | Not moving |
| 2 | Over current | 12 | Wrong direction |
| 3 | Temperature | 13 | Calibration failed |
| 4 | Duty cycle | 14 | Current wrong |
| 5 | Encoder fail | 16 | Voltage low |
| 6 | Encoder shift | 17 | Voltage high |
| 7 | Limit hit | 255 | Lifter error |
| 8 | Limit stuck | | |
| 9 | Sync | | |
| 10 | Sync timeout | | |

Warnings: 129 soft limit (Smart Point) reached, 130 no reference, 131 no Smart Point, 132 duty cycle, 134 end of travel,
135 calibration successful, 136 maximum travel. *(all app only)*

## Other commands

| | | |
|---|---|---|
| `05` | Protocol version | reply `05 01 <version>` (4 seen) |
| `06` | Clear error | *(app only)* |
| `07` | Disconnect | sent by the app before it closes the connection |
| `08` / `09` | Get / set name | get: `08 02 <offset> <length>` |
| `0A` | Hardware, firmware and bootloader versions | |
| `25` | Go override: **ignores the limits** | *(app only)* |
| `32` / `33` | Set / clear calibration: 0 reference, 1 high, 2 low | *(app only)* |
| `34` | Statistics | *(app only)* |
| `40` | Group info | reply `40 03 <count> <group id: u16>`, count 2 for a pair |
| `41` | Leave group | *(app only)* |
| `42` / `43` | Get / set group name | get: `42 02 <offset> <length>` |
| `44` / `45` | Get / set group member | get: `44 01 <index>`, reply `44 0D <index> <address: 6, reversed> <passkey: 6>` |
| `50`-`55` | Firmware update | *(app only)* |
| `FA` | Factory calibration | *(app only)* |
