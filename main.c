#include <stdio.h>
#include <math.h>
#include <windows.h>
#include <shellapi.h>

#define WM_TRAYICON (WM_APP + 1)
#define WM_WPM_UPDATE (WM_APP + 2)
#define TRAY_ID 1
#define ID_TRAY_EXIT 1001
#define WIDGET_W 93
#define WIDGET_H 23

// min seconds typing before it is considere for a wpm
#define MIN_SECONDS 3

#define COLOR_BG    RGB(24, 24, 27)
#define COLOR_TEXT  RGB(244, 244, 245)
#define COLOR_DIM   RGB(113, 113, 122)
#define COLOR_GLOW  RGB(31, 66, 45)
#define COLOR_GREEN RGB(74, 222, 128)
#define COLOR_GRAY  RGB(113, 113, 122)

VOID CALLBACK TypingWorkerCallback(PTP_CALLBACK_INSTANCE Instance, PVOID Context);
void realTimeSpeed();
LRESULT CALLBACK LowLevelKeyboardProc( int nCode, WPARAM wParam, LPARAM lParam );
VOID CALLBACK TimerCallback(PTP_CALLBACK_INSTANCE Instance, PVOID Context, PTP_TIMER Timer);
LRESULT CALLBACK TrayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
LRESULT CALLBACK WidgetWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
int isTypingKey(DWORD vk);
BOOL WINAPI ConsoleHandler(DWORD ctrlType);
void setTrayIcon(HICON icon);
HICON makeDotIcon(COLORREF color);
void drawDot(HDC hdc, int cx, int cy, double r, COLORREF color, COLORREF under);
void updateTray(const char *tip);
void showMenu(HWND owner);

PTP_TIMER g_DebounceTimer = NULL;
volatile LONG key_count = 0;
ULONGLONG start_time = 0;       // ms for GetTickCount64

CRITICAL_SECTION g_lock;
HWND g_hwnd = NULL;             // hidden window to receive the tray icon's message
HWND g_widget = NULL;           // widget
HICON g_iconTyping = NULL;      // green dot
HICON g_iconIdle = NULL;        // grey dot


int main()
{
    printf("Program's started.\n");

    InitializeCriticalSection(&g_lock);

    // hidden window for the tray icon to send its messages.
    WNDCLASSA wc = {0};
    wc.lpfnWndProc = TrayWndProc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.lpszClassName = "WpmTrackerWindow";
    RegisterClassA(&wc);

    g_hwnd = CreateWindowExA(0, wc.lpszClassName, "WPM Tracker", 0, 0, 0, 0, 0,
                             NULL, NULL, wc.hInstance, NULL);
    if (g_hwnd == NULL) {
        printf("Failed to create window. Error: %lu\n", GetLastError());
        return 1;
    }

    // floating widget
    WNDCLASSA wcw = {0};
    wcw.lpfnWndProc = WidgetWndProc;
    wcw.hInstance = wc.hInstance;
    wcw.hCursor = LoadCursorA(NULL, IDC_ARROW);
    wcw.lpszClassName = "WpmWidgetWindow";
    RegisterClassA(&wcw);

    // initially its on the top right but can be dragged anywhere
    RECT work;
    SystemParametersInfoA(SPI_GETWORKAREA, 0, &work, 0);

    g_widget = CreateWindowExA(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED,
        wcw.lpszClassName, "WPM", WS_POPUP,
        work.right - WIDGET_W - 20, work.top + 20, WIDGET_W, WIDGET_H,
        NULL, NULL, wc.hInstance, NULL);
    if (g_widget == NULL) {
        printf("Failed to create widget. Error: %lu\n", GetLastError());
        return 1;
    }

    SetLayeredWindowAttributes(g_widget, 0, 235, LWA_ALPHA);     // slightly see through
    SetWindowRgn(g_widget, CreateRoundRectRgn(0, 0, WIDGET_W + 1, WIDGET_H + 1, 6, 6), TRUE);   // pill shape
    ShowWindow(g_widget, SW_SHOWNOACTIVATE);

    // ctrl+c to close the program
    SetConsoleCtrlHandler(ConsoleHandler, TRUE);

    // two dot icons of widget
    g_iconIdle = makeDotIcon(COLOR_GRAY);
    g_iconTyping = makeDotIcon(COLOR_GREEN);

    // icon for system tray
    NOTIFYICONDATAA nid = {0};
    nid.cbSize = sizeof(nid);
    nid.hWnd = g_hwnd;
    nid.uID = TRAY_ID;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = WM_TRAYICON;
    nid.hIcon = g_iconIdle;
    lstrcpynA(nid.szTip, "WPM Tracker - start typing", sizeof(nid.szTip));
    Shell_NotifyIconA(NIM_ADD, &nid);

    // creates the timer object which calls TimerCallback
    // done before the hook so a key press can never see a NULL timer
    g_DebounceTimer = CreateThreadpoolTimer(TimerCallback, NULL, NULL);

    // if the timer object is not created
    if (g_DebounceTimer == NULL) {
        printf("Failed to create timer. Error: %lu\n.", GetLastError());
        Shell_NotifyIconA(NIM_DELETE, &nid);
        return 1;
    }

    // add the wh_keyboard_ll hook to os
    HHOOK keyboardHook = SetWindowsHookExA(
        WH_KEYBOARD_LL,
        LowLevelKeyboardProc,
        GetModuleHandleA(NULL),
        0);

    // if the hook attachment fails
    if (keyboardHook == NULL)
    {
        printf("Failed to attach keyboad hook! %lu\n", GetLastError());
        CloseThreadpoolTimer(g_DebounceTimer);
        Shell_NotifyIconA(NIM_DELETE, &nid);
        return 1;
    }

    // if the hook attachment succed
    printf("Attached keyboard hook!\n");

    // message loop (the hook, the tray window and the widget all run off this)
    MSG msg;
    while (GetMessage(&msg, NULL, 0, 0) > 0)
    {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    // remove the hook from os, first so no new keys reach the timer below
    UnhookWindowsHookEx(keyboardHook);

    // release the timer object
    if (g_DebounceTimer) {
        SetThreadpoolTimer(g_DebounceTimer, NULL, 0, 0);
        CloseThreadpoolTimer(g_DebounceTimer);
    }

    DestroyWindow(g_widget);
    Shell_NotifyIconA(NIM_DELETE, &nid);
    DestroyIcon(g_iconIdle);
    DestroyIcon(g_iconTyping);
    DeleteCriticalSection(&g_lock);
    return 0;
}

// only letter, numbers, space and punctuation count as typing
int isTypingKey(DWORD vk) {
    if (vk >= 0x30 && vk <= 0x39) return 1;     // 0-9
    if (vk >= 0x41 && vk <= 0x5A) return 1;     // a-z
    if (vk >= VK_NUMPAD0 && vk <= VK_DIVIDE) return 1;
    if (vk == VK_SPACE) return 1;
    if (vk >= VK_OEM_1 && vk <= VK_OEM_3) return 1;     // ; = , - . / `
    if (vk >= VK_OEM_4 && vk <= VK_OEM_8) return 1;     // [ \ ] '
    if (vk == VK_OEM_102) return 1;
    return 0;
}

// function to run every time a key is pressed
LRESULT CALLBACK LowLevelKeyboardProc( int nCode, WPARAM wParam, LPARAM lParam ) {
    if (nCode < 0)
    {
        return CallNextHookEx(NULL, nCode, wParam, lParam);
    }

    KBDLLHOOKSTRUCT *kb = (KBDLLHOOKSTRUCT *)lParam;
    static BOOL isDown[256] = {0};

    if (wParam == WM_KEYDOWN) {
        // holding a key is counted as one key
        if (!isDown[kb->vkCode]) {
            isDown[kb->vkCode] = TRUE;

            if (isTypingKey(kb->vkCode)) {
                TrySubmitThreadpoolCallback(TypingWorkerCallback, NULL, NULL);
            }
        }
    }
    else if (wParam == WM_KEYUP || wParam == WM_SYSKEYUP) {
        isDown[kb->vkCode] = FALSE;
    }

    // pass the control to next program
    return CallNextHookEx(NULL, nCode, wParam, lParam);
}

// calculate final wpm after typing pause (debounce)
VOID CALLBACK TimerCallback(PTP_CALLBACK_INSTANCE Instance, PVOID Context, PTP_TIMER Timer) {
    EnterCriticalSection(&g_lock);

    // nothing typed (timer fired after a reset), nothing to report
    if (key_count == 0) {
        LeaveCriticalSection(&g_lock);
        return;
    }

    double elapsed_time = (GetTickCount64() - start_time) / 1000.0 - 5; // subtract the 5 seconds debounce delay
    LONG total_keys = key_count;

    // Reset variables for the next session
    InterlockedExchange(&key_count, 0);
    start_time = 0;

    LeaveCriticalSection(&g_lock);

    // a word or two is not enough to measure the speed, after the -5 only a tiny
    // time is left and dividing by it is what caused the 800 wpm results
    if (elapsed_time < MIN_SECONDS) {
        printf("\n--- Session too short, ignored (%ld keys) ---\n", total_keys);
        PostMessageA(g_widget, WM_WPM_UPDATE, (WPARAM)-1, 2);
        updateTray("WPM Tracker - idle");
        setTrayIcon(g_iconIdle);
        return;
    }

    double elapsed_minutes = elapsed_time / 60.0;             // time spent in minutes

    // wpm = (total_characters/5)/(time_elapsed in minutes)
    int wpm = (int) (((double) total_keys / 5.0) / elapsed_minutes);

    printf("\n--- Session Finished ---\n");
    printf("key_count: %ld | time: %f | live wpm: %d\n", total_keys, elapsed_time, wpm);

    // widget shows the final number (lParam 1 = session finished), tooltip too
    PostMessageA(g_widget, WM_WPM_UPDATE, wpm, 1);

    char tip[128];
    snprintf(tip, sizeof(tip), "Last session: %d WPM", wpm);
    updateTray(tip);
    setTrayIcon(g_iconIdle);
}

VOID CALLBACK TypingWorkerCallback(PTP_CALLBACK_INSTANCE Instance, PVOID Context) {
    EnterCriticalSection(&g_lock);

    // restart the countdown timer (5 seconds = 50,000,000 100-nanosecond intervals)
    ULARGE_INTEGER dueTime;
    dueTime.QuadPart = (ULONGLONG)-(50000000LL);

    FILETIME ftDueTime;
    ftDueTime.dwLowDateTime = dueTime.LowPart;
    ftDueTime.dwHighDateTime = dueTime.HighPart;

    // reset the clock
    SetThreadpoolTimer(g_DebounceTimer, &ftDueTime, 0, 0);

    // if it's the first key, set the start_time to current time
    int first_key = (key_count == 0);
    if (first_key) {
        start_time = GetTickCount64();
    }


    // increment character count
    InterlockedIncrement(&key_count);

    LeaveCriticalSection(&g_lock);

    // on new session, tray dot goes green
    if (first_key) {
        setTrayIcon(g_iconTyping);
    }

    realTimeSpeed();
}

void realTimeSpeed() {
    // grab both values together so they match each other
    EnterCriticalSection(&g_lock);
    LONG count = key_count;
    ULONGLONG started = start_time;
    LeaveCriticalSection(&g_lock);

    if (count == 0) return;

    // time spent in seconds
    double elapsed_time = (GetTickCount64() - started) / 1000.0;

    if (elapsed_time < MIN_SECONDS) elapsed_time = MIN_SECONDS;

    // wpm = (total characters)/5/(time in minutes)
    int wpm = (int) (((double) count / 5)/(elapsed_time/60));

    printf("key_count: %ld | ", count);
    printf("time: %f | ", elapsed_time);
    printf("live wpm: %d\n", wpm);

    PostMessageA(g_widget, WM_WPM_UPDATE, wpm, 0);

    // update the tooltip at most twice a second
    static ULONGLONG last_tray_update = 0;
    ULONGLONG now = GetTickCount64();
    if (now - last_tray_update >= 500) {
        last_tray_update = now;

        char tip[128];
        snprintf(tip, sizeof(tip), "Typing: %d WPM", wpm);
        updateTray(tip);
    }
}

// change the tray tooltip
void updateTray(const char *tip) {
    NOTIFYICONDATAA nid = {0};
    nid.cbSize = sizeof(nid);
    nid.hWnd = g_hwnd;
    nid.uID = TRAY_ID;
    nid.uFlags = NIF_TIP;
    lstrcpynA(nid.szTip, tip, sizeof(nid.szTip));

    Shell_NotifyIconA(NIM_MODIFY, &nid);
}

// swaps the tray icon between green and gray
void setTrayIcon(HICON icon) {
    NOTIFYICONDATAA nid = {0};
    nid.cbSize = sizeof(nid);
    nid.hWnd = g_hwnd;
    nid.uID = TRAY_ID;
    nid.uFlags = NIF_ICON;
    nid.hIcon = icon;

    Shell_NotifyIconA(NIM_MODIFY, &nid);
}

// makes a small dot icon
HICON makeDotIcon(COLORREF color) {
    int size = GetSystemMetrics(SM_CXSMICON);
    if (size > 64) size = 64;

    BITMAPINFO bi = {0};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = size;
    bi.bmiHeader.biHeight = -size;      // negative = top down
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    DWORD *pixels = NULL;
    HDC screen = GetDC(NULL);
    HBITMAP colorBmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, (void **)&pixels, NULL, 0);
    ReleaseDC(NULL, screen);

    BYTE maskBits[512] = {0};
    HBITMAP maskBmp = CreateBitmap(size, size, 1, 1, maskBits);

    double centre = size / 2.0;
    double radius = size * 0.34;

    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            double dx = x + 0.5 - centre;
            double dy = y + 0.5 - centre;

            double cover = radius + 0.5 - sqrt(dx * dx + dy * dy);
            if (cover < 0) cover = 0;
            if (cover > 1) cover = 1;

            DWORD a = (DWORD)(cover * 255);
            pixels[y * size + x] = (a << 24) | (GetRValue(color) << 16) | (GetGValue(color) << 8) | GetBValue(color);
        }
    }

    ICONINFO ii = {0};
    ii.fIcon = TRUE;
    ii.hbmMask = maskBmp;
    ii.hbmColor = colorBmp;
    HICON icon = CreateIconIndirect(&ii);

    DeleteObject(colorBmp);
    DeleteObject(maskBmp);
    return icon;
}

// draws a circle
void drawDot(HDC hdc, int cx, int cy, double r, COLORREF color, COLORREF under) {
    int box = (int)r + 2;

    for (int y = cy - box; y <= cy + box; y++) {
        for (int x = cx - box; x <= cx + box; x++) {
            double dx = x + 0.5 - cx;
            double dy = y + 0.5 - cy;

            double cover = r + 0.5 - sqrt(dx * dx + dy * dy);
            if (cover <= 0) continue;
            if (cover > 1) cover = 1;

            int red = (int)(GetRValue(color) * cover + GetRValue(under) * (1 - cover));
            int green = (int)(GetGValue(color) * cover + GetGValue(under) * (1 - cover));
            int blue = (int)(GetBValue(color) * cover + GetBValue(under) * (1 - cover));
            SetPixelV(hdc, x, y, RGB(red, green, blue));
        }
    }
}

// small right click menu
void showMenu(HWND owner) {
    POINT pt;
    GetCursorPos(&pt);

    HMENU menu = CreatePopupMenu();
    AppendMenuA(menu, MF_STRING, ID_TRAY_EXIT, "Exit");

    // without this the menu doesn't close when clicked outside
    SetForegroundWindow(owner);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON, pt.x, pt.y, 0, owner, NULL);
    DestroyMenu(menu);
}

// draws the widget
LRESULT CALLBACK WidgetWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    static HFONT bigFont = NULL;
    static HFONT smallFont = NULL;
    static int shown_wpm = -1;      // -1 means no number to show
    static int last_wpm = -1;       // wpm of the last finished session, -1 means none yet
    static int mode = 2;            // 0 = typing, 1 = session finished, 2 = idle

    switch (msg) {
    case WM_CREATE:
        bigFont = CreateFontA(-14, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                              OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                              DEFAULT_PITCH, "Segoe UI");
        smallFont = CreateFontA(-8, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                DEFAULT_PITCH, "Segoe UI");
        return 0;

    case WM_WPM_UPDATE:
        shown_wpm = (int) wParam;
        mode = (int) lParam;
        if (lParam == 1) last_wpm = (int) wParam;
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);

        RECT rc;
        GetClientRect(hwnd, &rc);

        HBRUSH bg = CreateSolidBrush(COLOR_BG);
        FillRect(hdc, &rc, bg);
        DeleteObject(bg);

        int midY = rc.bottom / 2;
        if (mode == 0) {
            drawDot(hdc, 9, midY, 4.0, COLOR_GLOW, COLOR_BG);
            drawDot(hdc, 9, midY, 2.5, COLOR_GREEN, COLOR_GLOW);
        } else {
            drawDot(hdc, 9, midY, 2.5, COLOR_GRAY, COLOR_BG);
        }

        char number[16];
        if (shown_wpm < 0) snprintf(number, sizeof(number), "--");
        else snprintf(number, sizeof(number), "%d", shown_wpm);

        SetBkMode(hdc, TRANSPARENT);
        SetTextAlign(hdc, TA_LEFT | TA_BASELINE);

        SelectObject(hdc, bigFont);
        TEXTMETRICA tm;
        GetTextMetricsA(hdc, &tm);
        int baseline = (rc.bottom - tm.tmHeight) / 2 + tm.tmAscent - 2;

        SetTextColor(hdc, COLOR_TEXT);
        TextOutA(hdc, 18, baseline, number, lstrlenA(number));

        SIZE sz;
        GetTextExtentPoint32A(hdc, number, lstrlenA(number), &sz);

        SelectObject(hdc, smallFont);
        SetTextColor(hdc, COLOR_DIM);
        TextOutA(hdc, 18 + sz.cx + 3, baseline, "WPM", 3);

        // last session's wpm, tiny, bottom right
        if (last_wpm >= 0) {
            char last[16];
            snprintf(last, sizeof(last), "%d", last_wpm);
            SetTextAlign(hdc, TA_RIGHT | TA_BASELINE);
            TextOutA(hdc, rc.right - 5, rc.bottom - 4, last, lstrlenA(last));
        }

        EndPaint(hwnd, &ps);
        return 0;
    }

    // to pretend the whole widget as a title bar so it can be draged
    case WM_NCHITTEST:
        return HTCAPTION;

    case WM_NCRBUTTONUP:
        showMenu(g_hwnd);
        return 0;

    case WM_DESTROY:
        DeleteObject(bigFont);
        DeleteObject(smallFont);
        return 0;
    }

    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

// handles click on the tray icon i.e, left click hides/shows the widget, right click exits it.
LRESULT CALLBACK TrayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_TRAYICON:
        if (lParam == WM_RBUTTONUP) {
            showMenu(hwnd);
        }
        else if (lParam == WM_LBUTTONUP) {
            ShowWindow(g_widget, IsWindowVisible(g_widget) ? SW_HIDE : SW_SHOWNOACTIVATE);
        }
        return 0;

    case WM_COMMAND:
        if (LOWORD(wParam) == ID_TRAY_EXIT) {
            DestroyWindow(hwnd);
        }
        return 0;

    case WM_DESTROY:
        // ends the message loop in main
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

// ctrl+c in the console
BOOL WINAPI ConsoleHandler(DWORD ctrlType) {
    PostMessageA(g_hwnd, WM_CLOSE, 0, 0);
    return TRUE;
}