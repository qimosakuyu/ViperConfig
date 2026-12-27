/* Dynamic sensitivity curve preview & 5-node interactive GDI canvas (Win32 native, zero deps). */

#define CURVE_NODE_COUNT 5
#define CURVE_Y_MIN 0.25f
#define CURVE_Y_MAX 3.00f

static const int curveNodeX[CURVE_NODE_COUNT] = {0, 25, 60, 120, 249};

/* Dev2 Flash Mode 1 (Natural, 0x28910) 26-point samples at 0, 10, ..., 240, 249 */
static const float curveNatural26[26] = {
    1.091f, 1.445f, 1.493f, 1.499f, 1.500f, 1.500f, 1.500f, 1.500f, 1.500f, 1.500f,
    1.500f, 1.500f, 1.500f, 1.500f, 1.500f, 1.500f, 1.500f, 1.500f, 1.500f, 1.500f,
    1.500f, 1.500f, 1.500f, 1.500f, 1.500f, 1.500f
};

/* Dev2 Flash Mode 2 (Jump, 0x28EEE) first 30 points (x >= 30 is 1.500f) */
static const float curveJump30[30] = {
    1.000f, 1.000f, 1.000f, 1.000f, 1.000f, 1.000f, 1.001f, 1.001f, 1.003f, 1.007f,
    1.017f, 1.037f, 1.079f, 1.151f, 1.250f, 1.349f, 1.421f, 1.463f, 1.483f, 1.493f,
    1.497f, 1.499f, 1.499f, 1.500f, 1.500f, 1.500f, 1.500f, 1.500f, 1.500f, 1.500f
};

static int curveDragNode = -1, curveDragStartY = 0, curveDragMoved = 0;
static int curveClassRegistered = 0;

static float clampCurveEditY(float y) {
    if (!(y == y)) return 1.0f;
    if (y < CURVE_Y_MIN) return CURVE_Y_MIN;
    if (y > CURVE_Y_MAX) return CURVE_Y_MAX;
    return y;
}

static float clampCurvePlotY(float y) {
    if (!(y == y)) return 1.0f;
    if (y < 0.10f) return 0.10f;
    if (y > 5.00f) return 5.00f;
    return y;
}

static float snapCurveEditY(float y) {
    int step = (int)(clampCurveEditY(y) * 20.0f + 0.5f);
    return (float)step * 0.05f;
}

static void curveEvalFromNodes(const float nodes[CURVE_NODE_COUNT], float out[CURVE_POINTS]) {
    int seg, x;
    for (seg = 0; seg < CURVE_NODE_COUNT - 1; seg++) {
        int x0 = curveNodeX[seg], x1 = curveNodeX[seg + 1];
        float y0 = clampCurveEditY(nodes[seg]), y1 = clampCurveEditY(nodes[seg + 1]);
        for (x = x0; x <= x1; x++) {
            float t = (x1 > x0) ? (float)(x - x0) / (float)(x1 - x0) : 0.0f;
            out[x] = clampCurveEditY(y0 + (y1 - y0) * t);
        }
    }
}

static void curveNodesFromTable(const float tbl[CURVE_POINTS], float nodes[CURVE_NODE_COUNT]) {
    int i;
    for (i = 0; i < CURVE_NODE_COUNT; i++) {
        nodes[i] = clampCurveEditY(tbl[curveNodeX[i]]);
    }
}

static int customCurveAvailable(void) {
    return online && state.customCurveOK;
}

static float curvePresetAt(int mode, int x) {
    if (x < 0) x = 0;
    if (x >= CURVE_POINTS) x = CURVE_POINTS - 1;
    if (mode == 0) { /* Classic: linear 1.005 -> 1.500 at x=99 */
        float v = 1.005f + 0.005f * (float)x;
        return v > 1.500f ? 1.500f : v;
    }
    if (mode == 1) { /* Natural: 26-sample interpolation */
        int seg = x / 10;
        if (seg >= 25) return curveNatural26[25];
        {
            int x0 = seg * 10, x1 = (seg == 24) ? 249 : (seg + 1) * 10;
            float t = (float)(x - x0) / (float)(x1 - x0);
            return curveNatural26[seg] + (curveNatural26[seg + 1] - curveNatural26[seg]) * t;
        }
    }
    if (mode == 2) { /* Jump: exact S-curve */
        return x < 30 ? curveJump30[x] : 1.500f;
    }
    return clampCurvePlotY(pendingCurve[x]);
}

static void curvePlotRect(HWND w, RECT *rc) {
    RECT cl;
    GetClientRect(w, &cl);
    rc->left = cl.left + 28;
    rc->right = cl.right - 8;
    rc->top = cl.top + 8;
    rc->bottom = cl.bottom - 18;
    if (rc->right <= rc->left + 10) rc->right = rc->left + 10;
    if (rc->bottom <= rc->top + 10) rc->bottom = rc->top + 10;
}

static int curveXToPx(const RECT *pr, int x) {
    return pr->left + (x * (pr->right - pr->left)) / (CURVE_POINTS - 1);
}

static int curveYToPx(const RECT *pr, float y) {
    float norm = (clampCurvePlotY(y) - CURVE_Y_MIN) / (CURVE_Y_MAX - CURVE_Y_MIN);
    if (norm < 0.0f) norm = 0.0f;
    if (norm > 1.0f) norm = 1.0f;
    return pr->bottom - (int)(norm * (float)(pr->bottom - pr->top) + 0.5f);
}

static float curvePxToY(const RECT *pr, int py) {
    float norm = (float)(pr->bottom - py) / (float)(pr->bottom - pr->top);
    if (norm < 0.0f) norm = 0.0f;
    if (norm > 1.0f) norm = 1.0f;
    return snapCurveEditY(CURVE_Y_MIN + norm * (CURVE_Y_MAX - CURVE_Y_MIN));
}

static int currentCurveMode(void) {
    int m = choice(212);
    if (m < 0 || m > 3) m = (state.valid[11] && state.value[11] >= 0 && state.value[11] <= 3) ? state.value[11] : 0;
    return m;
}

static void redrawCurveCanvas(void) {
    HWND c = ui(217);
    if (c && IsWindow(c)) InvalidateRect(c, NULL, FALSE);
}

static void syncCurveControlsForMode(void) {
    int m = currentCurveMode();
    int canEditThresh = online && state.threshOK[m];
    int canEditCurve = (m == 3) && customCurveAvailable();
    if (!canEditCurve && curveDragNode >= 0) {
        curveDragNode = -1;
        if (GetCapture() == ui(217)) ReleaseCapture();
    }
    rendering = 1;
    EnableWindow(ui(218), canEditThresh);
    EnableWindow(ui(219), canEditCurve);
    if (canEditThresh) integerText(218, pendingThresh[m]);
    else SetWindowTextW(ui(218), L"");
    rendering = 0;
    redrawCurveCanvas();
}

static LRESULT CALLBACK curveCanvasProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_LBUTTONDOWN: {
        int m = currentCurveMode();
        if (m == 3 && customCurveAvailable()) {
            RECT pr;
            int mx = (short)LOWORD(lp), my = (short)HIWORD(lp), i, best = -1, bestD2 = 169;
            curvePlotRect(w, &pr);
            for (i = 0; i < CURVE_NODE_COUNT; i++) {
                int dx = curveXToPx(&pr, curveNodeX[i]) - mx;
                int dy = curveYToPx(&pr, pendingNodes[i]) - my;
                int d2 = dx * dx + dy * dy;
                if (d2 <= bestD2) { bestD2 = d2; best = i; }
            }
            if (best >= 0) {
                curveDragNode = best;
                curveDragStartY = my;
                curveDragMoved = 0;
                SetCapture(w);
                InvalidateRect(w, NULL, FALSE);
            }
        }
        return 0;
    }
    case WM_MOUSEMOVE:
        if (curveDragNode >= 0 && (wp & MK_LBUTTON)) {
            RECT pr;
            int my = (short)HIWORD(lp);
            if (!curveDragMoved && my == curveDragStartY) return 0;
            curveDragMoved = 1;
            curvePlotRect(w, &pr);
            pendingNodes[curveDragNode] = curvePxToY(&pr, my);
            curveEvalFromNodes(pendingNodes, pendingCurve);
            curveDirty = 1;
            inputsChanged();
            InvalidateRect(w, NULL, FALSE);
        }
        return 0;
    case WM_LBUTTONUP:
    case WM_CAPTURECHANGED:
        if (curveDragNode >= 0) {
            curveDragNode = -1;
            curveDragMoved = 0;
            if (GetCapture() == w) ReleaseCapture();
            InvalidateRect(w, NULL, FALSE);
        }
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        /* GDI pairing audit (P2): bg brush is used only with FillRect (never
           selected, safe to DeleteObject directly); grid/base/th/line pens are
           all restored via oldPen before deletion; nodePen/nodeBr/actBr are
           deselected (linePen re-selected) before deletion; oldFont is
           restored. Every creation below has exactly one deletion on this
           single exit path — zero leaks by construction. */
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(w, &ps);
        RECT cl, pr;
        int m = currentCurveMode(), th = (m >= 0 && m <= 3 && state.threshOK[m]) ? pendingThresh[m] : 0;
        int i, curveReady = (m != 3) || !online || customCurveAvailable();
        int savedDc = SaveDC(dc);
        HBRUSH bg = CreateSolidBrush(online ? RGB(252, 253, 255) : RGB(240, 240, 240));
        HPEN gridPen = CreatePen(PS_SOLID, 1, RGB(224, 229, 236));
        HPEN basePen = CreatePen(PS_DOT, 1, RGB(150, 160, 175));
        HPEN thPen = CreatePen(PS_SOLID, 1, RGB(220, 110, 30));
        HPEN linePen = CreatePen(PS_SOLID, 2, (online && curveReady) ? RGB(24, 112, 214) : RGB(150, 150, 150));
        HPEN oldPen;
        HFONT oldFont;
        static const float yTicks[4] = {0.5f, 1.0f, 2.0f, 3.0f};
        static const wchar_t *yLabels[4] = {L"0.5x", L"1.0x", L"2.0x", L"3.0x"};

        GetClientRect(w, &cl);
        FillRect(dc, &cl, bg);
        curvePlotRect(w, &pr);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(90, 98, 110));
        oldFont = SelectObject(dc, layoutFont ? layoutFont : GetStockObject(DEFAULT_GUI_FONT));
        oldPen = SelectObject(dc, gridPen);

        Rectangle(dc, pr.left, pr.top, pr.right + 1, pr.bottom + 1);
        for (i = 0; i < 4; i++) {
            int py = curveYToPx(&pr, yTicks[i]);
            RECT lr = {cl.left + 2, py - 6, pr.left - 3, py + 7};
            SelectObject(dc, i == 1 ? basePen : gridPen);
            MoveToEx(dc, pr.left + 1, py, NULL);
            LineTo(dc, pr.right, py);
            DrawTextW(dc, yLabels[i], -1, &lr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        }
        SelectObject(dc, gridPen);
        for (i = 60; i <= 180; i += 60) {
            int px = curveXToPx(&pr, i);
            MoveToEx(dc, px, pr.top + 1, NULL);
            LineTo(dc, px, pr.bottom);
        }
        if (th > 0 && th < CURVE_POINTS) {
            int tx = curveXToPx(&pr, th);
            SelectObject(dc, thPen);
            MoveToEx(dc, tx, pr.top + 1, NULL);
            LineTo(dc, tx, pr.bottom);
        }
        if (curveReady) {
            SelectObject(dc, linePen);
            for (i = 0; i < CURVE_POINTS; i++) {
                float y = (i < th) ? 1.0f : curvePresetAt(m, i);
                int px = curveXToPx(&pr, i), py = curveYToPx(&pr, y);
                if (i == 0) MoveToEx(dc, px, py, NULL);
                else LineTo(dc, px, py);
            }
            if (m == 3 && customCurveAvailable()) {
                HBRUSH nodeBr = CreateSolidBrush(RGB(24, 112, 214));
                HBRUSH actBr = CreateSolidBrush(RGB(220, 72, 42));
                HPEN nodePen = CreatePen(PS_SOLID, 1, RGB(255, 255, 255));
                SelectObject(dc, nodePen);
                for (i = 0; i < CURVE_NODE_COUNT; i++) {
                    int px = curveXToPx(&pr, curveNodeX[i]);
                    int py = curveYToPx(&pr, pendingNodes[i]);
                    int r = (i == curveDragNode) ? 5 : 4;
                    HBRUSH oldB = SelectObject(dc, i == curveDragNode ? actBr : nodeBr);
                    Ellipse(dc, px - r, py - r, px + r + 1, py + r + 1);
                    SelectObject(dc, oldB);
                }
                SelectObject(dc, linePen);
                if (nodePen) DeleteObject(nodePen);
                if (nodeBr) DeleteObject(nodeBr);
                if (actBr) DeleteObject(actBr);
            }
        }
        {
            wchar_t tip[64];
            RECT fr = {pr.left, pr.bottom + 2, pr.right, cl.bottom - 1};
            if (!curveReady) {
                lstrcpynW(tip, tr(L"Curve unread; click Refresh", L"曲线未读取，请刷新"), 64);
            } else if (curveDragNode >= 0) {
                int y100 = (int)(pendingNodes[curveDragNode] * 100.0f + 0.5f);
                formatArray(tip, L"v=%d  %d.%02dx", curveNodeX[curveDragNode], y100 / 100, y100 % 100);
            } else if (m == 3 && online) {
                lstrcpynW(tip, tr(L"Drag 5 nodes (0.25x-3.00x)", L"拖动 5 个控制点调节曲线"), 64);
            } else {
                lstrcpynW(tip, tr(L"Speed 0-249 (read-only preset)", L"速度 0-249（内置只读预设）"), 64);
            }
            DrawTextW(dc, tip, -1, &fr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        }
        SelectObject(dc, oldPen);
        SelectObject(dc, oldFont);
        if (savedDc) RestoreDC(dc, savedDc);
        if (bg) DeleteObject(bg);
        if (gridPen) DeleteObject(gridPen);
        if (basePen) DeleteObject(basePen);
        if (thPen) DeleteObject(thPen);
        if (linePen) DeleteObject(linePen);
        EndPaint(w, &ps);
        return 0;
    }
    }
    return DefWindowProcW(w, msg, wp, lp);
}

static void registerCurveCanvas(void) {
    WNDCLASSW wc = {0};
    if (curveClassRegistered) return;
    wc.lpfnWndProc = curveCanvasProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)32512);
    wc.lpszClassName = L"ViperCurveCanvas";
    if (RegisterClassW(&wc) || GetLastError() == 1410 /* ERROR_CLASS_ALREADY_EXISTS */) {
        curveClassRegistered = 1;
    }
}
