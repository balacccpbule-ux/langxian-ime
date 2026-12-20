#include "CapsLockStatusWindow.h"
#include <algorithm>

namespace {
const wchar_t* const className = L"LangXian.CapsLockStatus";
const UINT_PTR timerId = 1;
}

void CapsLockStatusWindow::Show(HINSTANCE instance, HWND host, bool enabled) {
    if (!host || !IsWindow(host)) return;
    _enabled = enabled;
    _instance = instance;
    UINT dpi = GetDpiForWindow(host);
    if (!dpi) dpi = 96;
    auto scale = [dpi](int n) { return MulDiv(n, dpi, 96); };
    if (_font) DeleteObject(_font);
    _font = CreateFontW(-scale(18), 0, 0, 0, FW_MEDIUM, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH, L"Microsoft YaHei UI");
    if (!_window) {
        WNDCLASSW wc{};
        wc.hInstance = instance;
        wc.lpfnWndProc = WindowProc;
        wc.lpszClassName = className;
        RegisterClassW(&wc);
        _window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT,
            className, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, this);
        if (!_window) return;
    }
    SetWindowTextW(_window, enabled ? L"大写锁定：开" : L"大写锁定：关");
    MONITORINFO monitor{sizeof monitor};
    if (!GetMonitorInfoW(MonitorFromWindow(host, MONITOR_DEFAULTTONEAREST), &monitor)) return;
    int width = (std::min)(scale(260), static_cast<int>(monitor.rcWork.right - monitor.rcWork.left));
    int height = (std::min)(scale(64), static_cast<int>(monitor.rcWork.bottom - monitor.rcWork.top));
    int left = monitor.rcWork.left + (monitor.rcWork.right - monitor.rcWork.left - width) / 2;
    int top = (std::max)(static_cast<int>(monitor.rcWork.top), static_cast<int>(monitor.rcWork.bottom) - height - scale(90));
    SetWindowPos(_window, HWND_TOPMOST, left, top, width, height, SWP_NOACTIVATE);
    InvalidateRect(_window, nullptr, FALSE);
    // Hidden/UILess hosts must not expose a status window on the user's desktop.
    if (IsWindowVisible(host)) ShowWindow(_window, SW_SHOWNOACTIVATE);
    else ShowWindow(_window, SW_HIDE);
    KillTimer(_window, timerId);
    SetTimer(_window, timerId, 1100, nullptr);
}

void CapsLockStatusWindow::Hide() {
    if (_window) {
        KillTimer(_window, timerId);
        ShowWindow(_window, SW_HIDE);
    }
}

void CapsLockStatusWindow::Reset() {
    if (_window) {
        KillTimer(_window, timerId);
        DestroyWindow(_window);
        _window = nullptr;
    }
    if (_font) { DeleteObject(_font); _font = nullptr; }
    if (_instance) { UnregisterClassW(className, _instance); _instance = nullptr; }
}

void CapsLockStatusWindow::Paint(HDC dc) {
    RECT rc{}; GetClientRect(_window, &rc);
    HBRUSH background = CreateSolidBrush(RGB(32, 35, 43));
    FillRect(dc, &rc, background);
    DeleteObject(background);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, _enabled ? RGB(160, 229, 174) : RGB(230, 233, 240));
    HGDIOBJ old = _font ? SelectObject(dc, _font) : nullptr;
    wchar_t text[64]{}; GetWindowTextW(_window, text, 64);
    DrawTextW(dc, text, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    if (old) SelectObject(dc, old);
}

LRESULT CALLBACK CapsLockStatusWindow::WindowProc(HWND window, UINT message, WPARAM wp, LPARAM lp) {
    auto status = reinterpret_cast<CapsLockStatusWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        status = static_cast<CapsLockStatusWindow*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(status));
    }
    if (message == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (message == WM_NCHITTEST) return HTTRANSPARENT;
    if (message == WM_ERASEBKGND) return TRUE;
    if (status && message == WM_TIMER && wp == timerId) { status->Hide(); return 0; }
    if (status && message == WM_PRINTCLIENT) { status->Paint(reinterpret_cast<HDC>(wp)); return 0; }
    if (status && message == WM_PAINT) {
        PAINTSTRUCT paint{}; HDC dc = BeginPaint(window, &paint);
        status->Paint(dc); EndPaint(window, &paint); return 0;
    }
    return DefWindowProcW(window, message, wp, lp);
}
