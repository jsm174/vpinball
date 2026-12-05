#!/bin/sh
set -eu

BASE="${VPX_MCP_BASE:-https://github.com/jsm174/vpinball/releases/download/mcp-latest}"
MCP_URL="http://127.0.0.1:2114/mcp"
JSMEDIA_REPO="${VPX_JSMEDIA_REPO:-vpinball/vpx-jsmedia-plugin}"
PARTS_URL="${VPX_PARTS_URL:-${BASE}/pinball-parts-vpz.zip}"
APP="VPinballX_BGFX.app"

step() {
  printf '\n==> %s\n' "$1"
}

download() {
  rm -f "$2"
  curl -fL --retry 3 --progress-bar -o "$2" "$1" && [ -s "$2" ]
}

wait_gone() {
  i=0
  while pgrep $1 "$2" > /dev/null 2>&1; do
    i=$((i + 1))
    if [ "${i}" -gt 10 ]; then
      pkill -9 $1 "$2" || true
      break
    fi
    sleep 1
  done
}

if [ "$(uname -s)" != "Darwin" ]; then
  echo "This updater is for macOS. On Windows use install.ps1." >&2
  exit 1
fi

if [ "$(uname -m)" != "arm64" ]; then
  echo "This build is for Apple silicon Macs only." >&2
  exit 1
fi

TMP=$(mktemp -d)
MNT="${TMP}/mnt"
cleanup() {
  hdiutil detach -quiet "${MNT}" > /dev/null 2>&1 || true
  rm -rf "${TMP}"
}
trap cleanup EXIT

VERSION=$(curl -fsSL "${BASE}/version.txt" || echo unknown)
PREF_VERSION=$(printf '%s' "${VERSION}" | sed -n 's/^\([0-9][0-9]*\.[0-9][0-9]*\)\..*/\1/p')
PREF="${HOME}/Library/Application Support/VPinballX/${PREF_VERSION:-10.9}"
step "Downloading VPinballX ${VERSION}"
if ! download "${BASE}/VPinballX_BGFX-mcp-macos-arm64.dmg" "${TMP}/vpx.dmg"; then
  echo "Could not download VPinballX from ${BASE}." >&2
  exit 1
fi

step "Closing VPinballX"
pkill -f "${APP}/Contents/MacOS" || true
wait_gone -f "${APP}/Contents/MacOS"

DEST="/Applications"
if [ ! -w "${DEST}" ]; then
  DEST="${HOME}/Applications"
  mkdir -p "${DEST}"
fi

step "Installing to ${DEST}/${APP}"
hdiutil attach -nobrowse -readonly -quiet -mountpoint "${MNT}" "${TMP}/vpx.dmg"
rm -rf "${DEST:?}/${APP}"
ditto "${MNT}/${APP}" "${DEST}/${APP}"
hdiutil detach -quiet "${MNT}"

step "Installing the JS Media plugin"
JSMEDIA_URL=$(curl -fsSL --retry 3 "https://api.github.com/repos/${JSMEDIA_REPO}/releases/latest" | sed -n 's/.*"browser_download_url": *"\([^"]*-macos-arm64\.tar\.gz\)".*/\1/p' | head -n 1)
if [ -z "${JSMEDIA_URL}" ]; then
  echo "No macOS package in the latest release of ${JSMEDIA_REPO}." >&2
  exit 1
fi
if ! download "${JSMEDIA_URL}" "${TMP}/jsmedia.tar.gz"; then
  echo "Could not download the JS Media plugin from ${JSMEDIA_URL}." >&2
  exit 1
fi
mkdir -p "${PREF}/plugins"
rm -rf "${PREF}/plugins/jsmedia"
tar xzf "${TMP}/jsmedia.tar.gz" -C "${PREF}/plugins"
INI="${PREF}/VPinballX.ini"
if ! grep -q '^\[Plugin\.JSMedia\]' "${INI}" 2> /dev/null; then
  printf '\n[Plugin.JSMedia]\nEnable = 1\n' >> "${INI}"
else
  awk '/^\[/ { inside = ($0 ~ /^\[Plugin\.JSMedia\]/) } inside && /^Enable[ \t]*=[ \t]*\r?$/ { print "Enable = 1"; next } { print }' "${INI}" > "${TMP}/VPinballX.ini"
  cat "${TMP}/VPinballX.ini" > "${INI}"
fi

step "Enabling the MCP server"
if ! grep -q '^\[MCP\]' "${INI}" 2> /dev/null; then
  printf '\n[MCP]\nEnable = 1\n' >> "${INI}"
else
  awk '
    function flush() { if (inside && !done) { print "Enable = 1"; done = 1 } }
    /^\[/ { flush(); inside = ($0 ~ /^\[MCP\]/) }
    inside && /^Enable[ \t]*=/ { print "Enable = 1"; done = 1; next }
    { print }
    END { flush() }' "${INI}" > "${TMP}/VPinballX.ini"
  cat "${TMP}/VPinballX.ini" > "${INI}"
fi

step "Installing the parts library"
if download "${PARTS_URL}" "${TMP}/parts.zip" && unzip -tq "${TMP}/parts.zip" > /dev/null 2>&1; then
  LIBRARY="${PREF}/library/pinball-parts"
  rm -rf "${LIBRARY}"
  mkdir -p "${LIBRARY}"
  unzip -q "${TMP}/parts.zip" -d "${LIBRARY}"
  if ! grep -q '^\[Editor\]' "${INI}" 2> /dev/null; then
    printf '\n[Editor]\nPartLibraryFolders = %s\n' "${LIBRARY}" >> "${INI}"
  else
    awk -v lib="${LIBRARY}" '
      function flush() { if (inside && !done) { print "PartLibraryFolders = " lib; done = 1 } }
      /^\[/ { flush(); inside = ($0 ~ /^\[Editor\]/) }
      inside && /^PartLibraryFolders[ \t]*=/ {
        value = $0
        sub(/^PartLibraryFolders[ \t]*=[ \t]*/, "", value)
        sub(/\r$/, "", value)
        if (index(";" value ";", ";" lib ";") == 0)
          value = (value == "" ? lib : value ";" lib)
        print "PartLibraryFolders = " value
        done = 1
        next
      }
      { print }
      END { flush() }' "${INI}" > "${TMP}/VPinballX.ini"
    cat "${TMP}/VPinballX.ini" > "${INI}"
  fi
else
  echo "The parts library is not available, skipping."
fi

step "Starting the live editor"
open -n "${DEST}/${APP}" --args -LiveEdit
i=0
until curl -fs -o /dev/null "http://127.0.0.1:2114/health"; do
  i=$((i + 1))
  if [ "${i}" -gt 60 ]; then
    echo "VPinballX did not answer on port 2114 yet, continuing anyway."
    break
  fi
  sleep 1
done

if [ "${VPX_AGENT:-claude}" = "codex" ]; then
  CODEX=""
  if command -v codex > /dev/null 2>&1; then
    CODEX=$(command -v codex)
  elif [ -x "${HOME}/.local/bin/codex" ]; then
    CODEX="${HOME}/.local/bin/codex"
  else
    step "Installing Codex"
    curl -fsSL https://chatgpt.com/codex/install.sh | sh
    CODEX="${HOME}/.local/bin/codex"
  fi

  step "Connecting Codex to VPinballX"
  "${CODEX}" mcp remove vpx > /dev/null 2>&1 || true
  "${CODEX}" mcp add vpx --url "${MCP_URL}"

  printf '\nDone. VPinballX %s is running and Codex is connected. Start a new Codex session to use it.\n' "${VERSION}"
  exit 0
fi

CLAUDE=""
if command -v claude > /dev/null 2>&1; then
  CLAUDE=$(command -v claude)
elif [ -x "${HOME}/.local/bin/claude" ]; then
  CLAUDE="${HOME}/.local/bin/claude"
else
  step "Installing Claude Code"
  curl -fsSL https://claude.ai/install.sh | bash
  CLAUDE="${HOME}/.local/bin/claude"
fi

step "Connecting Claude to VPinballX"
"${CLAUDE}" mcp remove --scope user vpx > /dev/null 2>&1 || true
"${CLAUDE}" mcp add --transport http --scope user vpx "${MCP_URL}"

if [ -d "/Applications/Claude.app" ]; then
  step "Restarting Claude"
  pkill -x Claude || true
  wait_gone -x Claude
  open -a Claude
fi

printf '\nDone. VPinballX %s is running and Claude is connected.\n' "${VERSION}"
