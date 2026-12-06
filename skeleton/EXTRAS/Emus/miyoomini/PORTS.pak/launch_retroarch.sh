#!/bin/sh
# MinUI-adapted OnionOS launch_retroarch.sh — bridges libretro ports to minarch.elf

GameName="$1"
Core="$2"
RomDir="/mnt/SDCARD/Roms/PORTS/Games/$3"
RomFile="$4"
Arguments="$5"
KillAudioserver="$6"
PerformanceMode="$7"

echo ":: LIBRETRO PORT: $GameName (core=$Core)"

RomFullPath=""
if [ -n "$RomFile" ]; then
	if [ ! -d "$RomDir" ] || ! find "$RomDir" -maxdepth 1 -type f -iname "$RomFile" | grep -q .; then
		echo "ERROR: $RomFile is missing in Roms/PORTS/Games/$3"
		say.elf "Missing port data: $RomFile" 2>/dev/null || true
		sleep 2
		exit 1
	fi
	RomFullPath="$RomDir/$RomFile"
fi

# Locate libretro core: MinUI system cores -> PORTS.pak/cores -> Onion RetroArch cores
CORE_SO=""
for dir in "$CORES_PATH" "/mnt/SDCARD/Emus/miyoomini/PORTS.pak/cores" "/mnt/SDCARD/RetroArch/.retroarch/cores"; do
	if [ -f "$dir/${Core}_libretro.so" ]; then
		CORE_SO="$dir/${Core}_libretro.so"
		break
	fi
done

if [ -z "$CORE_SO" ]; then
	echo "ERROR: core ${Core}_libretro.so not found"
	say.elf "Missing core: ${Core}_libretro.so" 2>/dev/null || true
	sleep 2
	exit 1
fi

mkdir -p "$BIOS_PATH/PORTS" "$SAVES_PATH/PORTS"
export HOME="$USERDATA_PATH"
cd "$HOME" || exit 1

if [ -n "$RomFullPath" ]; then
	minarch.elf "$CORE_SO" "$RomFullPath"
else
	minarch.elf "$CORE_SO"
fi
