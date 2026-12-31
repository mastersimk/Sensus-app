/* view.h - what the C++ files of the example share */
#pragma once
#include "qt_min.h"
#include "util.h"

/* the log, as in CarPlay Core: our app writes its own lines with fmt() from util.h */
extern "C" void fm_log(int level, const char *f, ...);
extern "C" void fm_log_share(void);                 /* also write to \HDD3\homebrew\logs\fmplayRadio\view.log */
#define LOG(...)  fm_log(1, __VA_ARGS__)
#define LOGD(...) fm_log(2, __VA_ARGS__)
#define LOGE(...) fm_log(0, __VA_ARGS__)

extern "C" wchar_t g_base[260];                      /* the app's folder on the unit, "...\0x000000DC\" */
extern "C" wchar_t g_data[300];                      /* "...\0x000000DC\data\" */

inline void *operator new(unsigned int, void *p) { return p; }

extern const QMetaObject *const qobject_meta_import __asm__("__imp_?staticMetaObject@QObject@@2UQMetaObject@@B");

/* shell.cpp */
class ViewShell;
ViewShell *shell_start(QQuickView *view);            /* before the QML is loaded */
void shell_qml_loaded(ViewShell *shell);             /* after it */
bool shell_plain();                                  /* before the window is made: whether to try it without anti-aliasing */
