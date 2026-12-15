# Benchmark: Fairly Comparing Windows and DelayOS on the Same PC

The goal is to record frame times for both operating systems on "the same PC, the same game, the same scene, and the same settings", and to compute average FPS / 1% low / 0.1% low with **the same formulas**. DelayOS ships `delay-bench` for this. CSV files recorded on Windows (PresentMon, CapFrameX) are also calculated with `delay-bench`, so there are no differences caused by each tool using a different formula.

## 1. What to Match Before Measuring

| Item | How to match it |
|---|---|
| Game version | Latest patch on both sides. For Steam games, confirm it is the same build. |
| Graphics settings | Match everything: resolution, preset, upscaler (DLSS/FSR) and its quality, ray tracing, and frame generation. Capture the settings screen. |
| Graphics API | If the game runs DX12 on Windows, run it with DX12 on DelayOS (Proton) as well. For games with a native Vulkan option, measure that separately one more time. |
| Display | Same monitor, same resolution and refresh rate. **V-Sync off, frame limit off.** VRR is either on for both or off for both. Use fullscreen (or borderless fullscreen) consistently. |
| Drivers | Latest GPU driver on both sides. Record the version. |
| Background | Close browsers, launchers, recording software, and overlays (Discord, GeForce Experience, etc.). On Windows, turn Game Mode on and set the power plan to "High performance" or "Balanced" (record which). On DelayOS, turn Gaming Mode (Meta+G) on. |
| Temperature | Keep the PC powered on for at least 10 minutes on both sides, at the same room temperature. Plug in laptops. |
| Shaders | **Discard the first run.** DelayOS compiles shaders on first launch, so play the same scene through once and start recording from the second run. Do the same single warm-up run on Windows. |
| BIOS | Same settings (PBO, XMP/EXPO, CPPC). Do not change them between the two OSes. |

Order of ease for reproducing the same scene: (1) the game's built-in benchmark -> (2) replay/demo playback -> (3) walking a fixed route for 60 seconds. Option (3) involves human input, so repeat it at least 5 times.

**Measure at least 3 times and use the middle value (median).** If the difference between runs exceeds 3%, re-measure that condition.

## 2. Recording on DelayOS

Recording is done by MangoHud (one line per frame, CSV).

**Steam games:** In a terminal, run

```bash
delay-bench steam -t 60 -w 30
```

and it prints a single line to put into the Steam launch options. Paste it into Game Properties > General > Launch Options, and it starts the game and automatically records for 60 seconds beginning 30 seconds later. To start and stop manually, press Left Shift+F2. Recordings are saved to `~/delay-bench/` as `<game>_<date>.csv`.

**Games or programs outside Steam:**

```bash
delay-bench run -t 60 -w 10 -n gamename -- ./game
```

**Calculating results:**

```bash
delay-bench parse ~/delay-bench/game_2026-11-26_21-03-10.csv
delay-bench sysinfo        # System info to paste into the report (kernel, drivers, scheduler, power mode)
```

The MangoHud on-screen display may stay on while measuring (the impact is usually under 1%). However, if you turned the overlay off on the Windows side, it is fairer to match that on DelayOS with `no_display`.

## 3. Recording on Windows

Use one of the two. Both tools save frame times as CSV.

**CapFrameX** (recommended, GUI)
1. Launch CapFrameX and select the game process in the Capture tab.
2. Set Capture time to 60 seconds and check the hotkey (default F11).
3. Press the hotkey when the chosen scene starts in the game.
4. Recordings are saved as JSON in `Documents\CapFrameX\Captures\`. In the Analysis tab, select the recording and export it with **Export > CSV(frametimes)**. It only needs to contain the `MsBetweenPresents` column.

**PresentMon** (command line, PowerShell as administrator)

```powershell
PresentMon-x64.exe --process_name game.exe --output_file C:\bench\game_win.csv --timed 60 --terminate_after_timed
```

Both the `MsBetweenPresents` column of PresentMon 1.x and the `FrameTime` column of 2.x are read.

Bring the CSV to DelayOS by USB or a shared folder. On a dual-boot system, you can also open the Windows partition from DelayOS and read it directly.

## 4. Comparing

For the Cyberpunk 2077 built-in benchmark, use the `frames.csv` from each run.
On Windows, look under `CD Projekt Red/Cyberpunk 2077/benchmarkResults` in Documents.
Disable frame generation on both systems and check the resolution and settings in each `summary.json`.
`delay-bench compare windows/frames.csv delayos/frames.csv` reads only the `Frame time (ms)` column.
The minimum FPS on the results screen and the calculated 1% low are different metrics.

```bash
# Compare in one go (the first file is the baseline)
delay-bench compare --process game.exe game_win.csv ~/delay-bench/game_2026-11-26_21-03-10.csv

# Show multiple recordings as a table
delay-bench table game_win_1.csv game_win_2.csv game_win_3.csv
delay-bench table ~/delay-bench/game_*.csv
```

If the recordings differ in length, trim to the same interval with `--skip` and `--duration` (for example `--skip 5 --duration 55`).

### Formulas

| Value | Formula |
|---|---|
| Average FPS | Number of frames ÷ total time (seconds). It is not the average of instantaneous FPS. |
| 1% low | The FPS of the 99th-percentile frame when frame times are sorted. Same definition as P1 in CapFrameX and "1% Min FPS" in the MangoHud summary. |
| 0.1% low | The FPS of the 99.9th-percentile frame (P0.1). In a 60-second recording it is determined by only a few frames, so it fluctuates from run to run. Use the median of at least 3 runs. |
| 1% low average | The average FPS of the slowest 1% of frames. `parse` also shows it in parentheses. When comparing with other sources, check which definition they use. |

## 5. Result Table Template

Fill in the system information with the output of `delay-bench sysinfo`.

```markdown
## System
| Item | Value |
|---|---|
| CPU / Motherboard / BIOS | |
| GPU | |
| Memory | |
| Storage | |
| Monitor | 2560x1440 @ 165 Hz, VRR off |
| Windows | 11 24H2 (build ), GPU driver , power: Balanced |
| DelayOS | 2026.11.26, kernel , Mesa/NVIDIA , package build: x86-64-v3, Gaming Mode on |

## Game A (DX12, 1440p High, upscaling off, built-in benchmark)
| OS | Run | Average FPS | 1% low | 0.1% low |
|---|---:|---:|---:|---:|
| Windows 11 | 1 | | | |
| Windows 11 | 2 | | | |
| Windows 11 | 3 | | | |
| **Windows 11 median** | | | | |
| DelayOS | 1 | | | |
| DelayOS | 2 | | | |
| DelayOS | 3 | | | |
| **DelayOS median** | | | | |
| **Difference (DelayOS ÷ Windows − 1)** | | % | % | % |

Notes: (Proton version, whether shaders were warmed up, anything unusual)
```

## 6. Reading the Results

- Treat differences within 3% as measurement error.
- If the average is similar but only the 1% low is lower, shader compilation may not have finished. Run the same scene once more and measure again.
- Results vary by game and GPU. DX12 games are known to sometimes score lower than on Windows on NVIDIA (the vkd3d-proton and NVIDIA driver combination), so report them separately by API.
- Games that use kernel anti-cheat do not run on DelayOS, so exclude them from the comparison.
- Conditions to vary on the DelayOS side: Gaming Mode on/off, CPU-tuned packages on/off (Driver app), proton-delayos vs. another Proton build, with or without `delay-game %command%`, and for X3D CPUs the X3D mode in `delay-bench sysinfo`. Change only one thing at a time.
