#Requires AutoHotkey v2.1-

import * from LinuxExtensions

Persistent

Hotkey "^b", (HotkeyName) {
    static count := 0
    Print ++count
    Send "You pressed " HotkeyName " " count " times 😎`n"
}

Hotkey "!c", (*) {
    A_Clipboard := "Test copy"
    MsgBox "c"
}


Print "Ready"

g := Gui()
g.AddButton "vGetList w512", "Get List"
g.AddEdit "vTitle w512"
g.AddEdit "vOutput w512 r20 Disabled"

g["GetList"].onEvent("Click", (ctrl, info) {
    title := ctrl.gui["Title"].Value
    list := WinGetList(title)
    out := "Found " list.Length " windows`n`n"
    for window in list {
        out .= window ": " WinGetTitle(window) "`n"
    }
    ctrl.gui["Output"].Value := out
})

g.Show

; for window in WinGetList("Vivaldi") {
;     Print "Found ID: " window
;     Print WinGetTitle(window)
; }

; Loop {
;     ; Print "State: " GetKeyState("b")
;     ; Print "Title: " WinGetTitle("A")
;     Sleep 1000
; }

