# How Cadence Works

Cadence measures typing speed across all Windows applications and displays it in a floating widget and a system tray icon. This document describes the behaviour of `main.c`.

## Contents

1. [Architecture](#1-architecture)
2. [Startup](#2-startup)
3. [Key press processing](#3-key-press-processing)
4. [Session lifecycle](#4-session-lifecycle)
5. [Speed calculation](#5-speed-calculation)
6. [User interface](#6-user-interface)
7. [Shutdown](#7-shutdown)

## 1. Architecture

The keyboard hook and all windows are served by the main thread. Counting and speed calculation run on Windows thread pool threads.

```mermaid
flowchart LR
    KB([Keyboard]) --> HOOK
    subgraph MAIN[Main thread]
        HOOK[LowLevelKeyboardProc]
        WIDGET[WidgetWndProc]
        TRAY[TrayWndProc]
    end
    subgraph POOL[Thread pool]
        WORK[TypingWorkerCallback]
        LIVE[realTimeSpeed]
        TIMER[TimerCallback]
    end
    HOOK -->|submit| WORK
    WORK --> LIVE
    WORK -->|restart| TIMER
    LIVE -->|WM_WPM_UPDATE| WIDGET
    TIMER -->|WM_WPM_UPDATE| WIDGET
```

### Shared state

| Name | Purpose |
|------|---------|
| `key_count` | Typing keys counted in the current session |
| `start_time` | Start of the current session in milliseconds |
| `g_lock` | Critical section guarding `key_count` and `start_time` |
| `g_DebounceTimer` | Timer that detects the end of a session |
| `g_hwnd` | Hidden window that receives tray icon messages |
| `g_widget` | Floating widget window |
| `g_iconTyping`, `g_iconIdle` | Green and gray tray icons |
| `g_dpi` | Screen DPI used for scaling |

## 2. Startup

```mermaid
flowchart TD
    A[Initialise lock and DPI settings] --> B[Create hidden window]
    B --> C[Create widget and place it on the taskbar]
    C --> D[Start 250 ms window timer]
    D --> E[Register console handler]
    E --> F[Create icons and add tray icon]
    F --> G[Create session timer]
    G --> H[Install keyboard hook]
    H --> I[Run message loop]
```

If a window, the session timer or the hook cannot be created, the program prints an error and exits.

The session timer is created before the hook so that no key press can reach a timer that does not exist. The message loop is required because Windows calls a low-level keyboard hook through the message queue of the thread that installed it.

## 3. Key press processing

```mermaid
flowchart TD
    A[Keyboard event] --> B{nCode < 0?}
    B -->|Yes| Z[CallNextHookEx]
    B -->|No| C{Event type}
    C -->|Key up| D[Mark key as released]
    C -->|Other| Z
    C -->|Key down| E{Already held?}
    E -->|Yes| Z
    E -->|No| F[Mark key as held]
    F --> G{Typing key?}
    G -->|No| Z
    G -->|Yes| H[Submit TypingWorkerCallback]
    H --> Z
    D --> Z
```

The hook does very little work, because a slow hook delays keyboard input for every application.

| Counted | Ignored |
|---------|---------|
| Letters and digits | Shift, Ctrl, Alt |
| Space | Enter, Tab, Backspace |
| Punctuation | Arrow and function keys |
| Number pad digits and operators | Keys held down (counted once) |

`TypingWorkerCallback` then performs these steps:

```mermaid
flowchart TD
    A[Acquire lock] --> B[Restart 5 s session timer]
    B --> C{First key of session?}
    C -->|Yes| D[Record start time]
    C -->|No| E[Increment key count]
    D --> E
    E --> F[Release lock]
    F --> G{First key of session?}
    G -->|Yes| H[Set tray icon to green]
    G -->|No| I[Call realTimeSpeed]
    H --> I
```

## 4. Session lifecycle

A session starts with the first typing key and ends after 5 seconds without one.

```mermaid
stateDiagram-v2
    [*] --> Idle
    Idle --> Typing: typing key
    Typing --> Typing: typing key, timer restarts
    Typing --> Finished: 5 s pause, session of 3 s or more
    Typing --> Idle: 5 s pause, session under 3 s
    Finished --> Typing: typing key
```

```mermaid
sequenceDiagram
    actor User
    participant Hook
    participant Worker
    participant Timer
    participant Widget

    loop Each typing key
        User->>Hook: Key down
        Hook->>Worker: Submit
        Worker->>Timer: Restart (5 s)
        Worker->>Widget: Live WPM
    end
    Note over User,Timer: No typing key for 5 s
    Timer->>Widget: Final WPM
```

## 5. Speed calculation

One word is taken as five characters.

```
WPM = (key_count / 5) / (elapsed_seconds / 60)
```

| | Live value | Final value |
|---|-----------|-------------|
| Function | `realTimeSpeed` | `TimerCallback` |
| When | After each typing key | After a 5 s pause |
| Elapsed time | Now minus start | Now minus start, minus 5 s |
| Under 3 s | Treated as 3 s | Session discarded |

The 3 second minimum prevents a few keys over a very short time from producing unrealistically high values.

Example: 100 keys over 30 seconds is 20 words in half a minute, or 40 WPM.

## 6. User interface

### Widget

The widget is a 128 x 32 layered window (at 96 DPI) placed at the left end of the taskbar. It can be dragged, and it is returned to the top of the window order every 250 ms unless a menu is open.

| State | Dot | Main value |
|-------|-----|------------|
| Typing | Green | Live WPM |
| Session finished | Gray | Final WPM |
| Idle or session discarded | Gray | `-- WPM` |

Once a session has finished, its result also appears dimmed on the left.

`paintWidget` redraws the widget whenever it receives a new value:

```mermaid
flowchart LR
    A[Black bitmap in memory] --> B[Draw text, separator and dot]
    B --> C[Set opacity from brightness]
    C --> D[UpdateLayeredWindow]
```

Black areas become transparent. Their opacity is set to 1 rather than 0 so that they still respond to the mouse.

### Tray icon

| Action | Result |
|--------|--------|
| Hover | Shows the live or last session speed |
| Left click | Hides or shows the widget |
| Right click | Opens the Exit menu |

Right clicking the widget opens the same menu. During typing the tooltip is updated at most every 500 ms.

## 7. Shutdown

```mermaid
flowchart TD
    A[Exit menu] --> C[Destroy hidden window]
    B[Ctrl+C] -->|WM_CLOSE| C
    C --> D[Message loop ends]
    D --> E[Remove keyboard hook]
    E --> F[Close session timer]
    F --> G[Destroy widget, remove tray icon, free resources]
```

The hook is removed first so that no new key press arrives during cleanup.