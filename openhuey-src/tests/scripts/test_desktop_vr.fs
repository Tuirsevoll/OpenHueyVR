\ The desktop VR test (platform/vr_desktop.c): its option and its word. The session itself needs a
\ window, and a test run has none (--hidden): what a test can check is that the row's field is
\ there, off by default, that it reads back what is written, and that the scripts' word says this
\ run is not the desktop session.
USING: tester engine ;

testing the desktop VR test's field and word
T{ vr-settings vr.desktop-test l@ -> 0 }T
T{ vr-desktop? -> 0 }T
T{ 1 vr-settings vr.desktop-test l! vr-settings vr.desktop-test l@ -> 1 }T
T{ 0 vr-settings vr.desktop-test l! vr-settings vr.desktop-test l@ -> 0 }T

test-summary
