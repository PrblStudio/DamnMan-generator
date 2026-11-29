@echo off
chcp 65001 >nul
setlocal EnableExtensions
title 電鰻發電機 DamnMan Generator 安裝程式
cd /d "%~dp0"

rem ---- 需要系統管理員權限（VST3 要放到 Program Files） ----
net session >nul 2>&1
if errorlevel 1 (
  echo 正在要求系統管理員權限...
  powershell -NoProfile -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
  exit /b
)

set "ROOT=%~dp0"
set "EXE=DamnMan Generator.exe"
set "APP=%LOCALAPPDATA%\DamnMan Generator"
set "VST=%CommonProgramFiles%\VST3"

echo ==========================================================
echo   電鰻發電機 DamnMan Generator 安裝程式
echo ==========================================================
echo.

if not exist "%ROOT%%EXE%" (
  echo [錯誤] 找不到「%EXE%」。請先把 zip 完整解壓縮，再執行這個檔案。
  pause & exit /b 1
)

echo [1/3] 安裝獨立程式（Discord / 遊戲用）...
if not exist "%APP%" mkdir "%APP%"
copy /y "%ROOT%%EXE%" "%APP%\%EXE%" >nul
powershell -NoProfile -ExecutionPolicy Bypass -Command "$d=[Environment]::GetFolderPath('Desktop'); $s=(New-Object -ComObject WScript.Shell).CreateShortcut($d+'\電鰻發電機 DamnMan Generator.lnk'); $s.TargetPath='%APP%\%EXE%'; $s.WorkingDirectory='%APP%'; $s.Save()"

echo [2/3] 安裝 VST3 插件（Ableton / FL Studio 等 DAW 用）...
if not exist "%VST%" mkdir "%VST%"
if exist "%VST%\DamnMan Generator.vst3" rmdir /s /q "%VST%\DamnMan Generator.vst3"
xcopy /e /i /q /y "%ROOT%DamnMan Generator.vst3" "%VST%\DamnMan Generator.vst3" >nul
if errorlevel 1 (
  echo [警告] VST3 複製失敗。可以手動把「DamnMan Generator.vst3」資料夾複製到 %VST%
)

echo [3/3] 檢查 VB-Cable...
powershell -NoProfile -Command "if (Get-CimInstance Win32_SoundDevice | Where-Object { $_.Name -like '*VB-Audio*' }) { exit 0 } else { exit 1 }"
if errorlevel 1 (
  echo.
  echo  還沒安裝 VB-Cable（Discord / 遊戲語音需要它），正在開啟下載頁...
  echo  下載「VBCABLE_Driver_Pack」並解壓縮，在 VBCABLE_Setup_x64.exe 上按右鍵
  echo  →「以系統管理員身分執行」→ Install Driver，裝完重新開機。
  echo  （只在 DAW 裡使用插件的話可以不用裝）
  start "" explorer.exe "https://vb-audio.com/Cable/"
)

echo.
echo ==========================================================
echo   安裝完成！
echo   - 桌面捷徑「電鰻發電機 DamnMan Generator」：Discord / 遊戲用
echo   - DAW 裡重新掃描插件，找「DamnMan Generator」(VST3)
echo ==========================================================
start "" "%APP%\%EXE%"
timeout /t 10 >nul
