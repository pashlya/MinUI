#!/bin/sh
# PORTS.pak — OnionOS Ports & Apps launcher for MinUI (miyoomini)

PAK_DIR=$(dirname "$0")
PORT="$1"
PORT_NAME=$(basename "$PORT")

mkdir -p "$LOGS_PATH"
LOG_FILE="$LOGS_PATH/PORTS.txt"

# Ensure Onion's hardcoded /mnt/SDCARD/Emu/PORTS/ helper paths exist and point to our shims
mkdir -p "$SDCARD_PATH/Emu/PORTS"
cp -f "$PAK_DIR/launch_standalone.sh" "$SDCARD_PATH/Emu/PORTS/launch_standalone.sh"
cp -f "$PAK_DIR/launch_retroarch.sh" "$SDCARD_PATH/Emu/PORTS/launch_retroarch.sh"
chmod a+x "$SDCARD_PATH/Emu/PORTS/launch_standalone.sh" "$SDCARD_PATH/Emu/PORTS/launch_retroarch.sh"

# Onion compatibility env vars
export sysdir="$SDCARD_PATH/.tmp_update"
export miyoodir="$SDCARD_PATH/miyoo"
export PORTS_PAK_DIR="$PAK_DIR"

{
	echo "=== PORTS.pak: $PORT_NAME ==="
	# Enable swap for memory-hungry ports (e.g. Undertale, Fallout, Balatro) on 128MB RAM Miyoo Mini
	needs-swap || true
	free -m 2>/dev/null || true
	cd "$(dirname "$PORT")" || exit 1
	chmod a+x "$PORT"
	"$PORT"
	RET=$?
	echo "=== EXIT ($RET): $PORT_NAME ==="
} > "$LOG_FILE" 2>&1

# Restore MinUI defaults after port exits
unset LD_PRELOAD
rm -f /tmp/audioserver_quit
if $IS_PLUS; then
	if ! pgrep -x audioserver >/dev/null 2>&1; then
		/customer/app/audioserver -60 &
	fi
fi
syncsettings.elf &
overclock.elf $CPU_SPEED_PERF 2>/dev/null
sync
