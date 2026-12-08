# Deskflow RFCOMM bridge

This foreground helper connects an existing Windows Deskflow server and an
existing Linux Waynergy client over Bluetooth Classic. Deskflow and Waynergy
exchange their original TLS stream over the bridge.

```text
Waynergy → Linux loopback :24801 → RFCOMM → Windows loopback :24800 → Deskflow
```

## Pair and connect from the applications

1. Open the Waynergy panel and select **Pair a server**. It shows the Linux
   computer name and a one-time PIN for 90 seconds.
2. In Deskflow server mode, open **Edit → Bluetooth clients** and select
   **Find clients**. Choose the Linux computer by name, enter the PIN and
   select **Pair**. Approve the Windows computer shown in Waynergy.
3. Choose the paired client in Deskflow and select **Start Bluetooth**. With
   the Deskflow server running, select the paired Windows computer in
   Waynergy and press **Connect**.

The Deskflow window manages the listener for one selected client. The
Waynergy panel displays the selected server name and offers **Use network**
to restore the original profile. The existing screen name still needs to
match the entry in Deskflow's server layout.

The Waynergy integration requires the Linux helper on its executable path.
Build it as shown below and run `cmake --install build/rfcomm --prefix ~/.local`.
The Windows Deskflow build includes its helper automatically.

## Command-line setup

Pair the devices in the OS, then obtain both controller addresses on the Linux
side with `bluetoothctl show` (local controller) and
`bluetoothctl devices Paired` (Windows controller).

## Build and run

From the repository root in an x64 Visual Studio Developer PowerShell:

```powershell
cmake -S tools/rfcomm -B build/rfcomm
cmake --build build/rfcomm --config Release
& .\build\rfcomm\Release\deskflow-rfcomm.exe '<Linux Bluetooth address>'
```

Windows publishes a dedicated SDP service on an automatically assigned
RFCOMM channel. It requires Bluetooth authentication and encryption and
accepts the configured Linux controller. Deskflow must accept connections on
`127.0.0.1:24800` (its default wildcard listener accepts loopback).

On Linux, install the BlueZ development headers and pkg-config metadata
(`bluez-libs` on Arch or `libbluetooth-dev` on Debian), then run:

```sh
cmake -S tools/rfcomm -B build/rfcomm -DCMAKE_BUILD_TYPE=Release
cmake --build build/rfcomm
build/rfcomm/deskflow-rfcomm '<Windows Bluetooth address>'
```

The Linux bridge looks up the SDP service when Waynergy opens a connection
and requires authenticated, encrypted RFCOMM. Its TCP listener binds only to
`127.0.0.1`. On either side, `--port` changes that side's local TCP port.
`--lifetime 60` is available for a temporary session. Use Ctrl+C to stop.

## Waynergy cutover

Reuse the existing server certificate fingerprint after verifying it belongs
to the destination Deskflow server. Set it for the new Waynergy host
(`tls/hash/127.0.0.1` under the Waynergy configuration root). Keep the client
certificate, if configured, and the existing screen name. Stop the existing
Waynergy instance before starting the loopback profile:

```sh
waynergy -c 127.0.0.1 -p 24801 -N '<existing screen name>' -e
```

Check client registration and keepalives, then confirm the established
Waynergy TCP connection goes to `127.0.0.1:24801`. Stopping either bridge
closes the session. The running Waynergy client can re-register when the
bridge is available again. To return to direct TCP, stop the loopback instance
and start the original profile.
