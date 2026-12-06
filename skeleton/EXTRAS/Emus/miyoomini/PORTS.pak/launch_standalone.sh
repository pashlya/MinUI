#!/bin/sh
# MinUI-adapted OnionOS launch_standalone.sh

GameName="$1"
GameDir="/mnt/SDCARD/Roms/PORTS/Games/$2"
GameExecutable="$3"
Arguments="$4"
GameDataFile="$5"
KillAudioserver="$6"
PerformanceMode="$7"

if [ -z "$GameDataFile" ]; then
	GameDataFile="$GameExecutable"
fi

echo ":: STANDALONE PORT: $GameName ($GameDir/$GameExecutable)"

if [ ! -d "$GameDir" ] || ! find "$GameDir" -maxdepth 2 -type f -iname "$GameDataFile" | grep -q .; then
	echo "ERROR: $GameDataFile is missing in Roms/PORTS/Games/$2"
	say.elf "Missing port files: $GameDataFile" 2>/dev/null || true
	sleep 2
	exit 1
fi

VOL_HELPER_PID=""
if [ "$KillAudioserver" = "1" ]; then
	# Save current MI_AO volume & mute before stopping audioserver
	curvol=$(awk '/LineOut/ {if (!printed) {gsub(",", "", $8); print $8; printed=1}}' /proc/mi_modules/mi_ao/mi_ao0 2>/dev/null)
	curmute=$(awk '/LineOut/ {if (!printed) {gsub(",", "", $6); print $6; printed=1}}' /proc/mi_modules/mi_ao/mi_ao0 2>/dev/null)
	[ -z "$curvol" ] && curvol=-12
	[ -z "$curmute" ] && curmute=0
	echo "Saved MI_AO audio: vol=${curvol}dB mute=${curmute}"

	unset LD_PRELOAD
	# Ask audioserver to exit cleanly via /tmp/audioserver_quit (calls MI_AO_DisableChn + MI_AO_Disable)
	touch /tmp/audioserver_quit
	i=0
	while [ $i -lt 10 ]; do
		pgrep -x audioserver >/dev/null 2>&1 || break
		sleep 0.1
		i=$((i + 1))
	done
	rm -f /tmp/audioserver_quit
	# Fallback kill if still alive
	killall audioserver audioserver.mod 2>/dev/null || true
	sleep 0.2
	killall -9 audioserver audioserver.mod 2>/dev/null || true

	# Unhook any WiFi daemons tainted by libpadsp.so
	for proc in wpa_supplicant udhcpc; do
		pid=$(pgrep -x "$proc" 2>/dev/null | head -n 1)
		if [ -n "$pid" ] && grep -q "libpadsp.so" "/proc/$pid/maps" 2>/dev/null; then
			kill -9 "$pid" 2>/dev/null || true
		fi
	done
	sleep 0.2

	# Wait for the port to enable mi_ao0 (LineOut appears), then restore saved volume & mute.
	# Also re-apply after 1s in case SDL2 (e.g. Fallout) overwrote volume from /appconfigs/system.json.
	(
		i=0
		while [ $i -lt 120 ]; do
			if grep -q "LineOut" /proc/mi_modules/mi_ao/mi_ao0 2>/dev/null; then
				sleep 0.3
				echo "set_ao_volume 0 ${curvol}dB" > /proc/mi_modules/mi_ao/mi_ao0
				echo "set_ao_volume 1 ${curvol}dB" > /proc/mi_modules/mi_ao/mi_ao0
				echo "set_ao_mute ${curmute}" > /proc/mi_modules/mi_ao/mi_ao0
				sleep 1
				echo "set_ao_volume 0 ${curvol}dB" > /proc/mi_modules/mi_ao/mi_ao0
				echo "set_ao_volume 1 ${curvol}dB" > /proc/mi_modules/mi_ao/mi_ao0
				echo "set_ao_mute ${curmute}" > /proc/mi_modules/mi_ao/mi_ao0
				break
			fi
			sleep 0.25
			i=$((i + 1))
		done
	) &
	VOL_HELPER_PID=$!
fi

if [ "$PerformanceMode" = "1" ]; then
	overclock.elf $CPU_SPEED_PERF 2>/dev/null || true
fi

ParasytePath=""
if [ -d "/mnt/SDCARD/Emus/miyoomini/PORTS.pak/lib/parasyte" ]; then
	ParasytePath="/mnt/SDCARD/Emus/miyoomini/PORTS.pak/lib/parasyte"
elif [ -d "/mnt/SDCARD/.tmp_update/lib/parasyte" ]; then
	ParasytePath="/mnt/SDCARD/.tmp_update/lib/parasyte"
fi

if [ -d "$GameDir/lib" ]; then
	export LD_LIBRARY_PATH="$GameDir/lib${ParasytePath:+:$ParasytePath}:$LD_LIBRARY_PATH"
elif [ -d "$GameDir/libs" ]; then
	export LD_LIBRARY_PATH="$GameDir/libs${ParasytePath:+:$ParasytePath}:$LD_LIBRARY_PATH"
elif [ -n "$ParasytePath" ]; then
	export LD_LIBRARY_PATH="$ParasytePath:$LD_LIBRARY_PATH"
fi

cd "$GameDir" || exit 1
export HOME="$GameDir"

eval "\"$GameDir/$GameExecutable\" $Arguments"

[ -n "$VOL_HELPER_PID" ] && kill $VOL_HELPER_PID 2>/dev/null || true
unset LD_PRELOAD
