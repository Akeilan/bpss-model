#!/bin/bash
# 3D Modeler release checks, run on the release PC itself (Ubuntu 24.04; releases are 24.04 only):
# unit tests and the .deb, the click-everything audit and the desktop-theme runs on the source
# build, the packaged binary's audit and settings carry-over, and a Wayland pass when Weston is
# installed. Everything is relative to this repository; no chroots, no root.
#
#   tools/release.sh                 # the .deb goes to ../build (beside the suite's other debs)
#   OUT=/some/dir XD=96 tools/release.sh
#
# Not done here, because it needs root in a throwaway 24.04 system: installing the .deb over the
# last folio-gable and cleanly, and the MIME handler registration that dpkg triggers. The steps
# are listed under "installed package" below.
set -u
R="$(cd "$(dirname "$0")/.." && pwd)"   # this repository, wherever it is checked out (G7-32)
V=$(grep -oP 'project\(Gable VERSION \K[0-9.]+' "$R/CMakeLists.txt")
OUT="${OUT:-$(dirname "$R")/build}"
XD="${XD:-96}"
LOCK="${XDG_RUNTIME_DIR:-/tmp}/bpss-heavy.lock"
mkdir -p "$OUT"
pgrep -f "Xvfb :$XD" >/dev/null || { rm -f /tmp/.X$XD-lock /tmp/.X11-unix/X$XD; setsid -f Xvfb :$XD -screen 0 1600x1000x24 -nolisten tcp </dev/null >/dev/null 2>&1; sleep 1; }

echo "== build + unit tests (24.04)"
LOG="$(mktemp)"
"$R/packaging/build-deb.sh" "$OUT" >"$LOG" 2>&1; tail -2 "$LOG"
"$R/build-release/gable_tests" | tail -1 || exit 1
DEB="$OUT/bpss-model_${V}_amd64.deb"
ls -la "$DEB" || exit 1
SRCBIN="$R/build-release/bpss-model"
PKGBIN="$R/build-release/stage/usr/bin/bpss-model"   # the stripped binary that went into the .deb

run_audit() {  # binary env...
  local bin=$1; shift
  local H; H=$(mktemp -d)
  (cd "$H" && env DISPLAY=:$XD QT_QPA_PLATFORM=xcb HOME="$H/home" XDG_CONFIG_HOME="$H/cfg" "$@" timeout 5400 "$bin" --audit > "$H/audit.log" 2>&1)
  grep -E '^FAIL|passed, |peak memory' "$H/audit.log" | tail -25
  rm -rf "$H"
}
echo "== audit (source build, heavy lock)"
flock "$LOCK" bash -c "XD=$XD; $(declare -f run_audit); run_audit '$SRCBIN' BPSS_THEME=light"
echo "== desktop themes (source build)"
for combo in dark:light dark:dark colour:light colour:dark; do
  echo "-- desktop $combo"
  run_audit "$SRCBIN" GABLE_DESKTOP_THEME=${combo%%:*} BPSS_THEME=${combo#*:} AUDIT_ONLY=desktoptheme
done

echo "== packaged binary"
dpkg-deb -f "$DEB" Package Version Conflicts Replaces
run_audit "$PKGBIN" BPSS_THEME=light AUDIT_QUICK=1
run_audit "$PKGBIN" GABLE_DESKTOP_THEME=colour BPSS_THEME=light AUDIT_ONLY=desktoptheme
# the settings, materials and file-type default made under the old name carry over
H=$(mktemp -d); mkdir -p "$H/.config/Folio" "$H/.local/share/Folio/Folio Gable/materials"
printf '[General]\nautosaveMinutes=7\n' > "$H/.config/Folio/Folio Gable.conf"
echo m > "$H/.local/share/Folio/Folio Gable/materials/brick.mat"
printf '[Default Applications]\napplication/x-gable-model=folio-gable.desktop\n' > "$H/.config/mimeapps.list"
HOME=$H XDG_CONFIG_HOME=$H/.config XDG_DATA_HOME=$H/.local/share DISPLAY=:$XD timeout 15 "$PKGBIN" >/dev/null 2>&1   # on the X display: Qt's offscreen platform crashes on 24.04 without GL
grep -q autosaveMinutes=7 "$H/.config/bpss/bpss-model.conf" && [ -f "$H/.local/share/bpss/bpss-model/materials/brick.mat" ] && echo 'settings and materials carried over: ok' || echo 'FAIL settings or materials not carried over'
grep -q 'application/x-bpss-model=org.bpss.Model.desktop;' "$H/.config/mimeapps.list" && echo 'file-type default moved: ok' || echo "FAIL file-type default: $(cat "$H/.config/mimeapps.list")"
rm -rf "$H"

# installed package: needs root in a throwaway 24.04 system, so it is only listed here --
#   apt-get install ./folio-gable_2.10.1_amd64.deb, then apt-get install ./bpss-model_<V>_amd64.deb:
#   folio-gable must be gone; dpkg -r bpss-model and a clean install of the new .deb;
#   update-desktop-database /usr/share/applications, and mimeinfo.cache must have
#   application/x-bpss-model=org.bpss.Model.desktop; /usr/bin/bpss-model --audit with AUDIT_QUICK=1.
echo "-- installed-package checks: SKIP (need root in a throwaway 24.04 system; steps listed in this script)"

echo "== Wayland (packaged binary, 24.04)"
WL="$(dirname "$R")/suite/tests/wl.sh"   # the suite's checkout beside this one
if command -v weston >/dev/null && [ -x "$WL" ]; then
  H=$(mktemp -d)
  echo "-- wayland quick audit"
  (cd "$H" && DISPLAY=:$XD HOME="$H/home" XDG_CONFIG_HOME="$H/cfg" BPSS_THEME=light AUDIT_QUICK=1 timeout 1800 "$WL" "$PKGBIN" --audit > "$H/wl.log" 2>&1)
  grep -E '^FAIL|passed, |peak memory' "$H/wl.log" | tail -25
  for combo in dark:light colour:dark; do
    echo "-- wayland $combo"
    (cd "$H" && DISPLAY=:$XD HOME="$H/home" XDG_CONFIG_HOME="$H/cfg" GABLE_DESKTOP_THEME=${combo%%:*} BPSS_THEME=${combo#*:} AUDIT_ONLY=desktoptheme,dark timeout 1800 "$WL" "$PKGBIN" --audit > "$H/wl.log" 2>&1)
    grep -E '^FAIL|passed, |peak memory' "$H/wl.log" | tail -25
  done
  rm -rf "$H"
else
  echo "-- SKIP: Wayland needs weston and qt6-wayland installed, and $WL"
fi
