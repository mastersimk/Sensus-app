/* shell.h - what main.cpp and shell.cpp share. */
#pragma once
#include "fmplay.h"
#include "view.h"

class ViewShell;

bool shell_plain();
ViewShell *shell_start(QQuickView *view);          /* before the QML is loaded */
void shell_qml_loaded(ViewShell *shell);           /* after it */
ViewShell *shell_current();

/* the page's properties, filled from the catalog and the player */
void shell_set_catalog(const FmStation *s, int n);
void shell_set_status(const char *text);
void shell_set_playing(int on);
void shell_set_now(const char *key, const char *name);

/* what the page asks for */
void shell_set_callbacks(void (*chose)(const char *key, const char *url), void (*stop)(void));
