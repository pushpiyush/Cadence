# Cadence

#### Video Demo: 

#### Description:

![Cadence widget showing WPM on the taskbar](images/widget.png)

Cadence is a small Windows program, written in C, that shows my typing speed in words per minute (WPM) while I type in any application. Typing test websites only measure speed during a test, on text that they choose. Cadence measures the typing I do in other programs, so I can see my speed during ordinary work.

The program runs in the background. A small floating widget sits at the left end of the taskbar and shows the current WPM with a dot. The dot is green while I am typing and gray when I stop. After five seconds without a key press, the session ends, the final speed is shown, and it is remembered as the last result. That last result then appears as a dimmed number on the left of the widget, so I can compare it with my next session.

There is also an icon in the system tray. It changes between green and gray, and its tooltip shows the live speed or the last session's speed. Left clicking it hides or shows the widget. Right clicking the icon or the widget opens a menu with an Exit option. The widget can be dragged to any other place on the screen.

## How it works

Cadence installs a low-level keyboard hook using `SetWindowsHookExA`, so Windows tells it about key presses even when another program has focus. It counts letters, numbers, space, punctuation and number pad keys. Keys such as Shift, Enter, Backspace and the arrows are ignored, and holding a key down counts only once.

Speed is calculated in the usual way, where five characters are one word:

```
WPM = (keys / 5) / minutes
```

## Files

- `main.c` contains the whole program. `main` creates the windows, tray icon, timer and keyboard hook, then runs the message loop. `LowLevelKeyboardProc` filters key presses. `TypingWorkerCallback` counts them, restarts the timer and calls `realTimeSpeed` for the live value. `TimerCallback` calculates the final result of a session. `paintWidget` draws the widget, and `TrayWndProc` and `WidgetWndProc` handle clicks and window messages.
- `working.md` is my walkthrough of how the program works, with flowcharts showing which code runs on which thread.
- `functions.md` is my reference for the Windows functions, messages and data types used in the project.
- `.gitignore` keeps the compiled `wpm.exe` out of the repository.
- `README.md` is this file.

## Design choices

**Keeping the hook fast.** Windows waits for a keyboard hook to return before passing the key on. A slow hook would make the whole keyboard lag, so the hook only filters the key and hands the counting to a thread pool thread. Because several threads use the key count and start time, a critical section protects them.

**Ending a session with a timer.** Every typing key restarts a five second timer. It only fires when I stop typing. When calculating the final speed, those five seconds are subtracted so that the waiting time does not lower the result.

**Ignoring very short sessions.** Dividing a few keys by a tiny amount of time produced results such as 800 WPM. Sessions shorter than three seconds are therefore ignored, and the live value treats any shorter time as three seconds.

**Drawing from other threads.** Worker threads never draw the widget. They post a message to it, and the main thread does the drawing.

**A transparent widget.** I wanted the widget to look like part of the taskbar, so it has no background. It is drawn in memory on black, each pixel's brightness becomes its opacity, and the result is shown with `UpdateLayeredWindow`. The tray dots are also created in code, so no image files are needed.

**Privacy.** A keyboard hook can see every key, so Cadence only counts them. It does not store what I type, write any files or send anything over the network.

## Building and running

With GCC (MinGW) on Windows:

```
gcc main.c -o wpm.exe -lgdi32 -luser32 -lshell32
wpm.exe
```

To close it, choose Exit from the menu or press Ctrl+C in the console.

## Limitations

Cadence works only on Windows. Shortcuts such as Ctrl+C count their letter as typing. The last result is not saved after the program closes.

## AI use

I used ChatGPT to learn Windows functions and concepts, such as the low-level keyboard hook. I used Claude to modify parts of the code and UI, such as the tray icon and widget, and to help write and update the documentation, including this README.