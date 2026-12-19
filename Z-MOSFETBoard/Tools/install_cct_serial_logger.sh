#!/bin/sh
set -eu

SERVICE_NAME=cct-serial-logger
PI_HOME=/home/pi
PYTHON=/usr/bin/python3
SERVICE_SOURCE_NAME=cct-serial-logger.service
LOGGER_SOURCE_NAME=cct_serial_logger.py

die() {
    printf 'Error: %s\n' "$*" >&2
    exit 1
}

require_command() {
    command -v "$1" >/dev/null 2>&1 || die "Required command not found: $1"
}

if [ "$(id -u)" -ne 0 ]; then
    die "Run this installer as root, for example: sudo $0"
fi

for command_name in cmp command getent id install mktemp python3 rm systemctl tr dirname; do
    require_command "$command_name"
done

[ -x "$PYTHON" ] || die "$PYTHON is required by the systemd service"
getent passwd pi >/dev/null || die "The pi user does not exist"
getent group pi >/dev/null || die "The pi group does not exist"
getent group dialout >/dev/null || die "The dialout group does not exist"
[ -d "$PI_HOME" ] || die "$PI_HOME does not exist"

if ! "$PYTHON" -c 'import serial; serial.Serial; serial.SerialException' >/dev/null 2>&1; then
    die "PySerial is unavailable to $PYTHON; install it with: sudo apt install python3-serial"
fi

SOURCE_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
LOGGER_SOURCE=$SOURCE_DIR/$LOGGER_SOURCE_NAME
SERVICE_SOURCE=$SOURCE_DIR/$SERVICE_SOURCE_NAME
[ -f "$LOGGER_SOURCE" ] || die "Missing logger source: $LOGGER_SOURCE"
[ -f "$SERVICE_SOURCE" ] || die "Missing service source: $SERVICE_SOURCE"

temporary_logger=$(mktemp) || die "Could not create a temporary normalized logger file"
temporary_service=
cleanup() {
    rm -f -- "$temporary_logger"
    if [ -n "$temporary_service" ]; then
        rm -f -- "$temporary_service"
    fi
}
trap cleanup 0
trap 'exit 1' HUP INT TERM

temporary_service=$(mktemp) || die "Could not create a temporary normalized service file"
normalize_lf() {
    source_file=$1
    normalized_file=$2
    tr -d '\r' < "$source_file" > "$normalized_file" ||
        die "Could not normalize line endings in $source_file"
    if cmp -s "$source_file" "$normalized_file"; then
        printf 'Checked LF line endings: %s\n' "$source_file"
    else
        printf 'Found CR bytes; converted line endings to LF: %s\n' "$source_file"
    fi
}

normalize_lf "$LOGGER_SOURCE" "$temporary_logger"
normalize_lf "$SERVICE_SOURCE" "$temporary_service"

install -d -o pi -g pi -m 0755 "$PI_HOME/Tools"
install -o pi -g pi -m 0755 "$temporary_logger" "$PI_HOME/Tools/$LOGGER_SOURCE_NAME"
install -o root -g root -m 0644 "$temporary_service" "/etc/systemd/system/$SERVICE_NAME.service"

systemctl daemon-reload
systemctl enable "$SERVICE_NAME.service"
if ! systemctl restart "$SERVICE_NAME.service"; then
    systemctl --no-pager --full status "$SERVICE_NAME.service" || true
    die "Could not start/restart $SERVICE_NAME.service; inspect its journal"
fi
if ! systemctl is-active --quiet "$SERVICE_NAME.service"; then
    systemctl --no-pager --full status "$SERVICE_NAME.service" || true
    die "$SERVICE_NAME.service is not active; inspect its journal"
fi

printf 'Installed and started %s.service. Logs are written to %s/CCT-logs.\n' \
    "$SERVICE_NAME" "$PI_HOME"
