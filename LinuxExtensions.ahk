#Requires AutoHotkey v2.1-
#Include Promise.ahk
#Include StrBuf.ahk

; --- CONSTANTS ---

COMMAND_GRAB_KEY := 1
COMMAND_ENTER_TEXT := 2
COMMAND_GET_KEY_STATE := 3
COMMAND_WIN_GET_TITLE := 4
COMMAND_WIN_GET_LIST := 5
WM_USER := 1024
WM_USER_HOTKEY_PRESSED := WM_USER + 1
WM_USER_COMMAND_RESULT := WM_USER + 2

; --- GLOBALS ---

; List of promises pending to be resolved by the X11 thread
PENDING_PROMISES := Map()

; List of active hotkeys
X_HOTKEYS := Map()

; --- AUTOEXECUTE ---

; Load the DLL that bridges Windows and Linux code
if !DllCall("LoadLibrary", "Str", A_LineFile "\..\wine.dll.so", "Ptr")
    throw Error("Could not load Linux integration")

; Register handler for results of X11 thread commands
OnMessage(WM_USER_COMMAND_RESULT, ResolvePromise)
ResolvePromise(pResolver, result, *) {
    try PENDING_PROMISES.Delete(pResolver)(result)
}

; Start the X11 event loop
if !(thread_handle := X11Start(A_ScriptHwnd))
    throw Error("Failed to start Linux integration thread")

Sleep 500 ; TODO: Wait for X11 loop to start

; Handle XKeyPress events
OnMessage(WM_USER_HOTKEY_PRESSED, XKeyPressed)
XKeyPressed(wParam, lParam, Msg, hWnd) {
    hotkey := X_HOTKEYS.Get(wParam, false)
    if !hotkey
        return
    SetTimer hotkey.callback, -1
}

; --- EXPORTS ---

export Hotkey(keyName, callback?) {
    strippedName := StrLower(LTrim(keyName, "^+!#"))

    mask := 0
    if InStr(keyName, "+")
        mask |= 1<<0 ; ShiftMask
    ; 1<<1 LockMask
    if InStr(keyName, "^")
        mask |= 1<<2 ; ControlMask
    if InStr(keyName, "!")
        mask |= 1<<3 ; Mod1Mask (Alt)
    if InStr(keyName, "#")
        mask |= 1<<6 ; Mod4Mask (Super)

    ; Hotkey data to be mapped to the keycode in X_Hotkeys
    hotkey := {
        astrName: StrBuf(strippedName, "cp0"),
        callback: () => callback(keyName),
    }

    X11EnqueueCommandForResult(
        COMMAND_GRAB_KEY,
        hotkey.astrName,
        mask
    ).then((code) => X_HOTKEYS[code] := hotkey)
}

export Send(text) {
    ; Keep this data until the call completes
    preserve := {
        astrText: StrBuf(text, "UTF-8"),
    }

    X11EnqueueCommandForResult(
        COMMAND_ENTER_TEXT,
        preserve.astrText
    ).then((*) => preserve)
}

export GetKeyState(KeyName) {
    astrText := StrBuf(KeyName, "cp0")
    return X11EnqueueCommandForResult(
        COMMAND_GET_KEY_STATE,
        astrText
    ).await()
}

class WinGetTitleArgs {
    pOutTitle : uptr
    cOutTitle : uptr
    windowId : u64 := 0
}

export WinGetTitle(title := "A", *) {
    x := Buffer(4096, 0)

    args := WinGetTitleArgs()
    args.pOutTitle := x.Ptr
    args.cOutTitle := x.Size

    if IsInteger(title)
        args.windowId := title

    X11EnqueueCommandForResult(
        COMMAND_WIN_GET_TITLE,
        args,
        0
    ).await()

    return StrGet(x, "UTF-8")
}

export WinGetList(title) {
    astrText := StrBuf(title, "UTF-8")
    x := Buffer(64 * 8, 0)
    X11EnqueueCommandForResult(
        COMMAND_WIN_GET_LIST,
        astrText.Ptr,
        x.Ptr
    ).await()
    ids := []
    while A_Index <= 64 && id := NumGet(x, (A_Index - 1) * 8, "UInt")
        ids.Push(id)
    return ids
}

export Print(text) {
    FileAppend text "`n", "*", "UTF-8"
}

export SoOpen(name) => DllCall(
    A_LineFile "\..\wine.dll.so\proxy_open_so",
    "AStr", name,
    "Ptr"
)

export SoCall(hLib, symbol, args*) {
    b := Buffer(A_PtrSize * args.Length)
    for arg in args
        NumPut "Ptr", arg, b, (A_Index - 1) * A_PtrSize
    if r := DllCall(
        A_LineFile "\..\wine.dll.so\proxy_call_so",
        "Ptr", hLib,        ; handle
        "AStr", symbol,     ; symbol
        "Ptr", 0,           ; argtypes
        "Ptr", b,           ; args
        "Int", args.Length, ; arc
        "PtrP", &ret := 0,  ; out_ret
        "Int"
    ) != 0
        throw OSError(r)
    return ret
}

; --- HELPERS ---

X11Start(hwnd) => DllCall(
    A_LineFile "\..\wine.dll.so\start_x11_thread",
    "Ptr", hwnd,
    "Ptr"
)

X11EnqueueCommand(command, callback, arg1, arg2) => DllCall(
    A_LineFile "\..\wine.dll.so\enqueue_command",
    "Int", command, ; My constant for xdo_enter_text_window
    "Ptr", callback,
    "Ptr", arg1,
    "Ptr", arg2,
    "Ptr"
)

X11EnqueueCommandForResult(command, arg1 := 0, arg2 := 0) {
    p := Promise.withResolvers()
    PENDING_PROMISES[ObjPtr(p.resolve)] := p.resolve
    X11EnqueueCommand(command, ObjPtr(p.resolve), arg1, arg2)
    return p.promise
}
