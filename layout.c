/* OP1-style native controls. Included by main.c; all controls notify its HWND. */
#include <windows.h>
#include <wchar.h>

/* Win32 TCM_INSERTITEMW ABI. TinyCC ships WinUser but omits CommCtrl.h. */
typedef struct {
    UINT mask, state, stateMask;
    LPWSTR text;
    int textCapacity, image;
    LPARAM parameter;
} LayoutTabItemW;

enum {
    LAYOUT_TAB_SET_SELECTION = 0x1300 + 12,
    LAYOUT_TAB_INSERT_W = 0x1300 + 62,
    LAYOUT_TAB_TEXT = 1,
    LAYOUT_TRACK_NO_TICKS = 0x10
};

typedef struct {
    HWND handle;
    int page;
    int id;
} LayoutItem;

static LayoutItem layoutItems[160];
static int layoutCount, layoutChinese, layoutScale;
static HWND layoutRoot;
static HFONT layoutFont;

static int layoutOverrideDpi;
static int layoutDpi(void)
{
    HDC dc = GetDC(NULL);
    int dpi = dc ? GetDeviceCaps(dc, LOGPIXELSY) : 96;
    RECT wa = {0};
    if (dc) ReleaseDC(NULL, dc);
    if (layoutOverrideDpi) dpi = layoutOverrideDpi;
    if (dpi <= 0) dpi = 96;
    /* Keep the full window (including bottom Apply/Export/Import buttons)
       inside the primary work area even on 1080p screens at 150% DPI. */
    MONITORINFO mi;
    mi.cbSize = sizeof mi;
    if (layoutRoot && GetMonitorInfoW(MonitorFromWindow(layoutRoot,MONITOR_DEFAULTTONEAREST),&mi)) wa=mi.rcWork;
    if (wa.right>wa.left || SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0)) {
        int maxH = (wa.bottom - wa.top) - 48;
        int maxW = (wa.right - wa.left) - 48;
        int wantH = MulDiv(437, 13 * dpi, 8 * 96);
        int wantW = MulDiv(445, 6 * dpi, 4 * 96);
        if (maxH > 300 && wantH > maxH) {
            int fitted = MulDiv(maxH, 8 * 96, 437 * 13);
            if (fitted < 68) fitted = 68;
            if (fitted < dpi) dpi = fitted;
        }
        if (maxW > 300 && wantW > maxW) {
            int fittedW = MulDiv(maxW, 4 * 96, 445 * 6);
            if (fittedW < 68) fittedW = 68;
            if (fittedW < dpi) dpi = fittedW;
        }
    }
    return dpi;
}

/* OP1 v1.07 uses MS Shell Dlg 8 pt. At 96 DPI the measured dialog base
   units are 6 by 13 pixels (alphabet extent 323, text height 13). */
static int layoutX(int x) { return MulDiv(x, 6 * layoutScale, 4 * 96); }
static int layoutY(int y) { return MulDiv(y, 13 * layoutScale, 8 * 96); }
/* Use the new monitor DPI before buildLayout refreshes its cached scale. */
int layoutWidth(void)  { return MulDiv(445, 6 * layoutDpi(), 4 * 96); }
int layoutHeight(void) { return MulDiv(437, 13 * layoutDpi(), 8 * 96); }

static LPCWSTR layoutText(LPCWSTR en, LPCWSTR zh)
{
    return layoutChinese ? zh : en;
}

HWND ui(int id)
{
    int i;
    if (id < 0) return NULL;
    for (i = 0; i < layoutCount; ++i)
        if (layoutItems[i].id == id) return layoutItems[i].handle;
    return NULL;
}

static HWND layoutControl(int page, int id, LPCWSTR cls, LPCWSTR text,
                          DWORD style, DWORD exStyle, int x, int y, int w, int h)
{
    HWND c = CreateWindowExW(exStyle, cls, text, WS_CHILD | style, layoutX(x),
        layoutY(y), layoutX(w), layoutY(h), layoutRoot, (HMENU)(INT_PTR)id,
        GetModuleHandleW(NULL), NULL);
    if (!c) return NULL;
    if (layoutCount >= (int)(sizeof(layoutItems) / sizeof(layoutItems[0]))) {
        /* Registry full: destroy immediately so no orphan HWND leaks. */
        DestroyWindow(c);
        return NULL;
    }
    layoutItems[layoutCount].handle = c;
    layoutItems[layoutCount].page = page;
    layoutItems[layoutCount++].id = id;
    SendMessageW(c, WM_SETFONT, (WPARAM)layoutFont, FALSE);
    return c;
}

static void layoutLabel(int page, int id, LPCWSTR text, int x, int y, int w, int h)
{
    layoutControl(page, id, L"STATIC", text, SS_LEFT | SS_NOPREFIX, 0, x, y, w, h);
}

static void layoutCombo(int page, int id, int x, int y, int w)
{
    layoutControl(page, id, L"COMBOBOX", L"", WS_TABSTOP | WS_VSCROLL |
        CBS_DROPDOWNLIST | CBS_HASSTRINGS, 0, x, y, w, 130);
}

static void layoutButton(int page, int id, LPCWSTR text, int x, int y, int w, int h)
{
    layoutControl(page, id, L"BUTTON", text, WS_TABSTOP | BS_PUSHBUTTON, 0, x, y, w, h);
}

static void layoutEdit(int page, int id, int x, int y, int w, int signedValue)
{
    HWND c = layoutControl(page, id, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL |
        ES_RIGHT | (signedValue ? 0 : ES_NUMBER), WS_EX_CLIENTEDGE, x, y, w, 14);
    SendMessageW(c, EM_SETLIMITTEXT, 6, 0);
}

static void layoutHeader(void)
{
    layoutControl(-1, -1, L"BUTTON", layoutText(L"Info", L"信息"), BS_GROUPBOX, 0,
        13, 7, 419, 69);
    layoutLabel(-1, -1, layoutText(L"Device", L"设备"), 22, 25, 59, 11);
    layoutCombo(-1, 101, 84, 21, 216);
    layoutButton(-1, 102, layoutText(L"Refresh", L"刷新"), 307, 21, 54, 15);
    layoutButton(-1, 103, layoutText(L"中文", L"English"), 367, 21, 55, 15);
    layoutLabel(-1, -1, layoutText(L"Firmware version", L"固件版本"), 22, 51, 60, 11);
    layoutLabel(-1, 104, L"—", 84, 51, 338, 17);
}

static void layoutBasic(void)
{
    int i, y;
    LPCWSTR names[5] = {L"CPI 1", L"CPI 2", L"CPI 3", L"CPI 4", L"CPI 5"};
    layoutLabel(0, -1, layoutText(L"Polling rate", L"回报率"), 24, 119, 54, 11);
    layoutCombo(0, 200, 80, 116, 78);
    layoutLabel(0, -1, layoutText(L"LOD", L"抬升距离"), 177, 119, 48, 11);
    layoutCombo(0, 201, 228, 116, 148);
    layoutLabel(0, -1, layoutText(L"Lift-off", L"抬起"), 24, 141, 54, 11);
    layoutCombo(0, 210, 80, 138, 56);
    layoutLabel(0, -1, layoutText(L"Landing", L"着陆"), 177, 141, 48, 11);
    layoutCombo(0, 211, 228, 138, 56);
    layoutLabel(0, -1, layoutText(L"DPI stages", L"DPI 档位数"), 298, 141, 64, 11);
    layoutCombo(0, 215, 368, 138, 47);
    for (i = 0; i < 5; ++i) {
        y = 162 + i * 45;
        layoutControl(0, 300 + i, L"BUTTON", names[i], BS_RADIOBUTTON | WS_TABSTOP, 0,
            24, y + 9, 46, 13);
        layoutLabel(0, -1, L"X", 73, y + 3, 10, 10);
        layoutLabel(0, -1, L"Y", 73, y + 21, 10, 10);
        layoutControl(0, 400 + i, L"msctls_trackbar32", L"",
            WS_TABSTOP | LAYOUT_TRACK_NO_TICKS, 0, 86, y, 275, 14);
        layoutControl(0, 410 + i, L"msctls_trackbar32", L"",
            WS_TABSTOP | LAYOUT_TRACK_NO_TICKS, 0, 86, y + 18, 275, 14);
        layoutEdit(0, 420 + i, 368, y, 47, 0);
        layoutEdit(0, 430 + i, 368, y + 18, 47, 0);
    }
}

static void layoutAdvanced(void)
{
    const int ids[] = {202, 203, 204, 205, 206, 212};
    LPCWSTR en[] = {L"Sensor FPS", L"Motion Sync", L"CPI downshift",
        L"Landing smooth", L"Dynamic sensitivity", L"Sensitivity curve"};
    LPCWSTR zh[] = {L"传感器帧率", L"动作同步", L"CPI 降档", L"落地平滑", L"动态灵敏度", L"灵敏度曲线"};
    int i;
    for (i = 0; i < 6; ++i) {
        int y = 121 + i * 26;
        layoutLabel(1, -1, layoutText(en[i], zh[i]), 24, y + 3, 88, 12);
        layoutCombo(1, ids[i], 114, y, 116);
    }
    layoutControl(1, 217, L"ViperCurveCanvas", L"", 0, WS_EX_CLIENTEDGE, 238, 121, 176, 118);
    layoutLabel(1, -1, layoutText(L"Threshold", L"起效阈值"), 238, 250, 50, 12);
    layoutEdit(1, 218, 290, 247, 46, 0);
    layoutButton(1, 219, layoutText(L"Reset", L"重置曲线"), 344, 247, 70, 16);
    layoutLabel(1, -1, layoutText(L"Sensor angle", L"传感器角度档位"), 30, 278, 105, 12);
    layoutEdit(1, 207, 142, 275, 52, 1);
    layoutLabel(1, -1, layoutText(L"Wireless sleep (s)", L"无线休眠（秒）"), 30, 303, 105, 12);
    layoutEdit(1, 208, 142, 300, 52, 0);
    layoutLabel(1, -1, layoutText(L"Low battery (%)", L"低电量阈值 (%)"), 30, 328, 105, 12);
    layoutEdit(1, 209, 142, 325, 52, 0);
    layoutLabel(1, -1, layoutText(L"Rest deadzone", L"静止死区"), 30, 353, 82, 12);
    layoutCombo(1, 220, 114, 350, 96);
    layoutLabel(1, -1, layoutText(L"Angle snapping", L"直线修正"), 225, 278, 96, 12);
    layoutCombo(1, 213, 325, 275, 86);
    layoutLabel(1, -1, layoutText(L"Prevent sleep", L"禁止传感器休眠"), 225, 303, 96, 12);
    layoutCombo(1, 214, 325, 300, 86);
    layoutLabel(1, -1, layoutText(L"Receiver LED", L"接收器灯效"), 225, 328, 96, 12);
    layoutCombo(1, 216, 325, 325, 86);
    layoutLabel(1, -1, layoutText(L"High-DPI smooth", L"高 DPI 平滑"), 225, 353, 96, 12);
    layoutCombo(1, 221, 325, 350, 86);
}

static void layoutButtons(void)
{
    layoutControl(2, -1, L"BUTTON", layoutText(L"Click test", L"点击测试"),
        BS_GROUPBOX, 0, 25, 118, 393, 152);
    layoutButton(2, 500, layoutText(L"Click to test", L"单击测试"), 42, 143, 359, 48);
    layoutLabel(2, 501, L"", 42, 200, 359, 37);
    layoutButton(2, 502, layoutText(L"Clear", L"清零"), 344, 244, 57, 15);
    layoutControl(2, -1, L"BUTTON", layoutText(L"Report timing", L"主机回报间隔"), BS_GROUPBOX, 0, 25, 278, 393, 99);
    layoutButton(2, 503, layoutText(L"Start", L"开始测速"), 42, 299, 67, 16);
    layoutButton(2, 504, layoutText(L"Stop", L"停止"), 116, 299, 60, 16);
    layoutLabel(2, 505, L"", 42, 326, 350, 38);
}

static void layoutMapping(void)
{
    layoutLabel(3, -1, layoutText(L"Button layer", L"按键层"), 26, 123, 64, 12);
    layoutCombo(3, 510, 94, 120, 150);
    layoutButton(3, 512, layoutText(L"Compare layers", L"比较两层"), 310, 119, 104, 16);
    layoutControl(3, 511, L"LISTBOX", L"", WS_TABSTOP | WS_VSCROLL |
        LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | LBS_USETABSTOPS, WS_EX_CLIENTEDGE,
        26, 149, 388, 175);
    layoutLabel(3, -1, layoutText(L"Copy action from", L"复制动作来源"), 26, 340, 100, 12);
    layoutCombo(3, 513, 130, 337, 135);
    layoutLabel(3, -1, layoutText(L"Select a destination in the list. Current session only.", L"在列表中选择目标按键。仅应用到当前会话。"), 26, 365, 380, 12);
}

static void layoutWiredSync(void)
{
    layoutControl(4, -1, L"BUTTON", layoutText(L"Wired USB SOF Late-Read (0B:86)", L"有线 USB SOF 晚读同步 (0B:86)"),
        BS_GROUPBOX, 0, 25, 118, 393, 258);
    layoutLabel(4, 620, L"", 40, 144, 362, 16);
    layoutButton(4, 621, layoutText(L"Enable Wired Late-Read", L"开启有线晚读"), 40, 172, 152, 22);
    layoutButton(4, 622, layoutText(L"Reset Counters", L"重置计数"), 200, 172, 96, 22);
    layoutButton(4, 623, layoutText(L"Refresh", L"刷新遥测"), 304, 172, 96, 22);
    layoutLabel(4, 624, L"", 40, 208, 362, 152);
}

void showPage(int page)
{
    int i;
    if (page < 0 || page > 4) return;
    SendMessageW(ui(100), LAYOUT_TAB_SET_SELECTION, page, 0);
    for (i = 0; i < layoutCount; ++i)
        ShowWindow(layoutItems[i].handle,
            layoutItems[i].page < 0 || layoutItems[i].page == page ? SW_SHOW : SW_HIDE);
    InvalidateRect(layoutRoot, NULL, TRUE);
}

void destroyLayout(void)
{
    if (layoutFont) {
        DeleteObject(layoutFont);
        layoutFont = NULL;
    }
    layoutCount = 0;
}

void buildLayout(HWND root, int chinese)
{
    int i;
    HWND tab;
    LayoutTabItemW item;
    LPCWSTR en[] = {L"Basic", L"Advanced Sensor", L"Buttons", L"Button Mapping", L"Wired Sync"};
    LPCWSTR zh[] = {L"基础设置", L"高级传感器", L"按键", L"按键映射", L"有线晚读"};
    for (i = layoutCount - 1; i >= 0; --i)
        if (IsWindow(layoutItems[i].handle)) DestroyWindow(layoutItems[i].handle);
    layoutCount = 0;
    layoutRoot = root;
    layoutChinese = chinese;
    layoutScale = layoutDpi();
    if (layoutFont) DeleteObject(layoutFont);
    layoutFont = CreateFontW(-MulDiv(8, layoutScale, 72), 0, 0, 0, FW_NORMAL,
        FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        DEFAULT_QUALITY, DEFAULT_PITCH, chinese ? L"Microsoft YaHei UI" : L"MS Shell Dlg");
    layoutHeader();
    tab = layoutControl(-1, 100, L"SysTabControl32", L"", WS_TABSTOP | WS_CLIPSIBLINGS,
        0, 12, 88, 420, 307);
    ZeroMemory(&item, sizeof(item));
    item.mask = LAYOUT_TAB_TEXT;
    for (i = 0; i < 5; ++i) {
        item.text = (LPWSTR)layoutText(en[i], zh[i]);
        SendMessageW(tab, LAYOUT_TAB_INSERT_W, i, (LPARAM)&item);
    }
    /* The native tab body is a sibling of the page controls; keep it underneath. */
    SetWindowPos(tab, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE);
    layoutBasic();
    layoutAdvanced();
    layoutButtons();
    layoutMapping();
    layoutWiredSync();
    layoutControl(-1, 105, L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, 0, 14, 398, 270, 13);
    layoutControl(-1, 111, L"STATIC", L"", SS_RIGHT | SS_NOPREFIX, 0, 288, 398, 144, 13);
    layoutButton(-1, 108, layoutText(L"Export…", L"导出…"), 14, 414, 55, 16);
    layoutButton(-1, 109, layoutText(L"Import…", L"导入…"), 75, 414, 55, 16);
    layoutButton(-1, 106, layoutText(L"APPLY", L"应用"), 368, 414, 54, 16);
    /* Creating further siblings can move the tab back in front. */
    SetWindowPos(tab, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE);
    showPage(0);
}
