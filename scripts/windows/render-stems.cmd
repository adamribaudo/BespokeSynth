@echo off
rem Render a Bespoke project offline into mix.wav plus one wav per sound source, in parallel.
rem   scripts\windows\render-stems.cmd <project.bsk> <length: 30 or 16bars> [-Out folder] [-Jobs n] [-Prefs file] [-Exe path]
rem See render-stems.ps1 for the details.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0render-stems.ps1" %*
