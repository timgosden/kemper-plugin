#!/bin/bash
# Double-click to install Player Link for this user.
cd "$(dirname "$0")" || exit 1
mkdir -p ~/Library/Audio/Plug-Ins/Components ~/Library/Audio/Plug-Ins/VST3
rm -rf ~/Library/Audio/Plug-Ins/Components/"Player Link.component" ~/Library/Audio/Plug-Ins/VST3/"Player Link.vst3"
cp -R "Player Link.component" ~/Library/Audio/Plug-Ins/Components/
cp -R "Player Link.vst3" ~/Library/Audio/Plug-Ins/VST3/
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/"Player Link.component" ~/Library/Audio/Plug-Ins/VST3/"Player Link.vst3" 2>/dev/null
killall -9 AudioComponentRegistrar 2>/dev/null
echo "Installed. Restart Logic and look under Audio FX > Audio Units > Norcoast Audio > Player Link on a guitar track."
