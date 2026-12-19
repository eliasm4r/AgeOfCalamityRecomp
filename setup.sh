#!/bin/sh
# Opens the setup on Linux (needs python3 with tkinter: python3-tk on Debian and Ubuntu, tk on Arch and SteamOS).
cd "$(dirname "$0")" || exit 1
case " $* " in
    *" --prepare "*)   # RecompLauncher's Easy Setup: no window (no tkinter), the build itself from --prepare on
        while [ "$#" -gt 0 ] && [ "$1" != "--prepare" ]; do shift; done
        exec python3 -u tools/make_build.py "$@" ;;
esac
if ! python3 -c "import tkinter" 2>/dev/null; then
    echo "The setup needs tkinter: install python3-tk (Debian, Ubuntu) or tk (Arch, SteamOS, Fedora), then run it again."
    exit 1
fi
exec python3 setup/setup.py "$@"
