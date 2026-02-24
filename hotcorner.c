/*
 * hotcorner - Hot corner daemon for macOS
 *
 * Freezes the cursor at the top-left corner of the main display and
 * triggers Mission Control after a short dwell, providing GNOME-like
 * hot corner behavior that works with multi-monitor setups.
 *
 * Build:  make
 * Install: make install
 * Requires Accessibility permissions (System Settings > Privacy & Security > Accessibility).
 */

#include <ApplicationServices/ApplicationServices.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

/* Configuration */
#define HOT_ZONE_PX    5      /* pixels from corner to activate */
#define DWELL_SECONDS  0.05   /* seconds cursor must stay to trigger */

/* Global state */
static CFMachPortRef event_tap = NULL;
static CFRunLoopSourceRef run_loop_source = NULL;
static CFRunLoopTimerRef dwell_timer = NULL;
static bool in_hot_zone = false;
static bool needs_exit = false;  /* must leave corner before re-triggering */

static void cancel_dwell_timer(void) {
    if (dwell_timer) {
        CFRunLoopTimerInvalidate(dwell_timer);
        CFRelease(dwell_timer);
        dwell_timer = NULL;
    }
}

static void trigger_mission_control(void) {
    /*
     * Launch Mission Control directly. Synthetic key events (Ctrl+Up)
     * are ignored by macOS for system shortcuts, so we invoke the app.
     */
    pid_t pid = fork();
    if (pid == 0) {
        execl("/usr/bin/open", "open", "-a", "Mission Control", (char *)NULL);
        _exit(1);
    }

    needs_exit = true;
    fprintf(stderr, "hotcorner: Mission Control triggered\n");
}

static void dwell_timer_fired(CFRunLoopTimerRef timer, void *info) {
    (void)timer;
    (void)info;
    cancel_dwell_timer();
    if (in_hot_zone) {
        in_hot_zone = false;
        trigger_mission_control();
    }
}

static void start_dwell_timer(void) {
    cancel_dwell_timer();

    CFAbsoluteTime fire_time = CFAbsoluteTimeGetCurrent() + DWELL_SECONDS;
    dwell_timer = CFRunLoopTimerCreate(
        kCFAllocatorDefault,
        fire_time,
        0,       /* non-repeating */
        0, 0,
        dwell_timer_fired,
        NULL
    );
    CFRunLoopAddTimer(CFRunLoopGetCurrent(), dwell_timer, kCFRunLoopCommonModes);
}

static CGEventRef event_callback(
    CGEventTapProxy proxy,
    CGEventType type,
    CGEventRef event,
    void *user_info
) {
    (void)proxy;
    (void)user_info;

    /* If the tap is disabled by the system (e.g. timeout), re-enable it */
    if (type == kCGEventTapDisabledByTimeout || type == kCGEventTapDisabledByUserInput) {
        CGEventTapEnable(event_tap, true);
        return event;
    }

    CGPoint cursor = CGEventGetLocation(event);

    /* Get main display bounds */
    CGRect main_bounds = CGDisplayBounds(CGMainDisplayID());
    double left = main_bounds.origin.x;
    double top  = main_bounds.origin.y;

    bool cursor_in_zone = (cursor.x >= left && cursor.x < left + HOT_ZONE_PX &&
                           cursor.y >= top  && cursor.y < top  + HOT_ZONE_PX);

    if (cursor_in_zone) {
        if (!needs_exit) {
            /* Clamp cursor to the corner only while dwelling */
            CGPoint corner = { left, top };
            CGWarpMouseCursorPosition(corner);
            CGEventSetLocation(event, corner);

            if (!in_hot_zone) {
                in_hot_zone = true;
                start_dwell_timer();
            }
        }
    } else {
        if (in_hot_zone) {
            in_hot_zone = false;
            cancel_dwell_timer();
        }
        needs_exit = false;
    }

    return event;
}

static void cleanup(void) {
    cancel_dwell_timer();
    if (event_tap) {
        CGEventTapEnable(event_tap, false);
        CFMachPortInvalidate(event_tap);
        CFRelease(event_tap);
        event_tap = NULL;
    }
    if (run_loop_source) {
        CFRelease(run_loop_source);
        run_loop_source = NULL;
    }
}

static void signal_handler(int sig) {
    (void)sig;
    fprintf(stderr, "\nhotcorner: shutting down\n");
    cleanup();
    exit(0);
}

int main(void) {
    /* Check accessibility permissions */
    if (!AXIsProcessTrusted()) {
        fprintf(stderr,
            "hotcorner: Accessibility access is required.\n"
            "  Grant permission in System Settings > Privacy & Security > Accessibility,\n"
            "  then re-run this program.\n"
        );

        /* Prompt the system dialog */
        const void *keys[]   = { kAXTrustedCheckOptionPrompt };
        const void *values[] = { kCFBooleanTrue };
        CFDictionaryRef options = CFDictionaryCreate(
            kCFAllocatorDefault, keys, values, 1,
            &kCFTypeDictionaryKeyCallBacks,
            &kCFTypeDictionaryValueCallBacks
        );
        AXIsProcessTrustedWithOptions(options);
        CFRelease(options);

        return 1;
    }

    /* Install signal handlers for clean shutdown */
    signal(SIGINT,  signal_handler);
    signal(SIGTERM, signal_handler);

    /* Create the event tap */
    CGEventMask mask = (1 << kCGEventMouseMoved) |
                       (1 << kCGEventLeftMouseDragged) |
                       (1 << kCGEventRightMouseDragged) |
                       (1 << kCGEventOtherMouseDragged);
    event_tap = CGEventTapCreate(
        kCGHIDEventTap,
        kCGHeadInsertEventTap,
        kCGEventTapOptionDefault,  /* active tap — can modify events */
        mask,
        event_callback,
        NULL
    );

    if (!event_tap) {
        fprintf(stderr, "hotcorner: failed to create event tap (check Accessibility permissions)\n");
        return 1;
    }

    run_loop_source = CFMachPortCreateRunLoopSource(kCFAllocatorDefault, event_tap, 0);
    CFRunLoopAddSource(CFRunLoopGetCurrent(), run_loop_source, kCFRunLoopCommonModes);
    CGEventTapEnable(event_tap, true);

    fprintf(stderr,
        "hotcorner: running (hot zone: %dpx, dwell: %.2fs)\n",
        HOT_ZONE_PX, DWELL_SECONDS
    );

    CFRunLoopRun();

    cleanup();
    return 0;
}
