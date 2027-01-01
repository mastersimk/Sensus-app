/* shell.h - what main.cpp and shell.cpp share. */
#pragma once
#include "view.h"
#include <ihu/ihu.h>

class ViewShell;

bool shell_plain();
ViewShell *shell_start(QQuickView *view);          /* before the QML is loaded */
void shell_qml_loaded(ViewShell *shell);           /* after it */
ViewShell *shell_current();

/* what the page shows: the position, the sign, the numbers on the screen */
void shell_set_status(const char *text);
void shell_set_where(const char *text);            /* "55.755800 N  37.617300 E" */
void shell_set_speed(const char *text);            /* "42 km/h" */
void shell_set_sign(const char *text);             /* what the ADAS message says, as text */
void shell_set_adas(const char *text);             /* raw ADAS line(s): type + bytes */
void shell_set_counts(int fixes, int sats);
