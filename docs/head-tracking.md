# Spatial Head Tracking (`head_tracking` / `DHTR` v1)

`dxca` supports zero-RT-allocation 3D listener orientation updates for binaural HRTF rendering (`DXCA_HRTF=1` or `auto`):

- **Built-in Apple Headphone Motion (`on` / `auto`)**: Uses macOS `CoreMotion` (`CMHeadphoneMotionManager`) on a non-RT background queue for AirPods / Beats headphones.
- **External IPC Boundary (`ipc`)**: Listens on a non-RT `AF_UNIX SOCK_DGRAM` socket speaking the compact 24-byte **`DHTR` v1** datagram protocol so external scripts (e.g. OpenTrack UDP bridges, VR/IMU daemons, or custom controllers) can drive head orientation without adding extra dependencies or threads to Wine.

All orientation updates are published into a lock-free atomic seqlock and applied once per render block in `MixerRt::renderBlock()` (zero allocations, zero locks, zero Objective-C or socket calls on the `AUHAL` RT IOProc).

---

## Quick Start

### 1. Built-in AirPods / Beats Tracking (`auto` / `on`)

Enable `head_tracking = auto` in [`dxca.conf`](configuration.md) or via environment variable so tracking activates automatically only when a headphone route is connected and recenter occurs cleanly on device changes:

```sh
DXCA_HRTF=auto DXCA_HRTF_PROFILE=kemar DXCA_HEAD_TRACKING=auto wine Game.exe
```

Set `DXCA_HEAD_TRACKING=1` (`on`) to request `CMHeadphoneMotionManager` regardless of route.

### 2. External Head Tracker via `DHTR` IPC (`head_tracking = ipc`)

1. Start `dxca` with `head_tracking = ipc` (default socket `/tmp/dxca-headtrack.sock`, overridable via `head_tracking_socket` / `DXCA_HEAD_TRACKING_SOCKET`):

```sh
DXCA_HRTF=1 DXCA_HRTF_PROFILE=kemar DXCA_HEAD_TRACKING=ipc wine Game.exe
```

2. Run the included stdlib OpenTrack UDP → `DHTR` v1 companion bridge ([`scripts/tools/dxca_headtrack_bridge.py`](../scripts/tools/dxca_headtrack_bridge.py)):

```sh
# Bridge OpenTrack UDP (127.0.0.1:4242, 6x float64) into dxca
./scripts/run_python.sh scripts/tools/dxca_headtrack_bridge.py \
  --socket /tmp/dxca-headtrack.sock \
  --udp-host 127.0.0.1 --udp-port 4242
```

3. Or send one-off orientation / recenter commands from the shell or your own script:

```sh
# Rotate listener +45 deg yaw left, 0 deg pitch, 0 deg roll
./scripts/run_python.sh scripts/tools/dxca_headtrack_bridge.py --set-euler 45 0 0

# Reset center pose back to identity (1, 0, 0, 0)
./scripts/run_python.sh scripts/tools/dxca_headtrack_bridge.py --recenter
```

---

## `DHTR` v1 `AF_UNIX SOCK_DGRAM` Wire Protocol

`dxca` binds `AF_UNIX` `SOCK_DGRAM` (permissions `0600`) at `head_tracking_socket` (`/tmp/dxca-headtrack.sock` by default) and accepts 24-byte little-endian datagrams (`struct` layout `<4sHHffff`):

| Offset | Size | Type | Value / Meaning |
| --- | --- | --- | --- |
| `0` | `4` | `char[4]` | Magic `"DHTR"` (`0x52544844`) |
| `4` | `2` | `uint16_t` | Protocol version (`1`) |
| `6` | `2` | `uint16_t` | Flags: `0` = set quaternion, `1` = recenter to identity `(1,0,0,0)` |
| `8` | `4` | `float` | `w` |
| `12` | `4` | `float` | `x` |
| `16` | `4` | `float` | `y` |
| `20` | `4` | `float` | `z` |

### Coordinate Convention

`dxca` follows OpenAL right-handed world coordinates relative to the centered pose:
- **Forward:** `-Z` `(0, 0, -1)`
- **Up:** `+Y` `(0, +1, 0)` (positive yaw turns head left / CCW around `+Y`)
- **Right:** `+X` `(+1, 0, 0)` (positive pitch tilts nose up / `+X`)

Any malformed, truncated (`< 24` bytes), unknown-flag, NaN/Inf, or near-zero quaternion datagram is safely ignored. On shutdown, `dxca` unlinks the bound socket file cleanly.
