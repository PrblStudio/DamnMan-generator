@echo off
chcp 65001 >nul
setlocal EnableExtensions
title 沙丁魚合唱團 Sardine Choir 安裝程式

rem VST3 要放到 Program Files，需要系統管理員權限
net session >nul 2>&1
if errorlevel 1 (
  echo 正在要求系統管理員權限...
  powershell -NoProfile -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
  exit /b
)

set "SRC=%~dp0Sardine Choir.vst3"
set "VST=%CommonProgramFiles%\VST3"
set "DST=%VST%\Sardine Choir.vst3"

if not exist "%SRC%" (
  echo [錯誤] 找不到「Sardine Choir.vst3」。請先把 zip 完整解壓縮，再執行這個檔案。
  pause
  exit /b 1
)

if not exist "%VST%" mkdir "%VST%"
if exist "%DST%" rmdir /s /q "%DST%"
xcopy /e /i /q /y "%SRC%" "%DST%" >nul
if errorlevel 1 (
  echo [錯誤] 複製失敗。請先關閉錄音軟體再試一次，或手動把「Sardine Choir.vst3」複製到 %VST%
  pause
  exit /b 1
)

echo 安裝完成。請重新開啟錄音軟體並掃描外掛，名稱是「Sardine Choir」，廠牌 PrblStudio。
pause
