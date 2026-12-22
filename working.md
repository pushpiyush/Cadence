# How the WPM tracker actually works (the chill version)

This is a walkthrough of the whole program, so you don't have to read the C file top to bottom. The flowcharts are in mermaid, so open this in something that renders it (GitHub, VS Code with a mermaid preview, etc.).

The short version: the program sits in the background, listens to every key you press on the whole PC, counts the typing keys, and shows how fast you are typing in a tiny floating widget. When you stop typing for 5 seconds it calls the session finished and remembers the final speed.

---

## 1. Who is running where? (read this first)

Most of the confusion in this program comes from the fact that **different pieces of code run on different threads**. Once you know who runs where, the rest makes sense.

| Thread | What runs on it |
|--------|-----------------|
| **Main thread** | `main`, the message loop, `LowLevelKeyboardProc` (the hook), `WidgetWndProc` (drawing), `TrayWndProc` (tray clicks) |
| **Thread pool threads** (Windows hands these out) | `TypingWorkerCallback`, `TimerCallback`, and so `realTimeSpeed` too |

Why split it like this? Because the keyboard hook is **very time sensitive**. Windows waits for the hook to return before it lets your key press go through to the actual app. If the hook is slow, your whole keyboard lags (and Windows can even silently remove the hook). So the hook does the bare minimum and hands the real work to another thread.

Because two threads can touch the same variables (`key_count`, `start_time`), there is a lock called `g_lock` (a `CRITICAL_SECTION`) to stop them stepping on each other.

And the threads never draw on the widget directly. They only **post a message** to it (`PostMessageA`), and the main thread does the drawing when it gets that message.

```mermaid
flowchart LR
    subgraph MAIN["Main thread"]
        A["message loop"]
        B["LowLevelKeyboardProc"]
        C["WidgetWndProc draws"]
        D["TrayWndProc clicks"]
    end
    subgraph POOL["Thread pool threads"]
        E["TypingWorkerCallback"]
        F["realTimeSpeed"]
        G["TimerCallback"]
    end
    B -- "TrySubmitThreadpoolCallback" --> E
    E --> F
    F -- "PostMessageA" --> C
    G -- "PostMessageA" --> C
```

---

## 2. Global stuff the whole program shares

| Variable | What it is |
|----------|-----------|
| `key_count` | how many typing keys were pressed in the current session |
| `start_time` | when the current session started (ms, from `GetTickCount64`) |
| `g_lock` | the lock protecting the two above |
| `g_DebounceTimer` | the 5 second timer that restarts on every key |
| `g_hwnd` | the hidden window, only exists so the tray icon has someone to send messages to |
| `g_widget` | the floating widget window |
| `g_iconIdle` / `g_iconTyping` | the gray and the green dot icons for the tray |
| `g_dpi` | the screen's DPI, used by `px()` to scale sizes |

Inside `WidgetWndProc` there are a few more that only the widget cares about:

| Variable | What it is |
|----------|-----------|
| `shown_wpm` | the big number on the widget (-1 means show `--`) |
| `last_wpm` | the wpm of the last finished session (dimmed number on the left) |
| `mode` | 0 = typing, 1 = session finished, 2 = idle |

---

## 3. Startup: what `main` does

Nothing fancy, it just builds everything and then sits in a loop forever.

```mermaid
flowchart TD
    A["program starts"] --> B["InitializeCriticalSection: create the lock"]
    B --> B2["SetProcessDPIAware and read the screen DPI"]
    B2 --> C["register class + create hidden window g_hwnd"]
    C --> D{"window created?"}
    D -- "no" --> X["print error and quit"]
    D -- "yes" --> E["register class + create the widget g_widget"]
    E --> F["placeWidget at the left end of the taskbar, start the 250 ms stay-on-top timer"]
    F --> G["SetConsoleCtrlHandler so ctrl+c closes it nicely"]
    G --> H["makeDotIcon x2: gray and green"]
    H --> I["Shell_NotifyIconA NIM_ADD: put the icon in the tray"]
    I --> J["CreateThreadpoolTimer: make the 5 second timer"]
    J --> K{"timer created?"}
    K -- "no" --> X
    K -- "yes" --> L["SetWindowsHookExA: install the keyboard hook"]
    L --> M{"hook installed?"}
    M -- "no" --> X
    M -- "yes" --> N["message loop: GetMessage / TranslateMessage / DispatchMessage"]
    N --> O["loop ends on WM_QUIT: cleanup and exit"]
```

A couple of things worth knowing:

- The **timer is created before the hook** on purpose. The moment the hook is installed, keys can start arriving. If the timer didn't exist yet, a key press would try to use a `NULL` timer and crash.
- The **message loop is not optional**. A low level keyboard hook only works if the thread that installed it keeps running a message loop. Windows delivers the hook calls through that loop. This is also where all the window messages (paint, tray clicks, our own wpm updates) get handled.
- The widget is created with `WS_EX_NOACTIVATE` and shown with `SWP_NOACTIVATE`, so it never steals focus from what you are typing in.
- Every 250 ms a `WM_TIMER` puts the widget back on top (skipped while a menu is open), so the taskbar doesn't cover it.

---

## 4. A key is pressed. What happens? (the main event)

Let's follow **one key press**, say you press `A`.

### 4.1 The whole chain

```mermaid
flowchart TD
    K["you press A"] --> H["Windows calls LowLevelKeyboardProc (main thread)"]
    H --> N{"nCode below 0?"}
    N -- "yes" --> P0["CallNextHookEx and return"]
    N -- "no" --> W{"wParam is WM_KEYDOWN?"}
    W -- "no" --> U{"WM_KEYUP or WM_SYSKEYUP?"}
    U -- "yes" --> CL["isDown for that key = FALSE"]
    U -- "no" --> PASS
    CL --> PASS
    W -- "yes" --> D{"isDown for that key already TRUE?"}
    D -- "yes (key is held)" --> PASS
    D -- "no" --> SET["isDown = TRUE"]
    SET --> T{"isTypingKey?"}
    T -- "no" --> PASS
    T -- "yes" --> SUB["TrySubmitThreadpoolCallback runs TypingWorkerCallback"]
    SUB --> PASS["CallNextHookEx: pass the key on to the next program"]
    SUB -.-> TW["TypingWorkerCallback (pool thread)"]
```

The hook itself finishes almost instantly. The interesting part is the dotted line: `TypingWorkerCallback` runs **at the same time** on another thread.

### 4.2 `LowLevelKeyboardProc` in plain words

1. If `nCode < 0`, Windows is telling us "don't touch this one", so we just forward it and return.
2. It looks at `wParam` to see if it's a key down or key up.
3. **Key down:** checks the `isDown[]` array. If the key is already marked as held, it's just the keyboard auto repeating, so we ignore it. This is how "holding a key counts as one key" works. If it's a fresh press, mark it as down, and if `isTypingKey()` says it's a typing key, submit `TypingWorkerCallback` to the thread pool.
4. **Key up:** mark it as not held anymore so the next press counts again.
5. Always end with `CallNextHookEx` so your key still reaches the app you're typing in.

Small detail: only `WM_KEYDOWN` is checked for presses, not `WM_SYSKEYDOWN`. That's the message you get when Alt is held, so Alt combos don't count as typing.

### 4.3 `isTypingKey`: what counts as typing

Just a bunch of range checks on the virtual key code:

- `0-9`, `A-Z`
- the numpad keys
- space
- the punctuation keys (`VK_OEM_*`)

Shift, ctrl, alt, enter, backspace, arrows, F keys, all of that returns 0 and is ignored.

### 4.4 `TypingWorkerCallback`: runs on a pool thread, once per key

```mermaid
flowchart TD
    A["TypingWorkerCallback starts"] --> B["EnterCriticalSection: grab the lock"]
    B --> C["SetThreadpoolTimer: restart the 5 second countdown"]
    C --> D{"key_count == 0? (first key of the session)"}
    D -- "yes" --> E["start_time = now, first_key = 1"]
    D -- "no" --> F["first_key = 0"]
    E --> G["InterlockedIncrement key_count"]
    F --> G
    G --> H["LeaveCriticalSection: release the lock"]
    H --> I{"first_key?"}
    I -- "yes" --> J["setTrayIcon: tray dot turns green"]
    I -- "no" --> K
    J --> K["realTimeSpeed()"]
```

Two things to notice:

- **The timer reset is the whole "has the person stopped typing?" trick.** The timer is set to fire in 5 seconds. Every key press pushes it back to 5 seconds again. As long as you keep typing it never gets to fire. The moment you stop for 5 seconds, it fires. (This pattern is called a *debounce*.)
- Everything that touches `key_count` and `start_time` happens inside the lock. The tray icon change is done *after* leaving the lock, so we don't hold the lock longer than needed.

### 4.5 `realTimeSpeed`: live wpm

```mermaid
flowchart TD
    A["realTimeSpeed()"] --> B["lock: copy key_count and start_time, unlock"]
    B --> C{"count == 0?"}
    C -- "yes" --> R["return"]
    C -- "no" --> D["elapsed = now - start in seconds"]
    D --> E{"elapsed below MIN_SECONDS?"}
    E -- "yes" --> F["elapsed = MIN_SECONDS (3)"]
    E -- "no" --> G
    F --> G["wpm = (count / 5) / (elapsed / 60)"]
    G --> H["print to console"]
    H --> I["PostMessageA to widget: WM_WPM_UPDATE, wpm, mode 0"]
    I --> J{"500 ms passed since last tooltip update?"}
    J -- "yes" --> K["updateTray: Typing: N WPM"]
    J -- "no" --> R2["done"]
    K --> R2
```

Why the clamp to 3 seconds? In the first second or two, a few keys divided by a tiny amount of time gives a crazy number like 800 wpm. Pretending at least 3 seconds have passed keeps the live number sensible.

The tooltip is only updated twice a second at most because updating the tray icon every single key is wasteful.

### 4.6 The widget receives the number (back on the main thread)

`PostMessageA` just drops a message into the widget's queue and returns. The main thread's message loop picks it up and sends it to `WidgetWndProc`:

```mermaid
flowchart TD
    A["WM_WPM_UPDATE arrives"] --> B["shown_wpm = wParam"]
    B --> C["mode = lParam"]
    C --> D{"lParam == 1? (session finished)"}
    D -- "yes" --> E["last_wpm = wParam"]
    D -- "no" --> F
    E --> F["paintWidget: redraw right away"]
```

There is no `WM_PAINT` here. A layered window that uses `UpdateLayeredWindow` is given its whole picture directly, so `paintWidget` is called whenever something changes (and once in `WM_CREATE`).

---

## 5. Timeline of a typing session

Here is the whole thing over time, so you can see who talks to who. Imagine you type for about 10 seconds and then stop.

```mermaid
sequenceDiagram
    participant You
    participant Hook as Hook (main thread)
    participant Worker as TypingWorkerCallback (pool)
    participant Timer as 5s timer
    participant Widget as Widget (main thread)

    You->>Hook: key 1
    Hook->>Worker: submit
    Worker->>Timer: start 5s countdown
    Worker->>Widget: live wpm (mode 0), tray goes green
    You->>Hook: key 2
    Hook->>Worker: submit
    Worker->>Timer: restart 5s countdown
    Worker->>Widget: live wpm (mode 0)
    Note over You,Widget: ...keeps going with every key...
    You->>You: stops typing
    Note over Timer: 5 seconds of nothing
    Timer->>Worker: TimerCallback fires
    Worker->>Widget: final wpm (mode 1)
```

---

## 6. You stop typing: `TimerCallback`

Five quiet seconds later, the timer finally gets to fire.

```mermaid
flowchart TD
    A["TimerCallback fires (pool thread)"] --> B["lock"]
    B --> C{"key_count == 0?"}
    C -- "yes" --> D["unlock and return (nothing to report)"]
    C -- "no" --> E["elapsed = (now - start) in seconds, minus 5"]
    E --> F["copy key_count, reset key_count and start_time to 0"]
    F --> G["unlock"]
    G --> H{"elapsed below MIN_SECONDS?"}
    H -- "yes" --> I["print: session too short, ignored"]
    I --> J["post to widget: -1, mode 2 (shows --)"]
    J --> K["tooltip: idle, tray dot gray"]
    H -- "no" --> L["wpm = (keys / 5) / (elapsed / 60)"]
    L --> M["print: session finished"]
    M --> N["post to widget: wpm, mode 1"]
    N --> O["tooltip: Last session N WPM, tray dot gray"]
```

Things worth understanding here:

- **Why minus 5?** The timer fires 5 seconds *after* the last key. So the time between `start_time` and "now" includes 5 seconds where you weren't typing at all. We subtract that so it doesn't drag your wpm down.
- **Why throw away short sessions?** After the minus 5, a short burst (say you typed one word) leaves almost no time, and dividing by almost nothing makes a huge fake wpm (that was the 800 wpm bug). So anything under `MIN_SECONDS` (3) is ignored.
- **Resetting happens inside the lock.** That way a new key press can't sneak in half way and get mixed up with the old session. The next key press will see `key_count == 0` and start a fresh session.
- A finished session (`mode 1`) is the only one that updates `last_wpm`, the dimmed number on the left. A too short one (`mode 2`) leaves it alone.

---

## 7. How the widget gets drawn (`paintWidget`)

```mermaid
flowchart TD
    A["paintWidget"] --> B["make a 32 bit bitmap in memory, starts all black"]
    B --> C["build the text: -- WPM if shown_wpm below 0, otherwise N WPM"]
    C --> D{"last_wpm >= 0?"}
    D -- "yes" --> E["draw last_wpm dimmed, then a thin separator line"]
    D -- "no" --> F
    E --> F{"mode == 0 (typing)?"}
    F -- "yes" --> G["draw a green dot"]
    F -- "no" --> H["draw a gray dot"]
    G --> I["draw the number and WPM in white"]
    H --> I
    I --> J["turn each pixel's brightness into its opacity"]
    J --> K["UpdateLayeredWindow: put the picture on screen"]
```

Some bits:

- **Black means see through.** Everything is drawn on black, then the brightest color channel of each pixel becomes its alpha. So only the text, line and dot are visible.
- Fully black pixels get alpha 1 instead of 0. They look invisible but can still be clicked and dragged.
- **`drawDot`** draws a circle pixel by pixel with `SetPixelV`. For pixels near the edge it blends the dot color with the color underneath, based on how much of the pixel the circle covers. That's what makes the edge smooth instead of jagged (basically hand made anti aliasing).
- The text's vertical position comes from its measured height, so it's centered properly.
- Everything is placed left to right. `GetTextExtentPoint32A` measures the last wpm so the line and dot go right after it.
- `makeFont` uses Segoe UI Variable Text, and falls back to Segoe UI on older Windows.

### Dragging the widget

`WM_NCHITTEST` just returns `HTCAPTION` for everything. That tells Windows "any point on this window is the title bar", so clicking and dragging anywhere on the widget moves it. A neat trick, no mouse code needed.

---

## 8. The tray icon

```mermaid
flowchart TD
    A["you click the tray icon"] --> B["Windows sends WM_TRAYICON to the hidden window"]
    B --> C["TrayWndProc"]
    C --> D{"lParam?"}
    D -- "WM_LBUTTONUP" --> E["show the widget if hidden, hide it if shown"]
    D -- "WM_RBUTTONUP" --> F["showMenu: popup with Exit"]
```

That is the whole reason the hidden window exists: the tray icon needs a window to send its click messages to.

Two small helpers keep the tray up to date:

- `updateTray(tip)`: changes just the tooltip text (`NIF_TIP`).
- `setTrayIcon(icon)`: swaps just the icon (`NIF_ICON`), green when typing, gray when idle.

`makeDotIcon` builds those two icons in code (a 32 bit pixel buffer, a circle with smooth edges) so there is no `.ico` file to ship with the program.

`showMenu` gets the cursor position, builds a one item popup menu, calls `SetForegroundWindow` first (otherwise the menu won't close when you click elsewhere), and shows it. The widget's own right click (`WM_NCRBUTTONUP`) opens the same menu.

---

## 9. Closing the program

There are two ways to quit, and they end up at the same place.

```mermaid
flowchart TD
    A["Exit in the menu"] --> B["WM_COMMAND: DestroyWindow on the hidden window"]
    C["ctrl+c in the console"] --> D["ConsoleHandler: PostMessageA WM_CLOSE to hidden window"]
    D --> E["DefWindowProcA turns WM_CLOSE into DestroyWindow"]
    B --> F["WM_DESTROY"]
    E --> F
    F --> G["PostQuitMessage(0)"]
    G --> H["GetMessage returns 0, the loop ends"]
    H --> I["UnhookWindowsHookEx first, so no new keys reach the timer"]
    I --> J["cancel and close the timer"]
    J --> K["destroy the widget, remove the tray icon, destroy the icons, delete the lock"]
```

The order in the cleanup matters: **unhook first**, so no more key presses can arrive, and only then tear down the timer they would have used.

`ConsoleHandler` doesn't kill the program directly. It just posts a close message to the hidden window and lets the normal shutdown run, so everything gets cleaned up properly. The handler runs on a separate thread created by Windows, which is another reason it posts a message instead of cleaning up itself.

---

## 10. Function cheat sheet

| Function | Runs on | What it does | Called by |
|----------|---------|--------------|-----------|
| `main` | main | builds everything, runs the message loop, cleans up | OS |
| `LowLevelKeyboardProc` | main | sees every key, filters repeats, hands typing keys to a worker | Windows (hook) |
| `isTypingKey` | main | says if a key code counts as typing | the hook |
| `TypingWorkerCallback` | pool | resets the timer, starts the session if needed, counts the key | thread pool (submitted by the hook) |
| `realTimeSpeed` | pool | computes the live wpm and posts it | `TypingWorkerCallback` |
| `TimerCallback` | pool | after 5 quiet seconds, computes the final wpm and resets | thread pool timer |
| `WidgetWndProc` | main | handles the widget's messages and draws it | Windows |
| `px` | main | scales a size to the screen DPI | `main`, drawing code |
| `placeWidget` | main | puts the widget at the left end of the taskbar | `main` |
| `makeFont` | main | creates the widget font | `WM_CREATE` |
| `paintWidget` | main | draws the whole widget | `WidgetWndProc` |
| `drawDot` | main | draws a smooth circle pixel by pixel | `paintWidget` |
| `TrayWndProc` | main | handles tray clicks and the Exit command | Windows |
| `showMenu` | main | shows the right click menu | both window procs |
| `updateTray` | any | changes the tray tooltip | workers |
| `setTrayIcon` | any | swaps the tray icon | workers |
| `makeDotIcon` | main | builds a dot icon in memory | `main` |
| `ConsoleHandler` | its own thread | turns ctrl+c into a clean close | Windows |

---

## 11. The numbers and constants

| Thing | Value | Why |
|-------|-------|-----|
| Debounce time | 5 seconds | no typing for this long means the session is over |
| `MIN_SECONDS` | 3 | below this, a session is too short to trust |
| 1 word | 5 characters | the standard way to measure wpm |
| Tooltip refresh | every 500 ms at most | no need to spam the tray |
| Widget size | 128 x 32 (at 96 DPI, scaled by `px`) | small on purpose |
| Widget background | transparent | only the text, line and dot show |
| Stay-on-top refresh | every 250 ms | keeps the widget above the taskbar |

Formula, used in both places:

```
wpm = (total_keys / 5) / minutes
```

---

## 12. Gotchas (stuff that is easy to get confused about)

- **A key press runs code on two threads at once.** The hook runs on the main thread, and the actual counting runs on a pool thread. The lock exists because of that.
- **The hook must stay fast.** That is why it only filters and submits, and never prints, draws or locks.
- **Nothing outside the main thread draws the widget.** They only post messages.
- **The first key of a session is special.** It sets `start_time` and turns the tray dot green. Every later key just counts.
- **Live wpm and final wpm are calculated in two different places** (`realTimeSpeed` and `TimerCallback`) with slightly different rules: live clamps short times up to 3 seconds, final subtracts the 5 second wait and throws away anything shorter than 3.
- **The timer is one shot.** Its period is 0, so it fires once and only fires again if a new key restarts it.
- **The widget never takes focus,** so typing into other apps is never interrupted by it.