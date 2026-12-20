#pragma once
#include <windows.h>

// A short notification owned by the active text service, without keyboard focus.
class CapsLockStatusWindow {
public:
    ~CapsLockStatusWindow() { Reset(); }
    void Show(HINSTANCE instance, HWND host, bool enabled);
    void Hide();
    void Reset();
private:
    static LRESULT CALLBACK WindowProc(HWND, UINT, WPARAM, LPARAM);
    void Paint(HDC dc);
    HWND _window = nullptr;
    HINSTANCE _instance = nullptr;
    HFONT _font = nullptr;
    bool _enabled = false;
};
