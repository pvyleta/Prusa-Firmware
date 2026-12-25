# Issue 139: Z tone cancelling, sound as heard
On the laptop, folder mk3s-fw-test\z-tone-139 (uses ..\printer_tests\sound_test.py for the microphone):
1. `python -m venv --system-site-packages venv` and `venv\Scripts\pip install mosqito matplotlib` (pyserial and sounddevice come from the system Python)
2. `venv\Scripts\python ztone139.py` = dry run on a simulated printer, opens nothing
3. When the coordinator has given the port and the owner has said that the bed is clear (steel sheet on, headset microphone in place):
   `venv\Scripts\python ztone139.py --go --bed-clear` (add `--build <hash>`, default adb3b5404, if another build is on the printer). About 11 minutes of Z moves, no heat.
A file named STOP in the folder stops it (M112). report.txt has the RESULT lines; keep the wav files.
ear.py = the scoring (ISO 532-1 loudness, DIN 45692 sharpness, tones); checked: 1 kHz at 40 dB SPL gives 1.0 sone.
