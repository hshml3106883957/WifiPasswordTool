#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <uxtheme.h>

#include "resource.h"
#include "wifi_core.h"

#include <algorithm>
#include <cstring>
#include <cwchar>
#include <iterator>
#include <string>
#include <vector>

#ifndef EM_SETCUEBANNER
#define EM_SETCUEBANNER 0x1501
#endif

namespace {

constexpr wchar_t kWindowClass[] = L"WifiPasswordToolWindow";
constexpr UINT kScanMessage = WM_APP + 1;

constexpr COLORREF kBackground = RGB(243, 247, 251);
constexpr COLORREF kCard = RGB(255, 255, 255);
constexpr COLORREF kHeaderTop = RGB(15, 39, 66);
constexpr COLORREF kHeaderBottom = RGB(14, 99, 132);
constexpr COLORREF kAccent = RGB(46, 205, 245);
constexpr COLORREF kText = RGB(30, 41, 59);
constexpr COLORREF kMuted = RGB(96, 112, 132);

HINSTANCE g_instance = nullptr;
HWND g_window = nullptr;
HWND g_search = nullptr;
HWND g_refresh = nullptr;
HWND g_save = nullptr;
HWND g_openFolder = nullptr;
HWND g_admin = nullptr;
HWND g_autoSave = nullptr;
HWND g_list = nullptr;
HWND g_pathLabel = nullptr;
HWND g_status = nullptr;
HWND g_emptyLabel = nullptr;
HACCEL g_accelerator = nullptr;
HIMAGELIST g_rowImages = nullptr;
HICON g_largeIcon = nullptr;
HICON g_smallIcon = nullptr;
HFONT g_fontTitle = nullptr;
HFONT g_fontSubtitle = nullptr;
HFONT g_fontBody = nullptr;
HFONT g_fontList = nullptr;
HFONT g_fontSmall = nullptr;
HBRUSH g_backgroundBrush = nullptr;
HBRUSH g_whiteBrush = nullptr;

UINT g_dpi = 96;
bool g_isAdmin = false;
bool g_autoSaveEnabled = true;
bool g_scanning = false;
bool g_scanCompleted = false;
bool g_errorDialogShown = false;
std::wstring g_backupDir;
std::wstring g_backupPath;
std::wstring g_lastAutoSaveTime;
std::wstring g_lastSaveError;
std::wstring g_statusText;
wifi::ScanResult g_scan;
std::vector<int> g_view;

void PositionEmptyLabel();
void UpdateEmptyState();

int Scale(int value) {
    return MulDiv(value, static_cast<int>(g_dpi), 96);
}

UINT DpiForWindowSafe(HWND window) {
    using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
    static GetDpiForWindowFn function = [] {
        FARPROC address = GetProcAddress(
            GetModuleHandleW(L"user32.dll"), "GetDpiForWindow");
        GetDpiForWindowFn result = nullptr;
        static_assert(sizeof(result) == sizeof(address),
                      "function pointer size mismatch");
        memcpy(&result, &address, sizeof(result));
        return result;
    }();
    if (function != nullptr) {
        const UINT dpi = function(window);
        if (dpi != 0) {
            return dpi;
        }
    }
    HDC dc = GetDC(window);
    const UINT dpi =
        dc != nullptr ? static_cast<UINT>(GetDeviceCaps(dc, LOGPIXELSX)) : 96;
    if (dc != nullptr) {
        ReleaseDC(window, dc);
    }
    return dpi == 0 ? 96 : dpi;
}

UINT SystemDpi() {
    HDC dc = GetDC(nullptr);
    const UINT dpi =
        dc != nullptr ? static_cast<UINT>(GetDeviceCaps(dc, LOGPIXELSX)) : 96;
    if (dc != nullptr) {
        ReleaseDC(nullptr, dc);
    }
    return dpi == 0 ? 96 : dpi;
}

void CopyFontFace(wchar_t (&destination)[LF_FACESIZE], const wchar_t* source) {
    wcsncpy(destination, source, LF_FACESIZE - 1);
    destination[LF_FACESIZE - 1] = L'\0';
}

HFONT CreateUiFont(int points, int weight) {
    LOGFONTW logFont{};
    logFont.lfHeight = -MulDiv(points, static_cast<int>(g_dpi), 72);
    logFont.lfWeight = weight;
    logFont.lfQuality = CLEARTYPE_QUALITY;
    logFont.lfCharSet = DEFAULT_CHARSET;
    CopyFontFace(logFont.lfFaceName, L"Microsoft YaHei UI");
    HFONT font = CreateFontIndirectW(&logFont);
    if (font == nullptr) {
        CopyFontFace(logFont.lfFaceName, L"Microsoft YaHei");
        font = CreateFontIndirectW(&logFont);
    }
    if (font == nullptr) {
        CopyFontFace(logFont.lfFaceName, L"Segoe UI");
        font = CreateFontIndirectW(&logFont);
    }
    return font;
}

void DeleteFonts() {
    if (g_fontTitle != nullptr) DeleteObject(g_fontTitle);
    if (g_fontSubtitle != nullptr) DeleteObject(g_fontSubtitle);
    if (g_fontBody != nullptr) DeleteObject(g_fontBody);
    if (g_fontList != nullptr) DeleteObject(g_fontList);
    if (g_fontSmall != nullptr) DeleteObject(g_fontSmall);
    g_fontTitle = nullptr;
    g_fontSubtitle = nullptr;
    g_fontBody = nullptr;
    g_fontList = nullptr;
    g_fontSmall = nullptr;
}

void CreateFonts() {
    DeleteFonts();
    g_fontTitle = CreateUiFont(23, FW_SEMIBOLD);
    g_fontSubtitle = CreateUiFont(10, FW_NORMAL);
    g_fontBody = CreateUiFont(10, FW_NORMAL);
    g_fontList = CreateUiFont(10, FW_NORMAL);
    g_fontSmall = CreateUiFont(9, FW_NORMAL);
}

void ApplyFonts() {
    HWND controls[] = {g_search, g_refresh, g_save, g_openFolder, g_admin,
                       g_autoSave, g_list, g_pathLabel, g_status};
    for (HWND control : controls) {
        if (control != nullptr) {
            SendMessageW(control, WM_SETFONT,
                         reinterpret_cast<WPARAM>(g_fontBody), TRUE);
        }
    }
    if (g_list != nullptr) {
        SendMessageW(g_list, WM_SETFONT,
                     reinterpret_cast<WPARAM>(g_fontList), TRUE);
    }
    if (g_pathLabel != nullptr) {
        SendMessageW(g_pathLabel, WM_SETFONT,
                     reinterpret_cast<WPARAM>(g_fontSmall), TRUE);
    }
    if (g_emptyLabel != nullptr) {
        SendMessageW(g_emptyLabel, WM_SETFONT,
                     reinterpret_cast<WPARAM>(g_fontBody), TRUE);
    }
    if (g_status != nullptr) {
        SendMessageW(g_status, WM_SETFONT,
                     reinterpret_cast<WPARAM>(g_fontSmall), TRUE);
    }
}

std::wstring GetControlText(HWND control) {
    const int length = GetWindowTextLengthW(control);
    std::wstring text(static_cast<size_t>(length) + 1, L'\0');
    GetWindowTextW(control, text.data(), length + 1);
    text.resize(static_cast<size_t>(length));
    return text;
}

std::wstring ToLower(std::wstring text) {
    if (!text.empty()) {
        CharLowerBuffW(text.data(), static_cast<DWORD>(text.size()));
    }
    return text;
}

std::wstring FirstLine(const std::wstring& text) {
    const size_t newline = text.find_first_of(L"\r\n");
    return newline == std::wstring::npos ? text : text.substr(0, newline);
}

std::wstring ClockString() {
    SYSTEMTIME time{};
    GetLocalTime(&time);
    wchar_t buffer[32]{};
    swprintf(buffer, std::size(buffer), L"%02u:%02u:%02u", time.wHour,
             time.wMinute, time.wSecond);
    return buffer;
}

std::wstring ModulePath() {
    std::wstring buffer(32768, L'\0');
    const DWORD length = GetModuleFileNameW(
        nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    buffer.resize(length);
    return buffer;
}

bool HasArgument(const wchar_t* argument) {
    int count = 0;
    LPWSTR* args = CommandLineToArgvW(GetCommandLineW(), &count);
    if (args == nullptr) {
        return false;
    }
    bool found = false;
    for (int i = 1; i < count; ++i) {
        if (CompareStringOrdinal(args[i], -1, argument, -1, TRUE) ==
            CSTR_EQUAL) {
            found = true;
            break;
        }
    }
    LocalFree(args);
    return found;
}

bool RelaunchElevated() {
    const std::wstring executable = ModulePath();
    const size_t slash = executable.find_last_of(L"\\/");
    const std::wstring directory =
        slash == std::wstring::npos ? std::wstring() : executable.substr(0, slash);

    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOASYNC;
    info.lpVerb = L"runas";
    info.lpFile = executable.c_str();
    std::wstring parameters = L"--elevated";
    if (!g_autoSaveEnabled) {
        parameters += L" --no-autosave";
    }
    info.lpParameters = parameters.c_str();
    info.lpDirectory = directory.empty() ? nullptr : directory.c_str();
    info.nShow = SW_SHOWNORMAL;
    if (ShellExecuteExW(&info)) {
        return true;
    }
    return false;
}

void UpdateAdminButton() {
    if (g_admin == nullptr) {
        return;
    }
    if (g_isAdmin) {
        SetWindowTextW(g_admin, L"管理员模式已启用");
        EnableWindow(g_admin, FALSE);
    } else {
        SetWindowTextW(g_admin, L"以管理员身份重启");
        EnableWindow(g_admin, TRUE);
    }
}

void SetPathText(const std::wstring& text) {
    if (g_pathLabel == nullptr) {
        return;
    }
    SetWindowTextW(g_pathLabel, text.c_str());
}

void UpdatePathLabel() {
    if (g_autoSaveEnabled) {
        std::wstring text = L"自动备份：" + g_backupPath;
        if (!g_lastSaveError.empty()) {
            text = L"自动备份失败：" + FirstLine(g_lastSaveError);
            SetPathText(text);
            return;
        }
        if (!g_lastAutoSaveTime.empty()) {
            text += L"  （上次 " + g_lastAutoSaveTime + L"）";
        }
        SetPathText(text);
    } else {
        SetPathText(L"自动保存已关闭，可点击“保存为 TXT”手动导出");
    }
}

void UpdateStatusBar() {
    if (g_status == nullptr) {
        return;
    }
    RECT client{};
    GetClientRect(g_window, &client);
    int parts[3]{};
    parts[0] = client.right * 56 / 100;
    parts[1] = client.right * 79 / 100;
    parts[2] = -1;
    SendMessageW(g_status, SB_SETPARTS, 3,
                 reinterpret_cast<LPARAM>(parts));
    SendMessageW(g_status, SB_SETTEXTW, 0,
                 reinterpret_cast<LPARAM>(g_statusText.c_str()));
    std::wstring autoPart =
        L"自动保存：" + std::wstring(g_autoSaveEnabled ? L"开" : L"关");
    SendMessageW(g_status, SB_SETTEXTW, 1,
                 reinterpret_cast<LPARAM>(autoPart.c_str()));
    std::wstring modePart = g_isAdmin ? L"管理员模式" : L"普通权限";
    SendMessageW(g_status, SB_SETTEXTW, 2,
                 reinterpret_cast<LPARAM>(modePart.c_str()));
}

void SetStatus(const std::wstring& text) {
    g_statusText = text;
    UpdateStatusBar();
}

void UpdateSummaryStatus() {
    std::wstring status;
    const std::wstring query = GetControlText(g_search);
    if (g_scan.error != ERROR_SUCCESS) {
        status = L"读取失败：" + FirstLine(g_scan.errorMessage);
    } else if (!g_scan.networks.empty() && !query.empty()) {
        wchar_t buffer[256]{};
        swprintf(buffer, std::size(buffer), L"筛选：显示 %u / %u 个网络",
                 static_cast<unsigned>(g_view.size()),
                 static_cast<unsigned>(g_scan.networks.size()));
        status = buffer;
        if (g_view.empty()) {
            status += L"  ·  没有匹配项";
        }
    } else if (g_scan.noWirelessInterface) {
        status = L"未检测到无线网卡（本机可能没有 Wi-Fi 硬件或已被禁用）";
    } else if (g_scan.networks.empty()) {
        status = L"没有找到已保存的 WiFi 网络配置";
    } else {
        size_t readable = 0;
        for (const wifi::Network& network : g_scan.networks) {
            if (wifi::NetworkHasReadablePassword(network)) {
                ++readable;
            }
        }
        wchar_t buffer[256]{};
        swprintf(buffer, std::size(buffer),
                 L"已读取 %u 个网络，其中 %u 个密码可读",
                 static_cast<unsigned>(g_scan.networks.size()),
                 static_cast<unsigned>(readable));
        status = buffer;
        if (g_scan.accessDenied) {
            status += L"  ·  部分密码需要管理员权限";
        }
    }
    if (!g_lastAutoSaveTime.empty() && g_lastSaveError.empty()) {
        status += L"  ·  已自动保存";
    }
    if (!g_lastSaveError.empty()) {
        status += L"  ·  自动保存失败";
    }
    g_statusText = status;
    UpdateStatusBar();
}

void UpdateRowImageList() {
    if (g_list == nullptr) {
        return;
    }
    HIMAGELIST images = ImageList_Create(1, Scale(30), ILC_COLOR32, 0, 1);
    HIMAGELIST old = ListView_SetImageList(g_list, images, LVSIL_SMALL);
    if (old != nullptr) {
        ImageList_Destroy(old);
    }
    g_rowImages = images;
}

void UpdateColumns(int listWidth) {
    if (g_list == nullptr || listWidth <= 0) {
        return;
    }
    const int width = std::max(listWidth - Scale(2), Scale(400));
    const int first = width * 27 / 100;
    const int second = width * 26 / 100;
    const int third = width * 21 / 100;
    const int fourth = width - first - second - third;
    ListView_SetColumnWidth(g_list, 0, first);
    ListView_SetColumnWidth(g_list, 1, second);
    ListView_SetColumnWidth(g_list, 2, third);
    ListView_SetColumnWidth(g_list, 3, fourth);
}

void LayoutControls(HWND window) {
    RECT client{};
    GetClientRect(window, &client);
    const int width = client.right;
    const int height = client.bottom;
    if (g_status != nullptr) {
        SendMessageW(g_status, WM_SIZE, 0, 0);
    }
    RECT statusRect{};
    int statusHeight = Scale(24);
    if (g_status != nullptr && GetWindowRect(g_status, &statusRect)) {
        statusHeight = statusRect.bottom - statusRect.top;
    }

    const int margin = Scale(24);
    const int toolbarY = Scale(108) + Scale(16);
    const int controlHeight = Scale(36);
    const int gap = Scale(8);
    int x = margin;

    MoveWindow(g_refresh, x, toolbarY, Scale(88), controlHeight, TRUE);
    x += Scale(88) + gap;
    MoveWindow(g_save, x, toolbarY, Scale(108), controlHeight, TRUE);
    x += Scale(108) + gap;
    MoveWindow(g_openFolder, x, toolbarY, Scale(136), controlHeight, TRUE);
    x += Scale(136) + gap;
    MoveWindow(g_admin, x, toolbarY, Scale(150), controlHeight, TRUE);
    x += Scale(150) + Scale(14);
    MoveWindow(g_autoSave, x, toolbarY + Scale(8), Scale(116), Scale(22), TRUE);

    const int searchWidth = Scale(250);
    const int searchX = std::max(width - margin - searchWidth, x + gap);
    MoveWindow(g_search, searchX, toolbarY,
               std::max(Scale(150), width - margin - searchX), controlHeight,
               TRUE);

    const int pathY = toolbarY + controlHeight + Scale(8);
    MoveWindow(g_pathLabel, margin, pathY, width - margin * 2, Scale(22), TRUE);

    const int listY = pathY + Scale(22) + Scale(10);
    const int listHeight =
        std::max(Scale(80), height - statusHeight - Scale(16) - listY);
    const int listWidth = width - margin * 2;
    MoveWindow(g_list, margin, listY, listWidth, listHeight, TRUE);
    UpdateColumns(listWidth - Scale(4));
    PositionEmptyLabel();

    if (g_status != nullptr) {
        SetWindowPos(g_status, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);
    }
    UpdateStatusBar();
}

void ApplyDpi(HWND window, UINT dpi) {
    g_dpi = dpi;
    CreateFonts();
    ApplyFonts();
    UpdateRowImageList();
    if (g_largeIcon != nullptr) {
        DestroyIcon(g_largeIcon);
        g_largeIcon = nullptr;
    }
    g_largeIcon = static_cast<HICON>(LoadImageW(
        g_instance, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, Scale(64),
        Scale(64), LR_DEFAULTCOLOR));
    LayoutControls(window);
    InvalidateRect(window, nullptr, TRUE);
}

void DrawHeader(HDC dc, const RECT& client) {
    const int headerHeight = Scale(108);
    TRIVERTEX vertices[2]{};
    vertices[0].x = 0;
    vertices[0].y = 0;
    vertices[0].Red = GetRValue(kHeaderTop) << 8;
    vertices[0].Green = GetGValue(kHeaderTop) << 8;
    vertices[0].Blue = GetBValue(kHeaderTop) << 8;
    vertices[1].x = client.right;
    vertices[1].y = headerHeight;
    vertices[1].Red = GetRValue(kHeaderBottom) << 8;
    vertices[1].Green = GetGValue(kHeaderBottom) << 8;
    vertices[1].Blue = GetBValue(kHeaderBottom) << 8;
    GRADIENT_RECT gradient{0, 1};
    GradientFill(dc, vertices, 2, &gradient, 1, GRADIENT_FILL_RECT_H);

    // A subtle diagonal glow keeps the header from looking flat.
    for (int i = 0; i < 5; ++i) {
        const int offset = Scale(20 + i * 24);
        HPEN pen = CreatePen(PS_SOLID, 1, RGB(18 + i * 4, 76 + i * 5,
                                                104 + i * 5));
        HGDIOBJ oldPen = SelectObject(dc, pen);
        MoveToEx(dc, client.right - Scale(320) + offset, 0, nullptr);
        LineTo(dc, client.right - Scale(80) + offset, headerHeight);
        SelectObject(dc, oldPen);
        DeleteObject(pen);
    }

    if (g_largeIcon != nullptr) {
        DrawIconEx(dc, Scale(24), Scale(22), g_largeIcon, Scale(64), Scale(64),
                   0, nullptr, DI_NORMAL);
    }

    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    HGDIOBJ oldFont = SelectObject(dc, g_fontTitle);
    RECT titleRect{Scale(104), Scale(17), client.right - Scale(250),
                   Scale(63)};
    DrawTextW(dc, L"WiFi 密码查看器", -1, &titleRect,
              DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    SelectObject(dc, g_fontSubtitle);
    SetTextColor(dc, RGB(181, 218, 238));
    RECT subtitleRect{Scale(106), Scale(62), client.right - Scale(250),
                      Scale(90)};
    DrawTextW(dc, L"查看已保存的无线网络密码，并自动备份为 TXT 文件", -1,
              &subtitleRect, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);

    const wchar_t* pill = L"本机读取 · 不上传";
    SIZE pillTextSize{};
    SelectObject(dc, g_fontSmall);
    GetTextExtentPoint32W(dc, pill, static_cast<int>(wcslen(pill)),
                          &pillTextSize);
    const int pillWidth = pillTextSize.cx + Scale(28);
    const int pillHeight = Scale(30);
    const int pillX = client.right - Scale(24) - pillWidth;
    const int pillY = Scale(38);
    if (pillX > Scale(620)) {
        HPEN pillPen = CreatePen(PS_SOLID, 1, RGB(93, 207, 240));
        HGDIOBJ oldPen = SelectObject(dc, pillPen);
        HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(HOLLOW_BRUSH));
        RoundRect(dc, pillX, pillY, pillX + pillWidth, pillY + pillHeight,
                  pillHeight, pillHeight);
        SelectObject(dc, oldBrush);
        SelectObject(dc, oldPen);
        DeleteObject(pillPen);
        SetTextColor(dc, RGB(113, 226, 249));
        RECT pillRect{pillX, pillY, pillX + pillWidth, pillY + pillHeight};
        DrawTextW(dc, pill, -1, &pillRect,
                  DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    }

    SelectObject(dc, oldFont);
    RECT accentRect{0, headerHeight - Scale(3), client.right, headerHeight};
    HBRUSH accentBrush = CreateSolidBrush(kAccent);
    FillRect(dc, &accentRect, accentBrush);
    DeleteObject(accentBrush);
}

void PaintWindow(HWND window) {
    PAINTSTRUCT paint{};
    HDC dc = BeginPaint(window, &paint);
    RECT client{};
    GetClientRect(window, &client);
    const int width = client.right;
    const int height = client.bottom;

    HDC memory = CreateCompatibleDC(dc);
    HBITMAP bitmap = CreateCompatibleBitmap(dc, width, height);
    HGDIOBJ oldBitmap = SelectObject(memory, bitmap);
    FillRect(memory, &client, g_backgroundBrush);
    DrawHeader(memory, client);
    BitBlt(dc, 0, 0, width, height, memory, 0, 0, SRCCOPY);

    SelectObject(memory, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(memory);
    EndPaint(window, &paint);
}

void PositionEmptyLabel() {
    if (g_emptyLabel == nullptr || g_list == nullptr) {
        return;
    }
    RECT listRect{};
    GetWindowRect(g_list, &listRect);
    MapWindowPoints(HWND_DESKTOP, g_window,
                    reinterpret_cast<POINT*>(&listRect), 2);
    const int headerHeight = Scale(34);
    SetWindowPos(g_emptyLabel, HWND_TOP, listRect.left + Scale(2),
                 listRect.top + headerHeight,
                 std::max(Scale(10),
                          static_cast<int>(listRect.right - listRect.left) -
                              Scale(4)),
                 std::max(Scale(10),
                          static_cast<int>(listRect.bottom - listRect.top) -
                              headerHeight - Scale(2)),
                 SWP_NOACTIVATE);
}

void UpdateEmptyState() {
    if (g_emptyLabel == nullptr || g_list == nullptr) {
        return;
    }
    const int count = ListView_GetItemCount(g_list);
    if (!g_scanCompleted || count > 0) {
        ShowWindow(g_emptyLabel, SW_HIDE);
        return;
    }
    std::wstring message;
    if (g_scan.error != ERROR_SUCCESS) {
        message = L"读取失败，请检查无线网卡和 WLAN 服务";
    } else if (!GetControlText(g_search).empty()) {
        message = L"没有匹配的无线网络";
    } else if (g_scan.noWirelessInterface) {
        message = L"未检测到无线网卡，本机可能没有 Wi-Fi 硬件";
    } else {
        message = L"没有找到已保存的 WiFi 网络";
    }
    SetWindowTextW(g_emptyLabel, message.c_str());
    PositionEmptyLabel();
    SetWindowPos(g_emptyLabel, HWND_TOP, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(g_emptyLabel, nullptr, TRUE);
}

void PopulateList() {
    if (g_list == nullptr) {
        return;
    }
    SendMessageW(g_list, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(g_list);

    std::wstring query = ToLower(GetControlText(g_search));
    g_view.clear();
    for (size_t i = 0; i < g_scan.networks.size(); ++i) {
        const wifi::Network& network = g_scan.networks[i];
        if (!query.empty()) {
            const std::wstring haystack =
                ToLower(network.ssid + L" " + network.interfaceName + L" " +
                        wifi::PasswordForDisplay(network));
            if (haystack.find(query) == std::wstring::npos) {
                continue;
            }
        }
        const int row = static_cast<int>(g_view.size());
        LVITEMW item{};
        item.mask = LVIF_TEXT;
        item.iItem = row;
        item.pszText = const_cast<wchar_t*>(network.ssid.c_str());
        const int inserted = ListView_InsertItem(g_list, &item);
        if (inserted < 0) {
            continue;
        }
        std::wstring password = wifi::PasswordForDisplay(network);
        std::wstring security = network.authentication.empty()
                                    ? L"未知"
                                    : wifi::BuildSecurityLabel(
                                          network.authentication,
                                          network.encryption);
        ListView_SetItemText(g_list, row, 1,
                             const_cast<wchar_t*>(password.c_str()));
        ListView_SetItemText(g_list, row, 2,
                             const_cast<wchar_t*>(security.c_str()));
        ListView_SetItemText(g_list, row, 3,
                             const_cast<wchar_t*>(network.interfaceName.c_str()));
        g_view.push_back(static_cast<int>(i));
    }

    SendMessageW(g_list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_list, nullptr, TRUE);
    UpdateEmptyState();
    UpdateSummaryStatus();
}

bool SaveReportTo(const std::wstring& path, bool automatic) {
    std::wstring error;
    if (!wifi::SaveUtf8File(path, wifi::BuildReport(g_scan), &error)) {
        if (automatic) {
            g_lastSaveError = error;
            UpdatePathLabel();
            UpdateSummaryStatus();
        } else {
            MessageBoxW(g_window, error.c_str(), L"保存失败",
                        MB_OK | MB_ICONERROR);
        }
        return false;
    }
    if (automatic) {
        g_lastAutoSaveTime = ClockString();
        g_lastSaveError.clear();
        UpdatePathLabel();
        UpdateSummaryStatus();
    }
    return true;
}

void AutoSaveReport() {
    if (!g_autoSaveEnabled) {
        return;
    }
    SaveReportTo(g_backupPath, true);
}

void RefreshNetworks() {
    if (g_scanning) {
        return;
    }
    g_scanning = true;
    g_lastSaveError.clear();
    g_lastAutoSaveTime.clear();
    SetStatus(L"正在读取已保存的无线网络…");
    EnableWindow(g_refresh, FALSE);
    EnableWindow(g_save, FALSE);
    HCURSOR oldCursor = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    UpdateWindow(g_window);

    g_scan = wifi::ScanSavedNetworks();
    g_scanCompleted = true;
    if (g_scan.error == ERROR_SUCCESS) {
        g_errorDialogShown = false;
    }

    EnableWindow(g_refresh, TRUE);
    EnableWindow(g_save, TRUE);
    SetCursor(oldCursor);
    g_scanning = false;

    PopulateList();
    UpdateSummaryStatus();
    if (g_autoSaveEnabled && g_scan.error == ERROR_SUCCESS) {
        AutoSaveReport();
    } else {
        UpdatePathLabel();
    }

    if (g_scan.error != ERROR_SUCCESS && !g_errorDialogShown) {
        g_errorDialogShown = true;
        std::wstring message = g_scan.errorMessage;
        if (message.empty()) {
            message = wifi::FormatWindowsError(g_scan.error);
        }
        MessageBoxW(g_window, message.c_str(), L"读取 WiFi 网络失败",
                    MB_OK | MB_ICONWARNING);
    }
}

bool CopyTextToClipboard(const std::wstring& text) {
    if (!OpenClipboard(g_window)) {
        return false;
    }
    EmptyClipboard();
    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (memory == nullptr) {
        CloseClipboard();
        return false;
    }
    void* destination = GlobalLock(memory);
    if (destination == nullptr) {
        GlobalFree(memory);
        CloseClipboard();
        return false;
    }
    memcpy(destination, text.c_str(), bytes);
    GlobalUnlock(memory);
    if (SetClipboardData(CF_UNICODETEXT, memory) == nullptr) {
        GlobalFree(memory);
        CloseClipboard();
        return false;
    }
    CloseClipboard();
    return true;
}

int SelectedNetworkIndex() {
    if (g_list == nullptr) {
        return -1;
    }
    const int row = ListView_GetNextItem(g_list, -1, LVNI_SELECTED);
    if (row < 0 || static_cast<size_t>(row) >= g_view.size()) {
        return -1;
    }
    return g_view[static_cast<size_t>(row)];
}

void CopySelectedPassword() {
    const int index = SelectedNetworkIndex();
    if (index < 0) {
        return;
    }
    const wifi::Network& network = g_scan.networks[static_cast<size_t>(index)];
    if (network.state != wifi::PasswordState::Present) {
        SetStatus(L"该网络没有可复制的明文密码");
        return;
    }
    if (CopyTextToClipboard(network.password)) {
        SetStatus(L"密码已复制到剪贴板：" + network.ssid);
    } else {
        SetStatus(L"复制失败：无法访问剪贴板");
    }
}

void CopySelectedAll() {
    const int index = SelectedNetworkIndex();
    if (index < 0) {
        return;
    }
    const wifi::Network& network = g_scan.networks[static_cast<size_t>(index)];
    std::wstring text = L"网络名称：" + network.ssid + L"\r\n密码：" +
                        wifi::PasswordForDisplay(network) + L"\r\n安全类型：" +
                        (network.authentication.empty()
                             ? L"未知"
                             : wifi::BuildSecurityLabel(network.authentication,
                                                        network.encryption)) +
                        L"\r\n无线网卡：" + network.interfaceName;
    if (CopyTextToClipboard(text)) {
        SetStatus(L"网络信息已复制到剪贴板");
    } else {
        SetStatus(L"复制失败：无法访问剪贴板");
    }
}

void CopySelectedSsid() {
    const int index = SelectedNetworkIndex();
    if (index < 0) {
        return;
    }
    const wifi::Network& network = g_scan.networks[static_cast<size_t>(index)];
    if (CopyTextToClipboard(network.ssid)) {
        SetStatus(L"网络名称已复制到剪贴板");
    } else {
        SetStatus(L"复制失败：无法访问剪贴板");
    }
}

void OpenBackupFolder() {
    std::wstring error;
    if (!wifi::EnsureDirectory(g_backupDir, &error)) {
        MessageBoxW(g_window, error.c_str(), L"无法打开备份目录",
                    MB_OK | MB_ICONERROR);
        return;
    }
    const HINSTANCE result = ShellExecuteW(g_window, L"open",
                                            g_backupDir.c_str(), nullptr,
                                            nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(result) <= 32) {
        std::wstring message = L"无法打开备份目录，请手动打开：\n";
        message += g_backupDir;
        MessageBoxW(g_window, message.c_str(), L"打开失败",
                    MB_OK | MB_ICONERROR);
    }
}

void SaveManually() {
    std::wstring directoryError;
    wifi::EnsureDirectory(g_backupDir, &directoryError);
    wchar_t filePath[1024]{};
    const std::wstring suggested =
        g_backupDir + L"\\" + wifi::TimestampedFileName();
    const size_t copyLength =
        std::min(suggested.size(), std::size(filePath) - 1);
    wmemcpy(filePath, suggested.c_str(), copyLength);
    filePath[copyLength] = L'\0';

    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = g_window;
    dialog.lpstrFilter = L"文本文件 (*.txt)\0*.txt\0所有文件 (*.*)\0*.*\0\0";
    dialog.lpstrFile = filePath;
    dialog.nMaxFile = static_cast<DWORD>(std::size(filePath));
    dialog.lpstrInitialDir = g_backupDir.c_str();
    dialog.lpstrTitle = L"保存 WiFi 密码备份";
    dialog.lpstrDefExt = L"txt";
    dialog.Flags = OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT |
                   OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&dialog)) {
        return;
    }
    if (SaveReportTo(filePath, false)) {
        SetStatus(L"已保存到：" + std::wstring(filePath));
    }
}

void HandleListMenuCommand(int command, int networkIndex) {
    if (networkIndex < 0 ||
        static_cast<size_t>(networkIndex) >= g_scan.networks.size()) {
        return;
    }
    if (command == IDM_SAVE) {
        SaveManually();
        return;
    }
    if (command == IDM_OPEN_FOLDER) {
        OpenBackupFolder();
        return;
    }
    if (command == IDM_COPY_PASSWORD) {
        CopySelectedPassword();
        return;
    }
    if (command == IDM_COPY_SSID) {
        CopySelectedSsid();
        return;
    }
    if (command == IDM_COPY_ALL) {
        CopySelectedAll();
    }
}

void ShowListContextMenu(int row) {
    if (row < 0 || static_cast<size_t>(row) >= g_view.size()) {
        return;
    }
    ListView_SetItemState(g_list, row, LVIS_SELECTED | LVIS_FOCUSED,
                          LVIS_SELECTED | LVIS_FOCUSED);
    const int index = g_view[static_cast<size_t>(row)];
    const wifi::Network& network = g_scan.networks[static_cast<size_t>(index)];

    HMENU menu = CreatePopupMenu();
    const UINT passwordFlags =
        network.state == wifi::PasswordState::Present ? MF_STRING
                                                      : MF_STRING | MF_GRAYED;
    AppendMenuW(menu, passwordFlags, IDM_COPY_PASSWORD, L"复制密码");
    AppendMenuW(menu, MF_STRING, IDM_COPY_SSID, L"复制网络名称");
    AppendMenuW(menu, MF_STRING, IDM_COPY_ALL, L"复制全部信息");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_SAVE, L"保存为 TXT…");
    AppendMenuW(menu, MF_STRING, IDM_OPEN_FOLDER, L"打开备份文件夹");

    POINT point{};
    GetCursorPos(&point);
    const int command = TrackPopupMenu(
        menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, 0, g_window,
        nullptr);
    DestroyMenu(menu);
    if (command != 0) {
        HandleListMenuCommand(command, index);
    }
}

void CreateControls(HWND window) {
    const DWORD buttonStyle = WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON;
    g_refresh = CreateWindowExW(0, L"BUTTON", L"刷新列表", buttonStyle,
                               0, 0, 0, 0, window,
                               reinterpret_cast<HMENU>(IDC_REFRESH), g_instance,
                               nullptr);
    g_save = CreateWindowExW(0, L"BUTTON", L"保存为 TXT", buttonStyle, 0, 0, 0,
                             0, window,
                             reinterpret_cast<HMENU>(IDC_SAVE), g_instance,
                             nullptr);
    g_openFolder = CreateWindowExW(0, L"BUTTON", L"打开备份文件夹", buttonStyle,
                                   0, 0, 0, 0, window,
                                   reinterpret_cast<HMENU>(IDC_OPEN_FOLDER),
                                   g_instance, nullptr);
    g_admin = CreateWindowExW(0, L"BUTTON", L"以管理员身份重启", buttonStyle,
                              0, 0, 0, 0, window,
                              reinterpret_cast<HMENU>(IDC_ADMIN), g_instance,
                              nullptr);
    g_autoSave = CreateWindowExW(
        0, L"BUTTON", L"自动保存 TXT",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, 0, 0, 0, 0,
        window, reinterpret_cast<HMENU>(IDC_AUTOSAVE), g_instance, nullptr);
    Button_SetCheck(g_autoSave,
                    g_autoSaveEnabled ? BST_CHECKED : BST_UNCHECKED);

    g_search = CreateWindowExW(
        WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, 0, 0, 0, 0,
        window, reinterpret_cast<HMENU>(IDC_SEARCH), g_instance, nullptr);
    SendMessageW(g_search, EM_SETCUEBANNER, TRUE,
                 reinterpret_cast<LPARAM>(L"搜索网络名称或网卡"));

    g_list = CreateWindowExW(
        WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS | LVS_REPORT |
            LVS_SINGLESEL | LVS_SHOWSELALWAYS,
        0, 0, 0, 0, window, reinterpret_cast<HMENU>(IDC_LIST), g_instance,
        nullptr);
    ListView_SetExtendedListViewStyle(
        g_list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP |
                    LVS_EX_GRIDLINES);
    ListView_SetBkColor(g_list, kCard);
    ListView_SetTextBkColor(g_list, kCard);
    ListView_SetTextColor(g_list, kText);
    SetWindowTheme(g_list, L"Explorer", nullptr);

    LVCOLUMNW column{};
    column.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
    column.fmt = LVCFMT_LEFT;
    column.cx = Scale(260);
    column.pszText = const_cast<wchar_t*>(L"网络名称（SSID）");
    ListView_InsertColumn(g_list, 0, &column);
    column.pszText = const_cast<wchar_t*>(L"密码");
    column.cx = Scale(230);
    ListView_InsertColumn(g_list, 1, &column);
    column.pszText = const_cast<wchar_t*>(L"安全类型");
    column.cx = Scale(200);
    ListView_InsertColumn(g_list, 2, &column);
    column.pszText = const_cast<wchar_t*>(L"无线网卡");
    column.cx = Scale(260);
    ListView_InsertColumn(g_list, 3, &column);

    g_emptyLabel = CreateWindowExW(
        0, L"STATIC", L"",
        WS_CHILD | WS_CLIPSIBLINGS | SS_CENTER | SS_CENTERIMAGE | SS_NOPREFIX,
        0, 0, 0, 0,
        window, reinterpret_cast<HMENU>(IDC_EMPTY), g_instance, nullptr);

    g_pathLabel = CreateWindowExW(
        0, L"STATIC", L"",
        WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX |
            SS_PATHELLIPSIS,
        0, 0, 0, 0, window, reinterpret_cast<HMENU>(IDC_PATH), g_instance,
        nullptr);

    g_status = CreateWindowExW(
        0, STATUSCLASSNAMEW, L"",
        WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP, 0, 0, 0, 0, window,
        reinterpret_cast<HMENU>(IDC_STATUS), g_instance, nullptr);

    ApplyFonts();
    UpdateAdminButton();
}

void HandleCommand(WORD id, WORD notification) {
    if (id == IDC_SEARCH && notification == EN_CHANGE) {
        PopulateList();
        return;
    }
    if (id == IDC_AUTOSAVE && notification == BN_CLICKED) {
        g_autoSaveEnabled = Button_GetCheck(g_autoSave) == BST_CHECKED;
        g_lastSaveError.clear();
        if (g_autoSaveEnabled && g_scanCompleted &&
            g_scan.error == ERROR_SUCCESS) {
            AutoSaveReport();
        } else {
            if (!g_autoSaveEnabled) {
                g_lastAutoSaveTime.clear();
            }
            UpdatePathLabel();
            UpdateSummaryStatus();
        }
        return;
    }
    if (notification != BN_CLICKED) {
        return;
    }
    switch (id) {
        case IDC_REFRESH:
            RefreshNetworks();
            break;
        case IDC_SAVE:
            SaveManually();
            break;
        case IDC_OPEN_FOLDER:
            OpenBackupFolder();
            break;
        case IDC_ADMIN:
            if (!g_isAdmin) {
                if (RelaunchElevated()) {
                    DestroyWindow(g_window);
                } else {
                    SetStatus(L"已取消管理员授权，部分密码可能无法读取");
                }
            }
            break;
        default:
            break;
    }
}

void InitializeBackupPaths() {
    g_backupDir = wifi::BackupDirectory();
    g_backupPath = wifi::DefaultBackupPath();
    UpdatePathLabel();
}

LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam,
                            LPARAM lParam) {
    switch (message) {
        case WM_CREATE: {
            g_window = window;
            g_dpi = DpiForWindowSafe(window);
            CreateFonts();
            g_largeIcon = static_cast<HICON>(LoadImageW(
                g_instance, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, Scale(64),
                Scale(64), LR_DEFAULTCOLOR));
            g_backgroundBrush = CreateSolidBrush(kBackground);
            g_whiteBrush = CreateSolidBrush(kCard);
            CreateControls(window);
            InitializeBackupPaths();
            SetStatus(L"准备读取 WiFi 网络…");
            PostMessageW(window, kScanMessage, 0, 0);
            return 0;
        }
        case WM_GETMINMAXINFO: {
            auto* info = reinterpret_cast<MINMAXINFO*>(lParam);
            info->ptMinTrackSize.x = Scale(960);
            info->ptMinTrackSize.y = Scale(500);
            return 0;
        }
        case WM_SIZE:
            if (g_list != nullptr) {
                LayoutControls(window);
            }
            return 0;
        case WM_DPICHANGED: {
            const UINT newDpi = LOWORD(wParam);
            auto* suggested = reinterpret_cast<RECT*>(lParam);
            SetWindowPos(window, nullptr, suggested->left, suggested->top,
                         suggested->right - suggested->left,
                         suggested->bottom - suggested->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            ApplyDpi(window, newDpi);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            PaintWindow(window);
            return 0;
        case WM_CTLCOLORSTATIC: {
            HDC dc = reinterpret_cast<HDC>(wParam);
            HWND control = reinterpret_cast<HWND>(lParam);
            if (control == g_emptyLabel) {
                SetBkMode(dc, OPAQUE);
                SetBkColor(dc, kCard);
                SetTextColor(dc, kMuted);
                return reinterpret_cast<LRESULT>(g_whiteBrush);
            }
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, kMuted);
            return reinterpret_cast<LRESULT>(g_backgroundBrush);
        }
        case WM_CTLCOLORBTN: {
            HDC dc = reinterpret_cast<HDC>(wParam);
            SetBkColor(dc, kBackground);
            SetTextColor(dc, kText);
            return reinterpret_cast<LRESULT>(g_backgroundBrush);
        }
        case WM_COMMAND:
            HandleCommand(LOWORD(wParam), HIWORD(wParam));
            return 0;
        case WM_NOTIFY: {
            auto* header = reinterpret_cast<NMHDR*>(lParam);
            if (header->hwndFrom == g_list) {
                if (header->code == NM_DBLCLK) {
                    auto* info = reinterpret_cast<NMITEMACTIVATE*>(lParam);
                    if (info->iItem >= 0) {
                        ListView_SetItemState(g_list, info->iItem,
                                              LVIS_SELECTED | LVIS_FOCUSED,
                                              LVIS_SELECTED | LVIS_FOCUSED);
                        CopySelectedPassword();
                    }
                    return 0;
                }
                if (header->code == NM_RCLICK) {
                    auto* info = reinterpret_cast<NMITEMACTIVATE*>(lParam);
                    ShowListContextMenu(info->iItem);
                    return 0;
                }
                if (header->code == LVN_KEYDOWN) {
                    auto* key = reinterpret_cast<NMLVKEYDOWN*>(lParam);
                    if (key->wVKey == VK_RETURN) {
                        CopySelectedPassword();
                    }
                    return 0;
                }
            }
            break;
        }
        case WM_APP + 1:
            RefreshNetworks();
            return 0;
        case WM_DESTROY:
            DeleteFonts();
            if (g_largeIcon != nullptr) {
                DestroyIcon(g_largeIcon);
                g_largeIcon = nullptr;
            }
            if (g_smallIcon != nullptr) {
                DestroyIcon(g_smallIcon);
                g_smallIcon = nullptr;
            }
            if (g_rowImages != nullptr) {
                ImageList_Destroy(g_rowImages);
                g_rowImages = nullptr;
            }
            if (g_accelerator != nullptr) {
                DestroyAcceleratorTable(g_accelerator);
                g_accelerator = nullptr;
            }
            if (g_backgroundBrush != nullptr) {
                DeleteObject(g_backgroundBrush);
                g_backgroundBrush = nullptr;
            }
            if (g_whiteBrush != nullptr) {
                DeleteObject(g_whiteBrush);
                g_whiteBrush = nullptr;
            }
            PostQuitMessage(0);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

}  // namespace

int APIENTRY wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR, int) {
    g_instance = instance;
    g_isAdmin = wifi::IsRunningAsAdmin();
    g_autoSaveEnabled = !HasArgument(L"--no-autosave");

    // Prefer running elevated so Windows lets us request plaintext keys.
    // --no-elevate is useful for automation and for users who want the
    // read-only profile list without a UAC prompt.
    if (!g_isAdmin && !HasArgument(L"--no-elevate") &&
        !HasArgument(L"--elevated")) {
        if (RelaunchElevated()) {
            return 0;
        }
    }

    INITCOMMONCONTROLSEX commonControls{};
    commonControls.dwSize = sizeof(commonControls);
    commonControls.dwICC = ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES |
                           ICC_BAR_CLASSES | ICC_WIN95_CLASSES;
    InitCommonControlsEx(&commonControls);

    const UINT initialDpi = SystemDpi();
    const int initialWidth = MulDiv(1120, static_cast<int>(initialDpi), 96);
    const int initialHeight = MulDiv(720, static_cast<int>(initialDpi), 96);

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.style = CS_HREDRAW | CS_VREDRAW;
    windowClass.lpfnWndProc = WindowProc;
    windowClass.hInstance = instance;
    windowClass.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_APP));
    windowClass.hIconSm = static_cast<HICON>(LoadImageW(
        instance, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, 16, 16,
        LR_DEFAULTCOLOR));
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kWindowClass;
    if (!RegisterClassExW(&windowClass)) {
        return 1;
    }

    RECT workArea{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
    const int width = std::min(
        initialWidth,
        static_cast<int>((workArea.right - workArea.left) * 94 / 100));
    const int height = std::min(
        initialHeight,
        static_cast<int>((workArea.bottom - workArea.top) * 92 / 100));
    RECT windowRect{0, 0, width, height};
    const DWORD style = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN;
    AdjustWindowRectEx(&windowRect, style, FALSE, 0);
    const int windowWidth = windowRect.right - windowRect.left;
    const int windowHeight = windowRect.bottom - windowRect.top;
    const int x = workArea.left + ((workArea.right - workArea.left) - windowWidth) / 2;
    const int y = workArea.top + ((workArea.bottom - workArea.top) - windowHeight) / 2;

    HWND window = CreateWindowExW(
        0, kWindowClass, L"WiFi 密码查看器", style, x, y, windowWidth,
        windowHeight, nullptr, nullptr, instance, nullptr);
    if (window == nullptr) {
        return 1;
    }
    g_smallIcon = windowClass.hIconSm;

    ACCEL accelerators[] = {
        {FVIRTKEY, VK_F5, IDC_REFRESH},
        {FVIRTKEY | FCONTROL, 'S', IDC_SAVE},
    };
    g_accelerator = CreateAcceleratorTableW(
        accelerators, static_cast<int>(std::size(accelerators)));

    ShowWindow(window, SW_SHOW);
    UpdateWindow(window);
    SetForegroundWindow(window);

    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (g_accelerator != nullptr &&
            TranslateAcceleratorW(window, g_accelerator, &message)) {
            continue;
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return static_cast<int>(message.wParam);
}
