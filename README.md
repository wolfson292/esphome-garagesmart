# esphome-garagesmart

ESPHome component for **myLIFTER / Garage Smart** Bluetooth ceiling lifts: a single lifter, or several in a
**locked group** that must move together, such as the Multi-Bike XL Lifter.

It talks to the lifters directly over BLE from an ESP32. No cloud, no phone.

> [!WARNING]
> This moves heavy things over people's heads. It is unofficial, based on a reverse-engineered protocol, and comes with
> no warranty. Test with the lift empty and someone standing next to it, and don't run it from automations that can fire
> when nobody is watching. Not affiliated with Garage Smart or myLIFTER.

## Status

| | |
|---|---|
| Connect, authenticate, read position and load (group of two) | Tested on hardware |
| Wire format of move commands | Matches a Bluetooth capture of the official app |
| Raise, Lower, Jog, Stop from the ESP32 | **Not yet tested on hardware** |
| Pairing with the button on the lifter | **Not yet tested on hardware** (tested with passkeys set in YAML) |
| Single lifter, or groups of 3-4 | Not tested |

Built with ESPHome 2026.11 on ESP-IDF.

## Setup

1. In the myLIFTER app, set up the lift as usual: create the locked group and set the high and low Smart Points.
2. Copy [`examples/bike-lift.yaml`](examples/bike-lift.yaml) and fill in each lifter's MAC address, shown at the bottom
   of the app's Device Control screen. List **every** lifter in the group.
3. Flash it, then **close the phone app completely**. A connected lifter can't be reached by anything else.
4. Press **Pair** in Home Assistant, then the pairing button on each lifter. You have 90 seconds. The passkeys are saved
   on the ESP32. If you already know them, set `passkey` instead.

Pairing doesn't replace the phone: the app and the ESP32 can both be paired, just not connected at the same time.

## Configuration

```yaml
mylifter:
  lifters:
    - ble_client_id: lifter1
      passkey: "01:23:45:67:89:AB"
    - ble_client_id: lifter2
  pause_clients: [some_other_ble_client]
```

| Option | Default | |
|---|---|---|
| `lifters` | required | One to four. `ble_client_id` is required, `passkey` optional. |
| `pause_clients` | none | Other `ble_client`s that shouldn't start connecting while the lift is in use. Connected ones stay connected. Useful when a distant device keeps retrying. They are set back to `auto_connect: true` afterwards. |
| `connect_timeout` | `45s` | How long to try before giving up. Doubled for pairing. |
| `idle_disconnect` | `30s` | Release the lifters after this long, so the phone app can connect. |
| `jog_duration` | `1500ms` | How long Jog Up / Jog Down run. |
| `max_move_time` | `120s` | Stop any move after this long. |

Set `auto_connect: false` on the lifters' `ble_client`s. The component connects when you press a button.

**Buttons:** `raise` and `lower` go to the Smart Points set in the app. `jog_up`, `jog_down`, `stop`, `pair`,
`clear_error`, and `refresh` (update the readings without moving).

**Sensors** (per lifter): `position` in encoder counts and `load` in the raw units behind the app's load gauge.

**Text sensors:** `status` for the group, `error` per lifter. **Binary sensors:** `moving`, `connected`, `paired`.

## How it stays safe

Like the app, it sends every lifter the same command plus the group's average position every 200 ms. It stops the whole
group if any lifter

- disconnects, or doesn't answer for 1 second
- reports an error
- is more than 800 counts away from the others for a second

A move never starts until every lifter has reported its position. Stop is sent to each lifter independently, so a stalled
link to one can't hold it back for the others. The lift coasts for about a second after Stop.

The protocol also has commands that ignore the Smart Point limits, change calibration and update firmware. These are
deliberately not implemented.

**Unverified:** what a lifter does if the ESP32 loses power mid-move. The app has a "communications were interrupted"
error, which suggests it stops by itself, but check yours with the lift empty.

## Protocol

See [`docs/PROTOCOL.md`](docs/PROTOCOL.md).

## License

[MIT](LICENSE)
