# Functions of User32 module used:
* **SetWindowsHookExA():** To register the listener with OS especially with WH_KEYBOARD_LL flag.
``` 
HHOOK SetWindowsHookExA(
[in] int       idHook,
[in] HOOKPROC  lpfn,
[in] HINSTANCE hmod,
[in] DWORD     dwThreadId
); 
```
    <hr>
 
* **CallNextHookEx():** To make sure the control is passed to next program.
```
LRESULT CallNextHookEx(
[in, optional] HHOOK  hhk,
[in]           int    nCode,
[in]           WPARAM wParam,
[in]           LPARAM lParam
);
```
    <hr>
 
* **UnhookWindowsHookEx():** To turnoff the listener.
```
BOOL UnhookWindowsHookEx(
    [in] HHOOK hhk
);
```
    <hr>
 
* **RegisterClassA():** Registers a window class so that windows of that class can be created. Used twice, once for the hidden tray window and once for the widget.
```
ATOM RegisterClassA(
    [in] const WNDCLASSA *lpWndClass
);
```
    <hr>
 
* **CreateWindowExA():** Creates the window. The hidden window only receives the tray icon's messages, the second one is the floating widget (topmost, tool window, no activate, layered).
```
HWND CreateWindowExA(
    [in]           DWORD     dwExStyle,
    [in, optional] LPCSTR    lpClassName,
    [in, optional] LPCSTR    lpWindowName,
    [in]           DWORD     dwStyle,
    [in]           int       X,
    [in]           int       Y,
    [in]           int       nWidth,
    [in]           int       nHeight,
    [in, optional] HWND      hWndParent,
    [in, optional] HMENU     hMenu,
    [in, optional] HINSTANCE hInstance,
    [in, optional] LPVOID    lpParam
);
```
   Return: handle to the new window or NULL if fails.
    <hr>
 
* **UpdateLayeredWindow():** Puts the finished widget picture on screen, with a separate opacity for every pixel. The background is fully see through.
```
BOOL UpdateLayeredWindow(
    [in]           HWND          hWnd,
    [in, optional] HDC           hdcDst,
    [in, optional] POINT         *pptDst,
    [in, optional] SIZE          *psize,
    [in, optional] HDC           hdcSrc,
    [in, optional] POINT         *pptSrc,
    [in]           COLORREF      crKey,
    [in, optional] BLENDFUNCTION *pblend,
    [in]           DWORD         dwFlags
);
```
    <hr>
 
* **ShowWindow():** Shows or hides a window. Left clicking the tray icon uses it. `SW_SHOWNOACTIVATE` shows the widget without stealing focus from whatever you are typing in.
```
BOOL ShowWindow(
    [in] HWND hWnd,
    [in] int  nCmdShow
);
```
    <hr>
 
* **PostMessageA():** Puts a message in a window's queue and returns immediately. Used by the worker threads to tell the widget the new WPM, since they should not draw on the widget themselves.
```
BOOL PostMessageA(
    [in, optional] HWND   hWnd,
    [in]           UINT   Msg,
    [in]           WPARAM wParam,
    [in]           LPARAM lParam
);
```
    <hr>
 
* **DefWindowProcA():** Default handling for every message the window procedure doesn't handle itself.
```
LRESULT DefWindowProcA(
    [in] HWND   hWnd,
    [in] UINT   Msg,
    [in] WPARAM wParam,
    [in] LPARAM lParam
);
```
    <hr>
 
* **PostQuitMessage():** Puts WM_QUIT in the queue, which makes GetMessage return 0 and ends the message loop in main.
```
void PostQuitMessage(
    [in] int nExitCode
);
```
    <hr>
 
* **DestroyWindow():** Destroys a window. Called on the hidden window when "Exit" is clicked, which later triggers WM_DESTROY.
```
BOOL DestroyWindow(
    [in] HWND hWnd
);
```
    <hr>
 
* **CreatePopupMenu() / AppendMenuA() / TrackPopupMenu() / DestroyMenu():** The small right click menu with only "Exit".
```
BOOL TrackPopupMenu(
    [in]           HMENU      hMenu,
    [in]           UINT       uFlags,
    [in]           int        x,
    [in]           int        y,
    [in]           int        nReserved,
    [in]           HWND       hWnd,
    [in, optional] const RECT *prcRect
);
```
   `SetForegroundWindow()` is called before it, otherwise the menu doesn't close when clicked outside.
    <hr>
 
* **GetCursorPos():** Gets the mouse position so the menu opens where the cursor is.
```
BOOL GetCursorPos(
    [out] LPPOINT lpPoint
);
```
    <hr>
 
* **FindWindowA() / GetWindowRect() / SetWindowPos():** Find the taskbar, get its position and put the widget at its left end. `SetWindowPos()` with `HWND_TOPMOST` also keeps the widget on top.
```
BOOL SetWindowPos(
    [in]           HWND hWnd,
    [in, optional] HWND hWndInsertAfter,
    [in]           int  X,
    [in]           int  Y,
    [in]           int  cx,
    [in]           int  cy,
    [in]           UINT uFlags
);
```
    <hr>
 
* **SetTimer() / KillTimer():** A window timer that sends `WM_TIMER` to the widget every 250 ms.
    <hr>
 
* **SetProcessDPIAware() / GetDeviceCaps() / MulDiv():** Keep the text sharp on scaled screens. `px()` uses `MulDiv()` to scale sizes by the DPI.
 
## Also used:
* **KBDLLHOOKSTRUCT:** 
```
typedef struct tagKBDLLHOOKSTRUCT {
    DWORD     vkCode;      // The virtual-key code (e.g., 0x41 for 'A')
    DWORD     scanCode;    // Hardware-dependent scan code
    DWORD     flags;       // Extended-key flags, event-injected flags, etc.
    DWORD     time;        // Timestamp for this message
    ULONG_PTR dwExtraInfo; // Extra information associated with the message
} KBDLLHOOKSTRUCT, *LPKBDLLHOOKSTRUCT, *PKBDLLHOOKSTRUCT;
```
   Only `vkCode` is used in this program.
 
* **DATA TYPE:** 
    1. DWORD: `%lu` for decimal unsigned and `%lx` for hexadecimal unsigned.
    2. WPARAM/LPARAM: Two values that come with every Windows message, what they mean depends on the message.
        * In the keyboard hook, `wParam` is the message (`WM_KEYDOWN`, `WM_KEYUP`, `WM_SYSKEYUP`) and `lParam` is a pointer to a `KBDLLHOOKSTRUCT`.
        * In `WM_WPM_UPDATE` (our own message), `wParam` is the wpm number and `lParam` is the mode.
        * In `WM_TRAYICON`, `lParam` is the mouse event on the tray icon (`WM_LBUTTONUP`, `WM_RBUTTONUP`).
    3. ULONGLONG: 64 bit unsigned, used for `GetTickCount64()` so the time never wraps around.
    4. COLORREF: A color made with `RGB(r, g, b)`, read back with `GetRValue`, `GetGValue`, `GetBValue`.
    5. LONG with `volatile`: `key_count` is changed from many threads so it is a `volatile LONG` and only changed with `InterlockedIncrement` / `InterlockedExchange`.
 
## Virtual Key Codes:
Only these count as typing, everything else (shift, ctrl, alt, arrows, backspace, enter, F keys) is ignored.
 
| Range | Keys |
|-------|------|
| `0x30` - `0x39` | 0-9 |
| `0x41` - `0x5A` | A-Z |
| `VK_NUMPAD0` - `VK_DIVIDE` | numpad digits and operators |
| `VK_SPACE` | space |
| `VK_OEM_1` - `VK_OEM_3` | ; = , - . / ` |
| `VK_OEM_4` - `VK_OEM_8` | [ \ ] ' |
| `VK_OEM_102` | extra key on some keyboards (< > \|) |
 
Holding a key is counted as one key. The `isDown[]` array remembers which keys are already held and it is cleared on key up.
 
## Windows Message Loop:
```
MSG msg;
while (GetMessage(&msg, NULL, 0, 0)) {
    TranslateMessage(&msg);
    DispatchMessage(&msg);
}
```
The hook, the tray window and the widget all run off this one loop. The low level keyboard hook only works if the thread that installed it keeps pumping messages. The loop ends when `PostQuitMessage(0)` is called.
 
Messages used:
* `WM_TRAYICON` (`WM_APP + 1`): our own message, sent by the tray icon on click.
* `WM_WPM_UPDATE` (`WM_APP + 2`): our own message, sent to the widget with the new wpm.
* `WM_CREATE`: makes the font and draws the widget the first time.
* `WM_TIMER`: puts the widget back on top, unless a menu is open.
* `WM_NCHITTEST`: returns `HTCAPTION` so the whole widget acts like a title bar and can be dragged.
* `WM_NCRBUTTONUP`: right click on the widget, opens the menu.
* `WM_COMMAND`: menu item clicked.
* `WM_CLOSE`: posted by the ctrl+c handler to close the program.
* `WM_DESTROY`: cleanup / ends the loop.
 
# For timer
* **CreateThreadpoolTimer():** Creates a timer object and bind it to background callback function.
```
PTP_TIMER CreateThreadpoolTimer(
    [in]                PTP_TIMER_CALLBACK   pfnti,
    [in, out, optional] PVOID                pv,
    [in, optional]      PTP_CALLBACK_ENVIRON pcbe
);
```
   Return: PTP_TIMER structure that defines timer object or NULL if fails.
    <hr>
 
* **SetThreadpoolTimer():** To reset the clock everytime this function is triggered.
```
VOID SetThreadpoolTimer(
    [in, out]      PTP_TIMER pti,
    [in, optional] PFILETIME pftDueTime,
    [in]           DWORD     msPeriod,
    [in]           DWORD     msWindowLength
    );
```
   The due time is negative, which means relative time in 100 nanosecond units. 5 seconds = `-50000000`. Calling it again before it fires pushes the timer back, which is what makes it a debounce. Passing `NULL` as the due time cancels it (used while exiting).
    <hr>
 
* **CloseThreadpoolTimer():** Releases the specified timer object.
```
VOID CloseThreadpoolTimer(
    [in, out] PTP_TIMER pti
);
```
   Return: None
    <hr>
 
* **TimerCallback():** The PTP_TIMER_CALLBACK type defines a pointer to this callback function.
```
VOID CALLBACK TimerCallback(
    _Inout_     PTP_CALLBACK_INSTANCE Instance,
    _Inout_opt_ PVOID                 Context,
    _Inout_     PTP_TIMER             Timer
);
```
   Return: None
 
   It fires when no key is pressed for 5 seconds. This is where the final wpm of the session is calculated.
 
# For threads
* **TrySubmitThreadpoolCallback():** Runs a function on a thread pool thread. The keyboard hook must return fast, so each key press is handed over to `TypingWorkerCallback` instead of doing the work inside the hook.
```
BOOL TrySubmitThreadpoolCallback(
    [in]                PTP_SIMPLE_CALLBACK  pfns,
    [in, out, optional] PVOID                pv,
    [in, optional]      PTP_CALLBACK_ENVIRON pcbe
);
```
   Return: TRUE if submitted, FALSE if fails.
    <hr>
 
* **CRITICAL_SECTION:** A lock, so two threads don't change `key_count` and `start_time` at the same time.
```
InitializeCriticalSection(&g_lock);
EnterCriticalSection(&g_lock);
LeaveCriticalSection(&g_lock);
DeleteCriticalSection(&g_lock);
```
    <hr>
 
* **InterlockedIncrement() / InterlockedExchange():** Changes a LONG safely across threads. Increment adds 1 to `key_count` and exchange resets it to 0 after a session.
    <hr>
 
* **GetTickCount64():** Milliseconds since the system started. Used to measure how long a session lasted.
```
ULONGLONG GetTickCount64();
```
 
# For the tray icon
* **Shell_NotifyIconA():** Adds, changes or removes the icon in the system tray.
```
BOOL Shell_NotifyIconA(
    [in] DWORD            dwMessage,
    [in] PNOTIFYICONDATAA lpData
);
```
   `dwMessage` used: `NIM_ADD` (add), `NIM_MODIFY` (change tooltip or icon), `NIM_DELETE` (remove on exit).
    <hr>
 
* **NOTIFYICONDATAA:** Describes the tray icon. Only the parts being changed are set in `uFlags`.
```
NOTIFYICONDATAA nid = {0};
nid.cbSize = sizeof(nid);
nid.hWnd = g_hwnd;                 // window that gets the messages
nid.uID = TRAY_ID;                 // our id for the icon
nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
nid.uCallbackMessage = WM_TRAYICON;
nid.hIcon = g_iconIdle;
```
   Left click hides/shows the widget, right click opens the menu with Exit. The tooltip shows the live wpm while typing and "Last session" after.
 
# For drawing
* **CreateDIBSection() / CreateBitmap() / CreateIconIndirect():** Used in `makeDotIcon()` to make the green and gray dot icons in code, so no .ico file is needed. Each pixel is written directly as ARGB, with the edge alpha calculated from the distance to the centre so the circle is smooth.
```
HICON CreateIconIndirect(
    [in] PICONINFO piconinfo
);
```
    <hr>
 
* **CreateFontA():** Makes the font for the widget (Segoe UI Variable Text, or Segoe UI on older Windows). A negative height means pixel height of the characters.
    <hr>
 
* **CreateCompatibleDC() / SelectObject() / DeleteDC() / DeleteObject():** `paintWidget()` draws into a bitmap in memory, then cleans up these objects.
    <hr>
 
* **SetPixelV():** Sets one pixel. Used by `drawDot()` to draw a smooth circle manually (edge pixels are blended between the dot color and the color under it).
    <hr>
 
* **SetBkMode() / SetTextColor() / TextOutA() / GetTextExtentPoint32A():** Draw text with no background box and measure its size (to place things left to right and centre the text vertically).
    <hr>
 
* **CreateSolidBrush() / FillRect():** Draw the thin line between the last WPM and the dot.
    <hr>
 
* **GdiFlush():** Makes sure drawing is finished before the pixels are edited directly.
 
# For closing
* **SetConsoleCtrlHandler():** Lets ctrl+c in the console close the program properly. The handler posts `WM_CLOSE` to the hidden window instead of killing the process, so the hook, timer and tray icon are cleaned up.
```
BOOL SetConsoleCtrlHandler(
    [in, optional] PHANDLER_ROUTINE HandlerRoutine,
    [in]           BOOL             Add
);
```
 
# How the program works
1. `main` creates the hidden window, the widget, the tray icon, the timer and then installs the keyboard hook.
2. Every key down that is a typing key is sent to `TypingWorkerCallback` on a thread pool thread.
3. `TypingWorkerCallback` restarts the 5 second timer, sets `start_time` if it is the first key of the session, and increases `key_count`.
4. `realTimeSpeed()` calculates the live wpm and posts it to the widget (and updates the tooltip at most twice a second).
5. If no key is pressed for 5 seconds, `TimerCallback` runs. It subtracts those 5 seconds, calculates the final wpm, posts it to the widget and resets everything for the next session.
6. Sessions shorter than `MIN_SECONDS` (3) are ignored, otherwise a couple of keys divided by a tiny time gives something like 800 wpm.
 
Formula used:
```
wpm = (total_characters / 5) / time_in_minutes
```
5 characters are counted as 1 word, which is the standard way of measuring typing speed.
 
Widget modes (`WM_WPM_UPDATE`, lParam):
| lParam | Meaning | Dot |
|--------|---------|-----|
| 0 | typing, live wpm | green |
| 1 | session finished, final wpm | gray |
| 2 | idle / session too short, shows `--` | gray |
 
The dimmed number on the left is the wpm of the last finished session. Sessions that were too short don't change it.