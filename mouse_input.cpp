#include "mouse_input.h"
#include <windows.h>
#include "interception.h"

static InterceptionContext ctx = nullptr;

// Interception baþlat (ilk kullanýmda)
static void ensureContext() {
    if (!ctx) {
        ctx = interception_create_context();
        interception_set_filter(ctx, interception_is_mouse, INTERCEPTION_FILTER_MOUSE_ALL);
    }
}

void moveMouseTo(int x, int y) {
    // Windows API ile imleci taþý (ekranda gözükür)
    SetCursorPos(x, y);

    // Oyun algýlasýn diye küçük relative hareket gönder
    ensureContext();
    for (int device = 1; device <= INTERCEPTION_MAX_MOUSE; ++device) {
        if (!interception_is_mouse(device)) continue;

        InterceptionMouseStroke stroke{};
        stroke.flags = INTERCEPTION_MOUSE_MOVE_RELATIVE;
        stroke.state = 0;

        // Küçük ileri
        stroke.x = 1; stroke.y = 1;
        interception_send(ctx, device, (InterceptionStroke*)&stroke, 1);

        // Geri
        stroke.x = -1; stroke.y = -1;
        interception_send(ctx, device, (InterceptionStroke*)&stroke, 1);
    }
}

void leftClick() {
    ensureContext();

    for (int device = 1; device <= INTERCEPTION_MAX_MOUSE; ++device) {
        if (!interception_is_mouse(device)) continue;

        InterceptionMouseStroke s{};
        s.flags = 0; s.x = s.y = 0; s.rolling = 0; s.information = 0;

        // Down
        s.state = INTERCEPTION_MOUSE_LEFT_BUTTON_DOWN;
        interception_send(ctx, device, (InterceptionStroke*)&s, 1);
        Sleep(50);

        // Up
        s.state = INTERCEPTION_MOUSE_LEFT_BUTTON_UP;
        interception_send(ctx, device, (InterceptionStroke*)&s, 1);
    }
}
