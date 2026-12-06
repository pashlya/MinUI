#!/bin/sh
# sync-ports.sh — Expose OnionOS Apps (/App/*) and Ports (/Roms/PORTS/*) in MinUI's /Roms/Ports (PORTS)/

SD="${SDCARD_PATH:-/mnt/SDCARD}"
DEST="$SD/Roms/Ports (PORTS)"
mkdir -p "$DEST"

# 1. Wrap OnionOS Apps (/mnt/SDCARD/App/<Name>/launch.sh), skipping Mixtape itself (launched from Tools)
if [ -d "$SD/App" ]; then
	for appdir in "$SD/App"/*; do
		[ -d "$appdir" ] || continue
		[ -f "$appdir/launch.sh" ] || continue
		name=$(basename "$appdir")
		case "$name" in
			Mixtape|.*) continue ;;
		esac
		wrapper="$DEST/$name.sh"
		cat > "$wrapper" <<EOF
#!/bin/sh
# Auto-generated wrapper for OnionOS App: $name
cd "$appdir" || exit 1
chmod a+x "$appdir/launch.sh"
exec "$appdir/launch.sh"
EOF
		chmod a+x "$wrapper"
	done
fi

# 2. Wrap OnionOS Ports (/mnt/SDCARD/Roms/PORTS/*.port and *.sh)
if [ -d "$SD/Roms/PORTS" ]; then
	for portfile in "$SD/Roms/PORTS"/*.port "$SD/Roms/PORTS"/*.sh; do
		[ -f "$portfile" ] || continue
		base=$(basename "$portfile")
		case "$base" in
			~*|.*) continue ;;
		esac
		name="${base%.*}"
		wrapper="$DEST/$name.sh"
		cat > "$wrapper" <<EOF
#!/bin/sh
# Auto-generated wrapper for OnionOS Port: $name
cd "$SD/Roms/PORTS" || exit 1
chmod a+x "$portfile"
exec "$portfile"
EOF
		chmod a+x "$wrapper"
	done
fi

sync
