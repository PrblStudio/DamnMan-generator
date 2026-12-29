@echo off
chcp 65001 >nul
title 沙丁魚合唱團 AI 安裝程式
rem 只裝到目前使用者的資料夾，不需要系統管理員權限
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0Install-AI.ps1"
pause
