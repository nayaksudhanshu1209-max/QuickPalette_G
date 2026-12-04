void show() {
        input_text.clear();
        active_chip.reset();
        results.clear();
        selected_idx = 0;
        current_ghost.clear();
        current_height = (float)config->header_height;
        target_height = (float)config->header_height;
        current_alpha = config->animations ? 0.0f : (float)config->opacity;

        int sx = GetSystemMetrics(SM_CXSCREEN);
        int sy = GetSystemMetrics(SM_CYSCREEN);
        int x = (sx - config->win_width) / 2;
        int y = (sy * config->y_offset_percent) / 100;

        // 1. Set alpha, position, size, and rounded corners WHILE STILL HIDDEN
        SetLayeredWindowAttributes(hwnd, 0, (BYTE)current_alpha, LWA_ALPHA);
        SetWindowPos(hwnd, HWND_TOPMOST, x, y, config->win_width, config->header_height,
            SWP_NOACTIVATE | SWP_HIDEWINDOW);
        ShellUtils::applyRoundedRegion(hwnd, config->win_width, config->header_height, config->corner_radius);

        // 2. Show once and force an immediate clean paint before focus
        is_visible = true;
        caret_visible = true;
        ShowWindow(hwnd, SW_SHOW);
        UpdateWindow(hwnd);
        SetForegroundWindow(hwnd);
        SetFocus(hwnd);

        SetTimer(hwnd, TIMER_ANIM, 16, nullptr);
        SetTimer(hwnd, TIMER_CARET, 530, nullptr);
    }
