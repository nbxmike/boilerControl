# Raspberry Pi serial logger

`cct_serial_logger.py` captures the CCT controller's UART output and writes it
to a timestamped `.txt` file in `/home/pi/CCT-logs`. The logger defaults to
115200 baud and `/dev/serial0`. It flushes captured data as it arrives, handles
normal service shutdown, and opens a new log file each time it starts.

The log directory is created with mode `0700`, and each log file with mode
`0600`, so only the `pi` user can access the captures.

## Requirements

- Raspberry Pi OS with systemd and the `pi` user/group.
- `/usr/bin/python3` and PySerial importable by that interpreter. On Raspberry
  Pi OS, install the package with `sudo apt install python3-serial`.
- The `dialout` group and the serial device connected to the ESP32.
- Standard system tools used by the installer: `cmp`, `getent`, `id`,
  `install`, `mktemp`, `python3`, `rm`, `tr`, `dirname`, and `systemctl`.

The installer checks these prerequisites and stops with an error if one is
missing. It does not install packages or use `pip`.

## Install

From this directory on the Pi, run:

```sh
sudo ./install_cct_serial_logger.sh
```

If the installer was transferred from Windows and fails with a `^M` or
`bad interpreter` error, remove carriage returns at line endings first:

```sh
sed -i 's/\r$//' install_cct_serial_logger.sh
```

The installer checks the Python and service files for CR bytes, removes any it
finds to ensure LF-only deployed files, copies them to `/home/pi/Tools` and
`/etc/systemd/system`, reloads systemd, enables the service, and starts or
restarts it. The source checkout can remain anywhere; it is not needed after
installation.

## Serial port setup

For the Pi's GPIO UART, enable the serial hardware and disable the serial login
console with `sudo raspi-config`. Connect the ESP32 TX (GPIO1) to the Pi RX and
connect the grounds. Use only 3.3 V logic.

For a USB serial adapter, find its persistent device path with:

```sh
ls -l /dev/serial/by-id/
```

Override the default port with a systemd drop-in:

```sh
sudo systemctl edit cct-serial-logger
```

Add a `[Service]` section, replacing the device path as appropriate:

```ini
[Service]
Environment=SERIAL_PORT=/dev/ttyUSB0
```

Then apply the change and restart the service:

```sh
sudo systemctl daemon-reload
sudo systemctl restart cct-serial-logger
```

`SERIAL_BAUD` can be overridden the same way. To run the logger manually, use
`SERIAL_PORT=/dev/ttyUSB0 /usr/bin/python3 /home/pi/Tools/cct_serial_logger.py`;
the script also accepts `--port` and `--baud`.

## Check logs and service

List and follow captures with:

```sh
ls -l ~/CCT-logs
tail -f ~/CCT-logs/*.txt
```

Service startup and error messages are available with:

```sh
sudo journalctl -u cct-serial-logger -f
```

To disable the service:

```sh
sudo systemctl disable --now cct-serial-logger
```
