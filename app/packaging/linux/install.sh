#!/bin/sh
# Installs AirLink's desktop integration for the current user (no root):
#   - an application menu entry (and "Open with" for any file)
#   - "Send with AirLink" ("AirLink ile gönder" in Turkish) in Dolphin's (KDE) right-click menu
#   - "Paste from AirLink" ("AirLink'ten yapıştır") there on a folder and a folder's empty space:
#     the files copied in AirLink, or else the files that came last, pasted in that folder
#   - scripts of those names in Files' (GNOME Nautilus) Scripts menu, in the system's language
#   - Ctrl+Alt+V (KDE Plasma): the text that came last, pasted where you type
#   - the icon
#   - an "AirLink" panel widget (KDE Plasma 6): AirLink's tray panel from an icon of its own
# Usage: install.sh [/path/to/airlink]     (default: the release archive's airlink next to this
#                                           folder, else the source tree's build)
#        install.sh --uninstall
set -eu

here=$(cd "$(dirname "$0")" && pwd)
data=${XDG_DATA_HOME:-$HOME/.local/share}
desktop_file=$data/applications/dev.airlink.AirLink.desktop
service_menu=$data/kio/servicemenus/airlink-send.desktop
paste_menu=$data/kio/servicemenus/airlink-paste.desktop
shortcut_file=$data/kglobalaccel/dev.airlink.AirLink.paste.desktop
# The system's language, as AirLink reads it: Turkish, else English. Nautilus names a script by
# its file, so that one is in the system's language; the .desktop files carry both.
lang=
for v in "${LANGUAGE:-}" "${LC_ALL:-}" "${LC_MESSAGES:-}" "${LANG:-}"; do
    case $v in ""|C|POSIX) ;; *) lang=$v; break ;; esac
done
case $lang in
    tr*) send_label="AirLink ile gönder" paste_label="AirLink'ten yapıştır" ;;
    *) send_label="Send with AirLink" paste_label="Paste from AirLink" ;;
esac
scripts=$data/nautilus/scripts
nautilus_script="$scripts/$send_label"
nautilus_paste="$scripts/$paste_label"
icon=$data/icons/hicolor/scalable/apps/airlink.svg

refresh() {
    command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database -q "$data/applications" || true
    command -v kbuildsycoca6 >/dev/null 2>&1 && kbuildsycoca6 --noincremental >/dev/null 2>&1 || true
}

if [ "${1:-}" = "--uninstall" ]; then
    rm -f "$desktop_file" "$service_menu" "$paste_menu" "$shortcut_file" "$scripts/Send with AirLink" "$scripts/AirLink ile gönder" \
        "$scripts/Paste from AirLink" "$scripts/AirLink'ten yapıştır" "$icon" "${XDG_CONFIG_HOME:-$HOME/.config}/autostart/dev.airlink.AirLink.desktop"
    command -v kpackagetool6 >/dev/null 2>&1 && kpackagetool6 --type Plasma/Applet --remove dev.airlink.panel >/dev/null 2>&1 || true
    for action in pasteText copyFiles; do
        command -v gdbus >/dev/null 2>&1 && gdbus call --session --dest org.kde.kglobalaccel --object-path /kglobalaccel \
            --method org.kde.KGlobalAccel.unregister dev.airlink.AirLink.paste.desktop $action >/dev/null 2>&1 || true
    done
    refresh
    echo "AirLink desktop integration removed."
    exit 0
fi

if [ -n "${1:-}" ]; then
    bin=$1
elif [ -x "$here/../airlink" ]; then
    bin=$here/../airlink           # the release archive: packaging/ next to the binary
else
    bin=$here/../../build/airlink  # the source tree: app/packaging/linux and app/build
fi
dir=$(dirname "$bin")
[ -d "$dir" ] && [ -x "$bin" ] || { echo "AirLink binary not found: $bin (pass its path: install.sh /path/to/airlink)" >&2; exit 1; }
bin=$(cd "$dir" && pwd)/$(basename "$bin")

mkdir -p "$(dirname "$desktop_file")" "$(dirname "$service_menu")" "$(dirname "$nautilus_script")" "$(dirname "$icon")" \
    "$(dirname "$shortcut_file")"
cp "$here/airlink.svg" "$icon"

cat > "$desktop_file" <<DESKTOP
[Desktop Entry]
Type=Application
Name=AirLink
GenericName=File sharing
GenericName[tr]=Dosya paylaşımı
Comment=Share files and the clipboard between your devices
Comment[tr]=Cihazlarınız arasında dosya ve pano paylaşın
Exec="$bin" --send %F
Icon=airlink
Terminal=false
Categories=Network;FileTransfer;
MimeType=application/octet-stream;inode/directory;
StartupWMClass=airlink
DESKTOP

# Dolphin: Plasma 6 runs service menus only when the file is executable.
cat > "$service_menu" <<MENU
[Desktop Entry]
Type=Service
MimeType=all/allfiles;inode/directory;
Actions=sendWithAirLink
X-KDE-Priority=TopLevel

[Desktop Action sendWithAirLink]
Name=Send with AirLink
Name[tr]=AirLink ile gönder
Icon=airlink
Exec="$bin" --send %F
MENU
chmod +x "$service_menu"

# On a folder, and on the empty space of the folder shown (Dolphin gives it that folder).
cat > "$paste_menu" <<MENU
[Desktop Entry]
Type=Service
MimeType=inode/directory;
Actions=pasteFromAirLink
X-KDE-Priority=TopLevel

[Desktop Action pasteFromAirLink]
Name=Paste from AirLink
Name[tr]=AirLink'ten yapıştır
Icon=airlink
Exec="$bin" --paste-here %f
MENU
chmod +x "$paste_menu"

# KDE Plasma's global shortcuts (System Settings > Shortcuts > AirLink can change it).
cat > "$shortcut_file" <<SHORTCUT
[Desktop Entry]
Type=Application
Name=AirLink
Icon=airlink
Exec="$bin"
NoDisplay=true
Actions=pasteText;copyFiles

[Desktop Action pasteText]
Name=Paste the text that came last
Name[tr]=Son gelen metni yapıştır
Exec="$bin" --paste-text
X-KDE-Shortcuts=Ctrl+Alt+V

[Desktop Action copyFiles]
Name=Copy the selected files
Name[tr]=Seçili dosyaları kopyala
Exec="$bin" --copy-files
X-KDE-Shortcuts=Ctrl+Alt+C
SHORTCUT
# (Plasma reads that file at its next start: registered now too, where it runs.
# 201326678: Qt's Ctrl+Alt+V. A shortcut the user changed is kept: SetPresent only.)
if command -v gdbus >/dev/null 2>&1; then
    case $lang in
        tr*) paste_text_label="Son gelen metni yapıştır" copy_files_label="Seçili dosyaları kopyala" ;;
        *) paste_text_label="Paste the text that came last" copy_files_label="Copy the selected files" ;;
    esac
    kga() { m=$1; shift; gdbus call --session --dest org.kde.kglobalaccel --object-path /kglobalaccel --method "org.kde.KGlobalAccel.$m" "$@" >/dev/null 2>&1; }
    # (201326678, 201326659: Qt's Ctrl+Alt+V, Ctrl+Alt+C)
    for entry in "pasteText|$paste_text_label|201326678" "copyFiles|$copy_files_label|201326659"; do
        action=${entry%%|*} rest=${entry#*|}
        label=${rest%%|*} code=${rest#*|}
        id="['dev.airlink.AirLink.paste.desktop','$action','AirLink','$label']"
        if kga doRegister "$id"; then
            current=$(gdbus call --session --dest org.kde.kglobalaccel --object-path /kglobalaccel \
                --method org.kde.KGlobalAccel.shortcutKeys "$id" 2>/dev/null || true)
            case $current in *"[]"*|"") kga setShortcutKeys "$id" "[([$code,0,0,0],)]" 2 || true ;; esac
        fi
    done
fi

rm -f "$scripts/Send with AirLink" "$scripts/AirLink ile gönder"  # (one in the other language, from before)
cat > "$nautilus_script" <<SCRIPT
#!/bin/sh
# Nautilus gives the selection one path per line.
IFS='
'
exec "$bin" --send \$NAUTILUS_SCRIPT_SELECTED_FILE_PATHS
SCRIPT
chmod +x "$nautilus_script"

rm -f "$scripts/Paste from AirLink" "$scripts/AirLink'ten yapıştır"
cat > "$nautilus_paste" <<SCRIPT
#!/bin/sh
# A folder chosen, else the folder shown (a file:// URI).
dir=\$(printf '%s' "\$NAUTILUS_SCRIPT_SELECTED_FILE_PATHS" | head -n 1)
[ -d "\$dir" ] || dir=\$NAUTILUS_SCRIPT_CURRENT_URI
exec "$bin" --paste-here "\$dir"
SCRIPT
chmod +x "$nautilus_paste"

# Plasma 6 panel widget: its click runs this binary with --panel X Y (the path goes into QML in
# single quotes: one with a quote or backslash is left out).
case $bin in *\'*|*\"*|*\\*) widget_ok=no ;; *) widget_ok=yes ;; esac
if [ "$widget_ok" = yes ] && command -v kpackagetool6 >/dev/null 2>&1; then
    widget=$(mktemp -d)
    cp -r "$here/plasmoid/." "$widget/"
    escaped=$(printf '%s' "$bin" | sed 's/[&|]/\\&/g')
    sed -i "s|@AIRLINK_BIN@|$escaped|" "$widget/contents/ui/main.qml"
    if kpackagetool6 --type Plasma/Applet --show dev.airlink.panel >/dev/null 2>&1; then
        kpackagetool6 --type Plasma/Applet --upgrade "$widget" >/dev/null
    else
        kpackagetool6 --type Plasma/Applet --install "$widget" >/dev/null
    fi
    rm -rf "$widget"
    plasmoid_note="  Plasma: right-click the panel > Add Widgets > AirLink"
fi

refresh
echo "AirLink desktop integration installed for $bin"
echo "  Dolphin: right-click a file > $send_label"
echo "  Dolphin: right-click a folder or a folder's empty space > $paste_label"
echo "  Files (Nautilus): right-click > Scripts > $send_label, $paste_label"
echo "  KDE Plasma: Ctrl+Alt+C copies the selected files for another computer; Ctrl+Alt+V pastes there (or the text that came last)"
[ -n "${plasmoid_note:-}" ] && echo "$plasmoid_note" || true
