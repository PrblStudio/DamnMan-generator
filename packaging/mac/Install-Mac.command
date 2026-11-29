#!/bin/bash
# 電鰻發電機 DamnMan Generator — macOS installer
cd "$(dirname "$0")"
echo "=========================================================="
echo "  電鰻發電機 DamnMan Generator 安裝程式（會要求輸入電腦密碼）"
echo "=========================================================="
set -e
APP="DamnMan Generator.app"; AU="DamnMan Generator.component"; VST="DamnMan Generator.vst3"
for f in "$APP" "$AU" "$VST"; do
  [ -e "$f" ] || { echo "[錯誤] 找不到 $f，請先把 zip 完整解壓縮。"; read -n1 -r -p "按任意鍵結束"; exit 1; }
done

echo "[1/3] 安裝獨立程式到「應用程式」..."
sudo rm -rf "/Applications/$APP"
sudo cp -R "$APP" /Applications/
sudo xattr -dr com.apple.quarantine "/Applications/$APP" || true

echo "[2/3] 安裝 AU / VST3 插件..."
mkdir -p ~/Library/Audio/Plug-Ins/Components ~/Library/Audio/Plug-Ins/VST3
rm -rf ~/Library/Audio/Plug-Ins/Components/"$AU" ~/Library/Audio/Plug-Ins/VST3/"$VST"
cp -R "$AU" ~/Library/Audio/Plug-Ins/Components/
cp -R "$VST" ~/Library/Audio/Plug-Ins/VST3/
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/"$AU" ~/Library/Audio/Plug-Ins/VST3/"$VST" || true
killall -9 AudioComponentRegistrar >/dev/null 2>&1 || true

echo "[3/3] 檢查 BlackHole..."
if ! system_profiler SPAudioDataType 2>/dev/null | grep -qi blackhole; then
  echo "  還沒安裝 BlackHole（Discord / 遊戲語音需要它），正在開啟下載頁..."
  echo "  請下載安裝「BlackHole 2ch」，裝完重新開機。（只在 DAW 使用插件的話可以不用裝）"
  open "https://existential.audio/blackhole/"
fi

echo
echo "安裝完成！「應用程式」裡的 DamnMan Generator 是 Discord / 遊戲用；"
echo "DAW（Logic、Ableton 等）重新掃描插件後找「DamnMan Generator」。"
open "/Applications/$APP"
