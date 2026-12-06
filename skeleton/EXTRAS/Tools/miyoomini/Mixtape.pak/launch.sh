#!/bin/sh
# Mixtape.pak — Launch Mixtape port store on MinUI (miyoomini)

APP_DIR="$SDCARD_PATH/App/Mixtape"
PORTS_SYNC="$SDCARD_PATH/Emus/miyoomini/PORTS.pak/sync-ports.sh"

mkdir -p "$LOGS_PATH"
LOG_FILE="$LOGS_PATH/Mixtape.txt"

if [ ! -f "$APP_DIR/launch.sh" ]; then
	say.elf "Mixtape not found in /App/Mixtape" 2>/dev/null || true
	sleep 2
	exit 1
fi

# Keep brightness & volume synced while Mixtape runs
while :; do
	syncsettings.elf
done &
SYNC_PID=$!

{
	cd "$APP_DIR" || exit 1
	chmod a+x "$APP_DIR/launch.sh" "$APP_DIR/mixtape"
	"$APP_DIR/launch.sh"
} > "$LOG_FILE" 2>&1

kill $SYNC_PID 2>/dev/null

# Auto-sync anything installed by Mixtape into /Roms/Ports (PORTS)/
if [ -x "$PORTS_SYNC" ]; then
	"$PORTS_SYNC"
fi

overclock.elf $CPU_SPEED_PERF 2>/dev/null
sync
