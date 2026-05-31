#define UNICODE
#define _UNICODE

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

#define IDC_PORT        1001
#define IDC_BAUD        1002
#define IDC_OPEN        1003
#define IDC_STATUS      1004
#define IDC_RX          1005
#define IDC_TX          1006
#define IDC_SEND        1007
#define IDC_CLEAR       1008
#define IDC_CRLF        1009

#define WM_SERIAL_DATA  (WM_APP + 1)
#define WM_SERIAL_ERROR (WM_APP + 2)

typedef struct AppState {
    HWND hwnd;
    HWND port_combo;
    HWND baud_combo;
    HWND open_button;
    HWND status_label;
    HWND rx_edit;
    HWND tx_edit;
    HWND send_button;
    HWND clear_button;
    HWND crlf_check;
    HANDLE serial;
    HANDLE reader_thread;
    volatile LONG reading;
    int connected;
} AppState;

typedef struct SerialMessage {
    DWORD len;
    char data[1];
} SerialMessage;

static AppState g_app;

static void set_status(const wchar_t *text)
{
    SetWindowTextW(g_app.status_label, text);
}

static void append_text_utf8(HWND edit, const char *bytes, DWORD len)
{
    int wlen;
    wchar_t *wide;
    int current_len;
    int line_len = 0;
    wchar_t *line;

    if (len == 0) {
        return;
    }

    wlen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes, (int)len, NULL, 0);
    if (wlen <= 0) {
        wlen = MultiByteToWideChar(CP_ACP, 0, bytes, (int)len, NULL, 0);
    }
    if (wlen <= 0) {
        return;
    }

    wide = (wchar_t *)calloc((size_t)wlen + 1, sizeof(wchar_t));
    if (!wide) {
        return;
    }

    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes, (int)len, wide, wlen)) {
        MultiByteToWideChar(CP_ACP, 0, bytes, (int)len, wide, wlen);
    }

    line = (wchar_t *)calloc((size_t)wlen + 16, sizeof(wchar_t));
    if (line) {
        line_len = swprintf(line, (size_t)wlen + 16, L"%s", wide);
    }

    current_len = GetWindowTextLengthW(edit);
    SendMessageW(edit, EM_SETSEL, (WPARAM)current_len, (LPARAM)current_len);
    SendMessageW(edit, EM_REPLACESEL, FALSE, (LPARAM)(line ? line : wide));

    free(line);
    free(wide);
    (void)line_len;
}

static void append_line(HWND edit, const wchar_t *line)
{
    int len = GetWindowTextLengthW(edit);
    SendMessageW(edit, EM_SETSEL, (WPARAM)len, (LPARAM)len);
    SendMessageW(edit, EM_REPLACESEL, FALSE, (LPARAM)line);
    SendMessageW(edit, EM_REPLACESEL, FALSE, (LPARAM)L"\r\n");
}

static void fill_ports(void)
{
    wchar_t name[32];
    wchar_t target[512];
    int found = 0;

    SendMessageW(g_app.port_combo, CB_RESETCONTENT, 0, 0);
    for (int i = 1; i <= 256; ++i) {
        swprintf(name, 32, L"COM%d", i);
        if (QueryDosDeviceW(name, target, 512) != 0) {
            SendMessageW(g_app.port_combo, CB_ADDSTRING, 0, (LPARAM)name);
            found++;
        }
    }

    if (found == 0) {
        SendMessageW(g_app.port_combo, CB_ADDSTRING, 0, (LPARAM)L"COM1");
    }
    SendMessageW(g_app.port_combo, CB_SETCURSEL, 0, 0);
}

static void fill_baud_rates(void)
{
    const wchar_t *rates[] = {
        L"9600", L"19200", L"38400", L"57600", L"115200", L"230400", L"460800", L"921600"
    };

    for (int i = 0; i < (int)(sizeof(rates) / sizeof(rates[0])); ++i) {
        SendMessageW(g_app.baud_combo, CB_ADDSTRING, 0, (LPARAM)rates[i]);
    }
    SendMessageW(g_app.baud_combo, CB_SETCURSEL, 4, 0);
}

static int get_combo_text(HWND combo, wchar_t *buf, int chars)
{
    int idx = (int)SendMessageW(combo, CB_GETCURSEL, 0, 0);
    if (idx >= 0) {
        SendMessageW(combo, CB_GETLBTEXT, (WPARAM)idx, (LPARAM)buf);
        return 1;
    }
    return GetWindowTextW(combo, buf, chars) > 0;
}

static DWORD WINAPI reader_proc(LPVOID arg)
{
    AppState *app = (AppState *)arg;
    char buffer[512];

    while (InterlockedCompareExchange(&app->reading, 1, 1)) {
        DWORD got = 0;
        BOOL ok = ReadFile(app->serial, buffer, sizeof(buffer), &got, NULL);
        if (!ok) {
            DWORD err = GetLastError();
            if (InterlockedCompareExchange(&app->reading, 1, 1)) {
                PostMessageW(app->hwnd, WM_SERIAL_ERROR, (WPARAM)err, 0);
            }
            break;
        }
        if (got > 0) {
            SerialMessage *msg = (SerialMessage *)malloc(sizeof(SerialMessage) + got);
            if (msg) {
                msg->len = got;
                memcpy(msg->data, buffer, got);
                msg->data[got] = '\0';
                PostMessageW(app->hwnd, WM_SERIAL_DATA, 0, (LPARAM)msg);
            }
        }
    }

    return 0;
}

static void close_serial(void)
{
    if (!g_app.connected) {
        return;
    }

    InterlockedExchange(&g_app.reading, 0);
    if (g_app.serial && g_app.serial != INVALID_HANDLE_VALUE) {
        CancelIoEx(g_app.serial, NULL);
    }
    if (g_app.reader_thread) {
        WaitForSingleObject(g_app.reader_thread, 1500);
        CloseHandle(g_app.reader_thread);
        g_app.reader_thread = NULL;
    }
    if (g_app.serial && g_app.serial != INVALID_HANDLE_VALUE) {
        CloseHandle(g_app.serial);
        g_app.serial = INVALID_HANDLE_VALUE;
    }

    g_app.connected = 0;
    EnableWindow(g_app.port_combo, TRUE);
    EnableWindow(g_app.baud_combo, TRUE);
    EnableWindow(g_app.send_button, FALSE);
    SetWindowTextW(g_app.open_button, L"Open");
    set_status(L"Closed");
}

static int open_serial(void)
{
    wchar_t port[32];
    wchar_t baud_text[32];
    wchar_t path[64];
    DCB dcb;
    COMMTIMEOUTS timeouts;
    DWORD baud;

    if (!get_combo_text(g_app.port_combo, port, 32)) {
        MessageBoxW(g_app.hwnd, L"Please select a COM port.", L"Serial Tool", MB_ICONWARNING);
        return 0;
    }
    if (!get_combo_text(g_app.baud_combo, baud_text, 32)) {
        MessageBoxW(g_app.hwnd, L"Please select a baud rate.", L"Serial Tool", MB_ICONWARNING);
        return 0;
    }

    baud = (DWORD)_wtoi(baud_text);
    if (baud == 0) {
        MessageBoxW(g_app.hwnd, L"Invalid baud rate.", L"Serial Tool", MB_ICONWARNING);
        return 0;
    }

    swprintf(path, 64, L"\\\\.\\%s", port);
    g_app.serial = CreateFileW(
        path,
        GENERIC_READ | GENERIC_WRITE,
        0,
        NULL,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        NULL);

    if (g_app.serial == INVALID_HANDLE_VALUE) {
        MessageBoxW(g_app.hwnd, L"Cannot open the selected serial port.", L"Serial Tool", MB_ICONERROR);
        return 0;
    }

    SecureZeroMemory(&dcb, sizeof(dcb));
    dcb.DCBlength = sizeof(dcb);
    if (!GetCommState(g_app.serial, &dcb)) {
        MessageBoxW(g_app.hwnd, L"Cannot read serial settings.", L"Serial Tool", MB_ICONERROR);
        CloseHandle(g_app.serial);
        g_app.serial = INVALID_HANDLE_VALUE;
        return 0;
    }

    dcb.BaudRate = baud;
    dcb.ByteSize = 8;
    dcb.Parity = NOPARITY;
    dcb.StopBits = ONESTOPBIT;
    dcb.fBinary = TRUE;
    dcb.fDtrControl = DTR_CONTROL_ENABLE;
    dcb.fRtsControl = RTS_CONTROL_ENABLE;

    if (!SetCommState(g_app.serial, &dcb)) {
        MessageBoxW(g_app.hwnd, L"Cannot apply serial settings.", L"Serial Tool", MB_ICONERROR);
        CloseHandle(g_app.serial);
        g_app.serial = INVALID_HANDLE_VALUE;
        return 0;
    }

    SetupComm(g_app.serial, 4096, 4096);
    PurgeComm(g_app.serial, PURGE_RXCLEAR | PURGE_TXCLEAR);

    timeouts.ReadIntervalTimeout = 50;
    timeouts.ReadTotalTimeoutConstant = 50;
    timeouts.ReadTotalTimeoutMultiplier = 10;
    timeouts.WriteTotalTimeoutConstant = 1000;
    timeouts.WriteTotalTimeoutMultiplier = 10;
    SetCommTimeouts(g_app.serial, &timeouts);

    InterlockedExchange(&g_app.reading, 1);
    g_app.reader_thread = CreateThread(NULL, 0, reader_proc, &g_app, 0, NULL);
    if (!g_app.reader_thread) {
        MessageBoxW(g_app.hwnd, L"Cannot start serial reader thread.", L"Serial Tool", MB_ICONERROR);
        CloseHandle(g_app.serial);
        g_app.serial = INVALID_HANDLE_VALUE;
        InterlockedExchange(&g_app.reading, 0);
        return 0;
    }

    g_app.connected = 1;
    EnableWindow(g_app.port_combo, FALSE);
    EnableWindow(g_app.baud_combo, FALSE);
    EnableWindow(g_app.send_button, TRUE);
    SetWindowTextW(g_app.open_button, L"Close");
    set_status(L"Opened");
    return 1;
}

static void send_serial_text(void)
{
    int wlen;
    wchar_t *wide;
    int utf8_len;
    char *utf8;
    DWORD written = 0;
    BOOL add_crlf;

    if (!g_app.connected || !g_app.serial || g_app.serial == INVALID_HANDLE_VALUE) {
        return;
    }

    wlen = GetWindowTextLengthW(g_app.tx_edit);
    if (wlen <= 0) {
        return;
    }

    wide = (wchar_t *)calloc((size_t)wlen + 3, sizeof(wchar_t));
    if (!wide) {
        return;
    }
    GetWindowTextW(g_app.tx_edit, wide, wlen + 1);

    add_crlf = SendMessageW(g_app.crlf_check, BM_GETCHECK, 0, 0) == BST_CHECKED;
    if (add_crlf) {
        wide[wlen++] = L'\r';
        wide[wlen++] = L'\n';
        wide[wlen] = L'\0';
    }

    utf8_len = WideCharToMultiByte(CP_UTF8, 0, wide, wlen, NULL, 0, NULL, NULL);
    if (utf8_len <= 0) {
        free(wide);
        return;
    }

    utf8 = (char *)malloc((size_t)utf8_len);
    if (!utf8) {
        free(wide);
        return;
    }
    WideCharToMultiByte(CP_UTF8, 0, wide, wlen, utf8, utf8_len, NULL, NULL);

    if (!WriteFile(g_app.serial, utf8, (DWORD)utf8_len, &written, NULL)) {
        MessageBoxW(g_app.hwnd, L"Send failed.", L"Serial Tool", MB_ICONERROR);
    }

    free(utf8);
    free(wide);
}

static HWND make_control(const wchar_t *class_name, const wchar_t *text, DWORD style,
                         int x, int y, int w, int h, HWND parent, int id)
{
    return CreateWindowExW(
        0,
        class_name,
        text,
        style | WS_CHILD | WS_VISIBLE,
        x, y, w, h,
        parent,
        (HMENU)(INT_PTR)id,
        GetModuleHandleW(NULL),
        NULL);
}

static void layout_controls(HWND hwnd)
{
    RECT rc;
    int width;
    int height;
    int margin = 12;
    int top_h = 28;
    int tx_h = 30;
    int y1 = margin;
    int y2;
    int rx_h;

    GetClientRect(hwnd, &rc);
    width = rc.right - rc.left;
    height = rc.bottom - rc.top;
    y2 = height - margin - tx_h;
    rx_h = y2 - (y1 + top_h + margin);
    if (rx_h < 80) {
        rx_h = 80;
    }

    MoveWindow(g_app.port_combo, margin, y1, 110, top_h, TRUE);
    MoveWindow(g_app.baud_combo, margin + 120, y1, 110, top_h, TRUE);
    MoveWindow(g_app.open_button, margin + 240, y1, 80, top_h, TRUE);
    MoveWindow(g_app.clear_button, margin + 330, y1, 80, top_h, TRUE);
    MoveWindow(g_app.crlf_check, margin + 420, y1 + 3, 100, top_h, TRUE);
    MoveWindow(g_app.status_label, margin + 530, y1 + 5, width - margin - 530, 22, TRUE);
    MoveWindow(g_app.rx_edit, margin, y1 + top_h + margin, width - margin * 2, rx_h, TRUE);
    MoveWindow(g_app.tx_edit, margin, y2, width - margin * 2 - 90, tx_h, TRUE);
    MoveWindow(g_app.send_button, width - margin - 80, y2, 80, tx_h, TRUE);
}

static void create_controls(HWND hwnd)
{
    HFONT font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);

    g_app.port_combo = make_control(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL,
                                    0, 0, 0, 0, hwnd, IDC_PORT);
    g_app.baud_combo = make_control(L"COMBOBOX", L"", CBS_DROPDOWN | WS_VSCROLL,
                                    0, 0, 0, 0, hwnd, IDC_BAUD);
    g_app.open_button = make_control(L"BUTTON", L"Open", BS_PUSHBUTTON,
                                     0, 0, 0, 0, hwnd, IDC_OPEN);
    g_app.clear_button = make_control(L"BUTTON", L"Clear", BS_PUSHBUTTON,
                                      0, 0, 0, 0, hwnd, IDC_CLEAR);
    g_app.crlf_check = make_control(L"BUTTON", L"CRLF", BS_AUTOCHECKBOX,
                                    0, 0, 0, 0, hwnd, IDC_CRLF);
    g_app.status_label = make_control(L"STATIC", L"Closed", SS_LEFT,
                                      0, 0, 0, 0, hwnd, IDC_STATUS);
    g_app.rx_edit = CreateWindowExW(
        WS_EX_CLIENTEDGE,
        L"EDIT",
        L"",
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY,
        0, 0, 0, 0,
        hwnd,
        (HMENU)(INT_PTR)IDC_RX,
        GetModuleHandleW(NULL),
        NULL);
    g_app.tx_edit = CreateWindowExW(
        WS_EX_CLIENTEDGE,
        L"EDIT",
        L"",
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
        0, 0, 0, 0,
        hwnd,
        (HMENU)(INT_PTR)IDC_TX,
        GetModuleHandleW(NULL),
        NULL);
    g_app.send_button = make_control(L"BUTTON", L"Send", BS_PUSHBUTTON,
                                     0, 0, 0, 0, hwnd, IDC_SEND);

    SendMessageW(g_app.port_combo, WM_SETFONT, (WPARAM)font, TRUE);
    SendMessageW(g_app.baud_combo, WM_SETFONT, (WPARAM)font, TRUE);
    SendMessageW(g_app.open_button, WM_SETFONT, (WPARAM)font, TRUE);
    SendMessageW(g_app.clear_button, WM_SETFONT, (WPARAM)font, TRUE);
    SendMessageW(g_app.crlf_check, WM_SETFONT, (WPARAM)font, TRUE);
    SendMessageW(g_app.status_label, WM_SETFONT, (WPARAM)font, TRUE);
    SendMessageW(g_app.rx_edit, WM_SETFONT, (WPARAM)font, TRUE);
    SendMessageW(g_app.tx_edit, WM_SETFONT, (WPARAM)font, TRUE);
    SendMessageW(g_app.send_button, WM_SETFONT, (WPARAM)font, TRUE);

    SendMessageW(g_app.crlf_check, BM_SETCHECK, BST_CHECKED, 0);
    EnableWindow(g_app.send_button, FALSE);
    fill_ports();
    fill_baud_rates();
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    switch (msg) {
    case WM_CREATE:
        g_app.hwnd = hwnd;
        g_app.serial = INVALID_HANDLE_VALUE;
        create_controls(hwnd);
        layout_controls(hwnd);
        return 0;

    case WM_SIZE:
        layout_controls(hwnd);
        return 0;

    case WM_COMMAND:
        switch (LOWORD(wparam)) {
        case IDC_OPEN:
            if (g_app.connected) {
                close_serial();
            } else {
                open_serial();
            }
            return 0;
        case IDC_SEND:
            send_serial_text();
            return 0;
        case IDC_CLEAR:
            SetWindowTextW(g_app.rx_edit, L"");
            return 0;
        }
        return 0;

    case WM_SERIAL_DATA: {
        SerialMessage *serial_msg = (SerialMessage *)lparam;
        if (serial_msg) {
            append_text_utf8(g_app.rx_edit, serial_msg->data, serial_msg->len);
            free(serial_msg);
        }
        return 0;
    }

    case WM_SERIAL_ERROR:
        close_serial();
        append_line(g_app.rx_edit, L"[Serial read stopped]");
        set_status(L"Read error");
        return 0;

    case WM_CLOSE:
        close_serial();
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        close_serial();
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE prev_instance, PWSTR cmd_line, int show_cmd)
{
    const wchar_t class_name[] = L"SerialToolWindow";
    WNDCLASSW wc;
    HWND hwnd;
    MSG msg;

    (void)prev_instance;
    (void)cmd_line;

    SecureZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = instance;
    wc.lpszClassName = class_name;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);

    if (!RegisterClassW(&wc)) {
        MessageBoxW(NULL, L"Cannot register window class.", L"Serial Tool", MB_ICONERROR);
        return 1;
    }

    hwnd = CreateWindowExW(
        0,
        class_name,
        L"Serial Tool",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, 820, 520,
        NULL,
        NULL,
        instance,
        NULL);

    if (!hwnd) {
        MessageBoxW(NULL, L"Cannot create window.", L"Serial Tool", MB_ICONERROR);
        return 1;
    }

    ShowWindow(hwnd, show_cmd);
    UpdateWindow(hwnd);

    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    return (int)msg.wParam;
}
