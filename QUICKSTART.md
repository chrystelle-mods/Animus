Start

Double-click D:\Development\ChatterboxTTS\Start-Chatterbox.bat.
Wait for Running on local URL: http://127.0.0.1:7860 (about a minute, because the server tests a warm-up line on the GPU first).
Start it before launching Skyrim, and keep the window open while you play.

Stop

Press Ctrl+C in that window, or close it.

Options (run from PowerShell)

D:\Development\ChatterboxTTS\Start-Chatterbox.ps1 -Port 7861
D:\Development\ChatterboxTTS\Start-Chatterbox.ps1 -Standard

-Port changes the port; if you use it, change SkyrimNet's Chatterbox endpoint to match. -Standard runs the non-Turbo model, which is slower and doesn't use the sound tags.