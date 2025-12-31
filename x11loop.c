#include <X11/Xlib.h>
// #include <X11/extensions/XTest.h>
#include <X11/XKBlib.h> // defines XkbStateRec, XkbGetState, XkbUseCoreKbd
#include <X11/keysym.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/select.h>
#include <unistd.h>
#include <xdo.h>

// Forward declarations from wine.c
void linux_PostMessageA(
    void* hwnd, unsigned int msg, uintptr_t wparam, intptr_t lparam);

typedef struct Command {
    int type;
    intptr_t callback;
    intptr_t arg1, arg2;
    struct Command* next;
} Command;

static pthread_mutex_t cmd_lock = PTHREAD_MUTEX_INITIALIZER;
static Command* cmd_head = NULL;
static Command* cmd_tail = NULL;

static int cmd_pipe[2];

#define WM_USER 1024
#define WM_USER_HOTKEY_PRESSED (WM_USER + 1)
#define WM_USER_COMMAND_RESULT (WM_USER + 2)
#define COMMAND_GRAB_KEY 1
#define COMMAND_ENTER_TEXT 2
#define COMMAND_GET_KEY_STATE 3
#define COMMAND_WIN_GET_TITLE 4
#define COMMAND_WIN_GET_LIST 5

static void enqueue_internal(Command* c)
{
    pthread_mutex_lock(&cmd_lock);
    if (cmd_tail) {
        cmd_tail->next = c;
        cmd_tail = c;
    } else {
        cmd_head = cmd_tail = c;
    }
    pthread_mutex_unlock(&cmd_lock);

    uint8_t b = 1;
    write(cmd_pipe[1], &b, 1);
}

void linux_enqueue_command(
    int type, intptr_t callback, intptr_t arg1, intptr_t arg2)
{
    Command* c = (Command*)calloc(1, sizeof(Command));
    if (!c)
        return;
    c->type = type;
    c->callback = callback;
    c->arg1 = arg1;
    c->arg2 = arg2;
    enqueue_internal(c);
}

static Command* dequeue_command(void)
{
    pthread_mutex_lock(&cmd_lock);
    Command* c = cmd_head;
    if (c) {
        cmd_head = c->next;
        if (!cmd_head)
            cmd_tail = NULL;
    }
    pthread_mutex_unlock(&cmd_lock);
    return c;
}

static int key_is_down(char* keys, KeyCode kc)
{
    return (keys[kc >> 3] & (1 << (kc & 7))) != 0;
}

void xdo_enter_text_nomods(
    Display* display, xdo_t* xdo, Window win, const char* text)
{
    // KeySyms we care about (left + right variants)
    KeySym mod_syms[] = {
        XK_Shift_L,
        XK_Shift_R,
        XK_Control_L,
        XK_Control_R,
        XK_Alt_L,
        XK_Alt_R,
        XK_Super_L,
        XK_Super_R,
    };

    char keys_before[32];
    XQueryKeymap(display, keys_before);

    // Build a sequence string of all modifiers that are currently down
    char seq_before[128] = { 0 };
    size_t pos_before = 0;

    for (size_t i = 0; i < sizeof(mod_syms) / sizeof(mod_syms[0]); i++) {
        KeyCode kc = XKeysymToKeycode(display, mod_syms[i]);
        if (key_is_down(keys_before, kc)) {
            const char* name = XKeysymToString(mod_syms[i]);
            if (pos_before > 0)
                seq_before[pos_before++] = '+';
            pos_before += snprintf(seq_before + pos_before,
                sizeof(seq_before) - pos_before, "%s", name);
        }
    }

    // Release any held modifiers
    if (pos_before > 0) {
        xdo_send_keysequence_window_up(xdo, win, seq_before, 0);
        XFlush(display);
        usleep(100000);
    }

    // Type the text
    xdo_enter_text_window(xdo, win, text, 12000);
    XFlush(display);

    // Query the physical keyboard state again
    char keys_after[32];
    XQueryKeymap(display, keys_after);

    // Build a new sequence for modifiers that are *still* physically held
    char seq_after[128] = { 0 };
    size_t pos_after = 0;

    for (size_t i = 0; i < sizeof(mod_syms) / sizeof(mod_syms[0]); i++) {
        KeyCode kc = XKeysymToKeycode(display, mod_syms[i]);
        if (key_is_down(keys_after, kc)) {
            const char* name = XKeysymToString(mod_syms[i]);
            if (pos_after > 0)
                seq_after[pos_after++] = '+';
            pos_after += snprintf(seq_after + pos_after,
                sizeof(seq_after) - pos_after, "%s", name);
        }
    }

    // Restore only those modifiers that are still held
    if (pos_after > 0) {
        xdo_send_keysequence_window_down(xdo, win, seq_after, 0);
        XFlush(display);
    }
}

void post_command_result(void* hwnd, uintptr_t callback, uintptr_t result)
{
    if (!callback) {
        return;
    }

    linux_PostMessageA(hwnd, WM_USER_COMMAND_RESULT, callback, result);
}

uint64_t do_command_grab_key(
    Display* display, char* keyName, unsigned int modifier)
{
    Window rootWindow = XDefaultRootWindow(display);
    KeySym keysym = XStringToKeysym(keyName);
    KeyCode keycode = XKeysymToKeycode(display, keysym);

    XGrabKey(display, keycode, modifier, rootWindow, 1, GrabModeAsync,
        GrabModeAsync);
    modifier = modifier ^ Mod2Mask; // NumLock
    XGrabKey(display, keycode, modifier, rootWindow, 1, GrabModeAsync,
        GrabModeAsync);
    XFlush(display);

    return keycode;
}

uint64_t do_command_enter_text(Display* display, xdo_t* xdo, const char* text)
{
    Window focusedWindow;
    xdo_get_focused_window(xdo, &focusedWindow);
    xdo_enter_text_nomods(display, xdo, focusedWindow, text);
    XFlush(display);

    return 0;
}

uint64_t do_command_get_key_state(Display* display, const char* keyName)
{
    char keys_return[32];
    XQueryKeymap(display, keys_return);

    KeySym keysym = XStringToKeysym(keyName);
    KeyCode keycode = XKeysymToKeycode(display, keysym);

    return keys_return[keycode >> 3] & (1 << (keycode & 7)) != 0;
}

#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <string.h>
#include <stdint.h>
#include <stdio.h>
#include <ctype.h>

// Return codes
#define GWT_SUCCESS           0
#define GWT_ERR_NO_DISPLAY    1
#define GWT_ERR_NO_FOCUS      2
#define GWT_ERR_XQUERY_FAIL   3
#define GWT_ERR_NO_TITLE      4

static Bool get_window_title(Display *dpy, Window win, char *buf, size_t bufsize) {
    if (!dpy || !buf || bufsize == 0)
        return False;

    Atom utf8_string = XInternAtom(dpy, "UTF8_STRING", False);
    Atom net_wm_name = XInternAtom(dpy, "_NET_WM_NAME", False);
    Atom actual_type;
    int actual_format;
    unsigned long nitems, bytes_after;
    unsigned char *prop = NULL;

    // Try _NET_WM_NAME (UTF-8)
    if (XGetWindowProperty(dpy, win, net_wm_name, 0, (~0L), False, utf8_string,
                           &actual_type, &actual_format, &nitems, &bytes_after, &prop) == Success) {
        if (prop && nitems > 0) {
            snprintf(buf, bufsize, "%.*s", (int)nitems, (char *)prop);
            XFree(prop);
            return True;
        }
        if (prop)
            XFree(prop);
    }

    // Fallback: WM_NAME
    char *name = NULL;
    if (XFetchName(dpy, win, &name) && name) {
        strncpy(buf, name, bufsize - 1);
        buf[bufsize - 1] = '\0';
        XFree(name);
        return True;
    }

    return False;
}



typedef struct WinGetTitleArgs {
    char* out_title;
    size_t out_title_size;
    Window window;
} WinGetTitleArgs;

uint64_t do_command_win_get_title(Display *display, WinGetTitleArgs *args) {
    if (!display)
        return GWT_ERR_NO_DISPLAY;

    args->out_title[0] = '\0';

    Window focused;
    int revert;
    if (args->window) {
        focused = args->window;
    } else {
        XGetInputFocus(display, &focused, &revert);
    }

    if (focused == None || focused == PointerRoot)
        return GWT_ERR_NO_FOCUS;

    Window root, parent;
    Window *children = NULL;
    unsigned int nchildren = 0;
    Window current = focused;

    // Climb up the tree until we find a window with a title
    while (True) {
        if (get_window_title(display, current, args->out_title, args->out_title_size))
            return GWT_SUCCESS;

        if (!XQueryTree(display, current, &root, &parent, &children, &nchildren))
            return GWT_ERR_XQUERY_FAIL;

        if (children)
            XFree(children);

        if (parent == root || parent == 0)
            break;

        current = parent;
    }

    return GWT_ERR_NO_TITLE;
}

#define FWT_SUCCESS           0
#define FWT_ERR_NO_DISPLAY    1
#define FWT_ERR_NO_ROOT       2
#define FWT_ERR_NO_CLIENT_LIST 3
#define FWT_ERR_XQUERY_FAIL   4

// Helper: retrieve window title, UTF-8 first, fallback to WM_NAME

// Helper: substring match (case-insensitive optional)
static Bool substring_match(const char *haystack, const char *needle, Bool case_insensitive) {
    if (!haystack || !needle) return False;

    if (!case_insensitive)
        return strstr(haystack, needle) != NULL;

    size_t nlen = strlen(needle);
    if (nlen == 0) return True;

    for (const char *p = haystack; *p; ++p) {
        size_t i = 0;
        while (p[i] && i < nlen &&
               tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i]))
            i++;
        if (i == nlen)
            return True;
    }
    return False;
}

// Main function
uint64_t find_windows_by_title_client_list(Display *dpy, const char *needle, Bool case_insensitive,
                                           Window *out_windows, size_t max_windows, size_t *out_count)
{
    *out_count = 0;

    if (!dpy) return FWT_ERR_NO_DISPLAY;

    Window root = DefaultRootWindow(dpy);
    if (!root) return FWT_ERR_NO_ROOT;

    Atom client_list_atom = XInternAtom(dpy, "_NET_CLIENT_LIST", True);
    if (client_list_atom == None) return FWT_ERR_NO_CLIENT_LIST;

    Atom actual_type;
    int actual_format;
    unsigned long nitems, bytes_after;
    unsigned char *prop = NULL;

    if (XGetWindowProperty(dpy, root, client_list_atom, 0, (~0L), False,
                           XA_WINDOW, &actual_type, &actual_format,
                           &nitems, &bytes_after, &prop) != Success || !prop)
        return FWT_ERR_XQUERY_FAIL;

    Window *windows = (Window *)prop;

    for (unsigned long i = 0; i < nitems; ++i) {
        char title[4096];
        if (!get_window_title(dpy, windows[i], title, sizeof(title)))
            continue;

        if (substring_match(title, needle, case_insensitive)) {
            if (*out_count < max_windows)
                out_windows[*out_count] = windows[i];
            (*out_count)++;
        }
    }

    XFree(prop);
    return FWT_SUCCESS;
}


uint64_t do_command_win_get_list(
    Display *display,
    const char *needle,
    Window* out_windows
) {
    size_t out_count = 0;
    return find_windows_by_title_client_list(
        display, needle, 1, out_windows, 64, &out_count
    );
}



unsigned int linux_x11_thread(void* hwnd)
{
    if (pipe(cmd_pipe) < 0)
        return -1;
    fcntl(cmd_pipe[0], F_SETFL, O_NONBLOCK);
    fcntl(cmd_pipe[1], F_SETFL, O_NONBLOCK);

    Display* display = XOpenDisplay(NULL);
    if (!display) {
        fprintf(stderr, "Failed to open display\\n");
        return -2;
    }
    int xfd = ConnectionNumber(display);

    xdo_t* xdo = xdo_new(NULL);

    while (1) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(xfd, &rfds);
        FD_SET(cmd_pipe[0], &rfds);
        int nfds = (xfd > cmd_pipe[0] ? xfd : cmd_pipe[0]) + 1;

        int r = select(nfds, &rfds, NULL, NULL, NULL);
        if (r < 0) {
            continue;
        }

        if (FD_ISSET(xfd, &rfds)) {
            while (XPending(display) > 0) {
                XEvent ev;
                XNextEvent(display, &ev);
                if (ev.type == KeyPress) {
                    if (!ev.xkey.send_event) {
                        linux_PostMessageA(
                            hwnd, WM_USER_HOTKEY_PRESSED, ev.xkey.keycode, 0);
                    }
                }
            }
        }

        if (FD_ISSET(cmd_pipe[0], &rfds)) {
            uint8_t b;
            while (read(cmd_pipe[0], &b, 1) > 0) { }
            Command* c;
            uint64_t result = 0;
            while (c = dequeue_command()) {
                switch (c->type) {
                case COMMAND_GRAB_KEY:
                    result
                        = do_command_grab_key(display, (char*)c->arg1, c->arg2);
                    break;
                case COMMAND_ENTER_TEXT:
                    result
                        = do_command_enter_text(display, xdo, (char*)c->arg1);
                    break;
                case COMMAND_GET_KEY_STATE:
                    result = do_command_get_key_state(display, (char*)c->arg1);
                    break;
                case COMMAND_WIN_GET_TITLE:
                    result = do_command_win_get_title(
                        display, (WinGetTitleArgs*)c->arg1);
                    break;
                case COMMAND_WIN_GET_LIST:
                    result = do_command_win_get_list(
                        display, (char*)c->arg1, (Window*)c->arg2);
                    break;
                }
                post_command_result(hwnd, c->callback, result);
                free(c);
            }
        }
    }
    XCloseDisplay(display);
    return 0;
}
