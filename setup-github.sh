#!/usr/bin/env bash
# Puts the iOS-style skin on your own GitHub fork of Tartarus6/sonix-player.
#
#   bash setup-github.sh [path-to-sonix-ios-theme.zip]
#
# With the GitHub CLI installed and signed in (gh auth login) it does everything.
# Without it, it prepares the folder and tells you the three commands left to run.
set -euo pipefail

UPSTREAM="Tartarus6/sonix-player"
ZIP="${1:-$HOME/Downloads/sonix-ios-theme.zip}"
BRANCH="ios-skin"
DIR="$HOME/sonix-player-skin"

command -v git >/dev/null   || { echo "Kailangan ng git:   sudo apt install git"; exit 1; }
command -v unzip >/dev/null || { echo "Kailangan ng unzip: sudo apt install unzip"; exit 1; }
[ -f "$ZIP" ] || { echo "Wala ang $ZIP. Ibigay ang path ng zip bilang unang argument."; exit 1; }

if [ -z "$(git config --global user.name || true)" ] || [ -z "$(git config --global user.email || true)" ]; then
	echo "Itakda muna ang pangalan at email para sa commits:"
	echo '  git config --global user.name  "Pangalan mo"'
	echo '  git config --global user.email "email@halimbawa.com"'
	exit 1
fi

if [ -e "$DIR" ]; then
	echo "Nandiyan na ang $DIR. Burahin o palitan ang pangalan muna."
	exit 1
fi

if command -v gh >/dev/null && gh auth status >/dev/null 2>&1; then
	echo "Fork at clone gamit ang gh..."
	WORK="$(mktemp -d)"
	cd "$WORK"
	gh repo fork "$UPSTREAM" --clone --default-branch-only
	mv "$WORK/sonix-player" "$DIR"
	cd "$DIR"
else
	echo "Walang gh (o hindi naka-login). Mag-fork ka muna sa browser:"
	echo "  https://github.com/$UPSTREAM  -> pindutin ang Fork"
	read -r -p "Ilagay ang URL ng fork mo (halimbawa https://github.com/pangalan/sonix-player.git): " URL
	git clone "$URL" "$DIR"
	cd "$DIR"
fi

git checkout -b "$BRANCH"
unzip -o -q "$ZIP"
git add -A

# Safety: never commit streaming keys or firmware images.
if git diff --cached --name-only | grep -E 'streaming-keys\.(ini|bin|key)$|\.upt$' >/dev/null; then
	echo "May streaming keys o .upt sa mga idadagdag. Huminto ako."
	exit 1
fi

git commit -q -m "Add an iOS-style skin and small apps

Home screen with dock, pages, widgets, search and wallpapers; lock screen with
playing card; Notes, Calculator, Calendar, Photos, 2048, Snake; Inter font;
light/dark grouped lists. See SKIN.md."
echo
echo "Handa na ang commit sa $DIR (branch $BRANCH)."

if command -v gh >/dev/null && gh auth status >/dev/null 2>&1; then
	git push -u origin "$BRANCH"
	echo "Tapos. Buksan ang repo mo sa GitHub:"
	gh repo view --web || true
else
	echo "Susunod, patakbuhin:"
	echo "  cd $DIR"
	echo "  git push -u origin $BRANCH"
	echo "(Hihingi ng username at token/password ng GitHub; gumamit ng Personal Access Token.)"
fi
