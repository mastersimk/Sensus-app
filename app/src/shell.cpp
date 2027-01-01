/* shell.cpp - the app's dealings with the unit's HMI: where on the screen it may draw, and when. Also what goes
 * between the page (qml/) and the rest: the buttons, and how things stand.
 *
 * From SPAppstore, view/shell.cpp, by way of SensusAuto and SensusMirror. The sequence follows sls13n's sensus-sdk.
 *
 * Built with ihu/toolchain.py and no Qt headers, so the object that receives Qt signals has its
 * meta-object written out by hand below (what moc would generate for a class with a signal and seven slots). */
#include "shell.h"
#include "net_permit.h"

ViewShell *g_shell = 0;
static void shell_flush_pending(void);   /* GUI thread: apply what the workers left */
static int u16_to_utf8(const QString *s, char *out, int cap)
{
  const ushort_t *u = s ? s->utf16() : 0;
  int i = 0, o = 0;
  if (!u) { out[0] = 0; return 0; }
  while (u[i] && o < cap - 4) {
    unsigned c = u[i++];
    if (c < 0x80) out[o++] = (char)c;
    else if (c < 0x800) { out[o++] = (char)(0xC0 | (c >> 6)); out[o++] = (char)(0x80 | (c & 0x3F)); }
    else { out[o++] = (char)(0xE0 | (c >> 12)); out[o++] = (char)(0x80 | ((c >> 6) & 0x3F)); out[o++] = (char)(0x80 | (c & 0x3F)); }
  }
  out[o] = 0;
  return o;
}

static void (*on_chose_cb)(const char *key, const char *url) = 0;
static void (*on_stop_cb)(void) = 0;
void shell_set_callbacks(void (*chose)(const char *key, const char *url), void (*stop)(void)) { on_chose_cb = chose; on_stop_cb = stop; }

/* ---- meta-object of ViewShell --------------------------------------------------- */

static const struct {
  QByteArrayData data[8];
  char chars[55];
} shell_strings = {
  { /* offset = where the text starts, counted from its own entry */
    { -1, 9, 0, 8 * 16 - 0 * 16 + 0 },        /* 0 "ViewShell" */
    { -1, 6, 0, 8 * 16 - 1 * 16 + 10 },       /* 1 "onWill" */
    { -1, 0, 0, 8 * 16 - 2 * 16 + 17 },       /* 2 "" */
    { -1, 5, 0, 8 * 16 - 3 * 16 + 18 },       /* 3 "onDid" */
    { -1, 7, 0, 8 * 16 - 4 * 16 + 24 },       /* 4 "onFrame" */
    { -1, 7, 0, 8 * 16 - 5 * 16 + 32 },       /* 5 "onChose" */
    { -1, 6, 0, 8 * 16 - 6 * 16 + 40 },       /* 6 "onStop" */
    { -1, 7, 0, 8 * 16 - 7 * 16 + 47 },       /* 7 "QString" */
  },
  "ViewShell\0onWill\0\0onDid\0onFrame\0onChose\0onStop\0QString"
};

#define QT_QSTRING (0x80000000u | 7u)        /* a type named by a string of the meta-object: index 7 "QString" */

static const unsigned shell_data[] = {
  7,        /* revision */
  0,        /* class name */
  0, 0,     /* class info */
  5, 14,    /* methods: count, offset */
  0, 0,     /* properties */
  0, 0,     /* enums */
  0, 0,     /* constructors */
  0,        /* flags */
  1,        /* signal count; the signal has to be first */
  5, 2, 39, 2, 0x06,        /* onChose(QString, QString): the one signal */
  1, 0, 42, 2, 0x0a,        /* onWill */
  3, 0, 43, 2, 0x0a,        /* onDid */
  4, 0, 44, 2, 0x0a,        /* onFrame */
  6, 0, 45, 2, 0x0a,        /* onStop */
  43, QT_QSTRING, QT_QSTRING,   /* onChose's parameters: void, QString, QString */
  43, 43, 43, 43,           /* return types: void */
  0
};

class ViewShell;
static void shell_static_metacall(QObject *o, QMetaObject::Call c, int id, void **a);
static QMetaObject shell_meta = { { 0 /* QObject's, set at start */, &shell_strings, shell_data, shell_static_metacall, 0, 0 } };

/* ---- the collapsed tile ----------------------------------------------------------- */

/* What the home screen shows while the app's tile is collapsed, or another app is in it, is what the app itself
 * registers: a name and a picture (QIVIBuiltInSystemUI::registerAppDescriptions). The manifest's icons are for the
 * menu. The unit draws the last description over the open app too, so there it has to be empty. (As in sls13n's
 * sensus-capture, MIT licence, whose tile shows both on a car.)
 * The three strings are passed as addresses, and the function called destroys them. Each text has room for 63 bytes. */
typedef void (*register_fn)(void *ui, void *name, void *spoken, void *picture, int slider, unsigned, unsigned, unsigned, int);
static register_fn register_app;
static wchar_t tile_picture[320];

static void put_text(void *at, const wchar_t *s) { new (at) QString(QString::fromWCharArray((const ushort_t *)s, (int)ihu_wcslen(s))); }

static void describe(QIVIBuiltInSystemUI *ui, bool collapsed)
{
  void *text[3];
  if (!register_app) return;
  put_text(&text[0], collapsed ? L"" APP_NAME : L"");
  put_text(&text[1], L"");
  put_text(&text[2], collapsed ? tile_picture : L"");
  register_app(ui, &text[0], &text[1], &text[2], 0, 0, 0, 0, 0);
  LOG("[view] tile: %s", collapsed ? "name and picture given" : "cleared, the app is open");
}

static bool same(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }

/* Without anti-aliasing the unit has much less to draw. All apps so far have it on, so it may be that no window comes up without. Hence the
 * mark data\\plain-try, made when the window is first shown and gone with the first frame: a start that finds it has anti-aliasing on again,
 * and leaves the mark for all that follow. */
static bool plain;
static wchar_t plain_mark[300];
bool shell_plain()
{
  wsprintfW(plain_mark, L"%splain-try", g_data);
  plain = GetFileAttributesW(plain_mark) == 0xFFFFFFFFu;
  LOG("[view] anti-aliasing: %s", plain ? "off" : "on, as nothing was drawn without it");
  return plain;
}

/* ---- the handshake --------------------------------------------------------------- */

class ViewShell : public QObject {
public:
  QQuickView *const view;

  ViewShell(QQuickView *v, QIVIBuiltInSystemUI *ui)
    : QObject(0), view(v), sysui(ui), timer(0), ticks(0), changing(false), allowed(false), loaded(false), frames(0), blank(0), beat(0),
      described(0), beats(0), seen(0), shown(0), last() {}

  const QMetaObject *metaObject() const override { return &shell_meta; }
  void *qt_metacast(const char *name) override { return name && same(name, "ViewShell") ? this : QObject::qt_metacast(name); }
  int qt_metacall(QMetaObject::Call c, int id, void **a) override
  {
    id = QObject::qt_metacall(c, id, a);
    if (id < 0) return id;
    if (c == QMetaObject::InvokeMetaMethod) {
      if (id < 8) shell_static_metacall(this, c, id, a);
      id -= 8;
    }
    return id;
  }

  QObject *root() { return reinterpret_cast<QObject *>(view->rootObject()); }
  void set(const char *name, int v) { if (root()) root()->setProperty(name, QVariant(v)); }
  /* UTF-8 (the catalog's Russian names) -> UTF-16 -> QString; the text can be long (177 stations), so the buffer is sized by the text */
  void setText(const char *name, const char *v)
  {
    if (!root()) return;
    int n = (int)strlen(v);
    ushort_t *w = (ushort_t *)ihu_alloc((unsigned)(n + 1) * (unsigned)sizeof(ushort_t));
    int i = 0, o = 0;
    while (v[i] && o < n) {
      unsigned c = (unsigned char)v[i];
      if (c < 0x80) { w[o++] = (ushort_t)c; i++; }
      else if ((c & 0xE0) == 0xC0 && (unsigned char)v[i+1]) { w[o++] = (ushort_t)(((c & 0x1F) << 6) | ((unsigned char)v[i+1] & 0x3F)); i += 2; }
      else if ((c & 0xF0) == 0xE0 && (unsigned char)v[i+1] && (unsigned char)v[i+2]) { w[o++] = (ushort_t)(((c & 0x0F) << 12) | (((unsigned char)v[i+1] & 0x3F) << 6) | ((unsigned char)v[i+2] & 0x3F)); i += 3; }
      else { w[o++] = (ushort_t)'?'; i++; }
    }
    w[o] = 0;
    QString s = QString::fromWCharArray(w, o);
    ihu_free(w);
    root()->setProperty(name, QVariant(s));
  }
  void setTextA(const char *name, const char *v) { setText(name, v); }
  /* The HMI is about to change this app's place, or the user has begun to swipe to another pane: say "go
   * ahead" and stay on the screen, as Volvo's own apps do. onDid says how it ended. */
  void onWill()
  {
    LOG("[view] notifyWillSetWidgetState");
    changing = true;
    described = 0;                                     /* given anew after every change, as the unit may have shown another app */
    watch();
    sysui->reportWillSetWidgetStateCompleted(QIVIBuiltInSystemUI::PausingResultNoCapture);
  }

  /* the change is done: take the new place and report at once */
  void onDid()
  {
    LOG("[view] notifyDidSetWidgetState");
    changing = false;
    applyLayout();
    sysui->reportDidSetWidgetStateCompleted(QIVIBuiltInSystemUI::DrawingResultFirstDrawCompleted);
    watch();
  }

  /* A picture of the phone has been decoded: reason to draw the window again. In the window's thread. The mark goes first, so that a
   * picture which comes during this gives a signal of its own. */
  void onPicture() {}
  void came() {}
  void onDraw() {}

  /* On the decoder's thread. One signal at a time is on its way: where the window is slower than the phone, it draws the newest picture. */

  void onFrame() { if (!frames++) { LOG("[view] first frame drawn"); if (plain) DeleteFileW(plain_mark); } }

  void onFull()
  {
    LOG("[view] full screen asked for");
    if (sysui) sysui->requestFullScreenView();
  }

  /* the page has chosen a station: hand the key and the url to main.cpp */
  void onChose(void **a)
  {
    if (!a || !a[1] || !a[2]) return;
    char key[128], url[512];
    u16_to_utf8((const QString *)a[1], key, sizeof key);
    u16_to_utf8((const QString *)a[2], url, sizeof url);
    LOG("[view] chose %s", key);
    if (on_chose_cb) on_chose_cb(key, url);
  }

  void onStop() { if (on_stop_cb) on_stop_cb(); }

  /* the QML is there: show the window if the unit already gave the app its place */
  void start()
  {
    loaded = true;
    beat = startTimer(10, Qt::CoarseTimer);
    if (!sysui) {                                      /* no way to ask the unit: just show it */
      last.x = 10; last.y = 56; last.width = 748; last.height = 856; last.layoutState = 4;
      place(last);
      render(true);
      return;
    }
    applyLayout();
    watch();
  }

  /* The window covers the whole screen and stays there; the app moves inside it (qml/main.qml). */
  void applyLayout()
  {
    if (!sysui) return;
    SystemUI_LayoutInfo l = sysui->getWidgetAttribute();
    int now = l.layoutState == 2 ? 1 : 2;
    if (described != now) { described = now; describe(sysui, now == 1); }
    if (changing && l.layoutState != 3 && l.layoutState != 4) return;      /* on its way out: as it is until onDid */
    if (l.x != last.x || l.y != last.y || l.width != last.width || l.height != last.height || l.secondaryY != last.secondaryY || l.layoutState != last.layoutState) {
      last = l;
      LOG("[view] layout x=%d y=%d w=%d h=%d free from %d,%d state=%u", l.x, l.y, l.width, l.height, l.secondaryX, l.secondaryY, l.layoutState);
      place(l);
    }
    render(l.layoutState == 3 || l.layoutState == 4);    /* on the home screen, full screen */
  }

  /* Where the part of the tile begins in which touches are the app's. The unit takes those in the strip above, but shows what is drawn there. */
  static int tile_top(const SystemUI_LayoutInfo &l) { return l.layoutState == 3 && l.secondaryY > l.y && l.secondaryY < l.y + l.height - 100 ? l.secondaryY : l.y; }

  void place(const SystemUI_LayoutInfo &l)
  {
    int top = tile_top(l);
    set("safeX", l.x); set("safeY", l.y); set("safeWidth", l.width); set("safeHeight", l.height); set("freeY", top); set("layoutState", (int)l.layoutState);
    show();
  }

  bool open() { return last.layoutState == 3 || last.layoutState == 4; }

  /* the phone's picture: in its own size in full view; in the tile on the home screen its lower part, as wide as that: there are the dock, and in a
   * map the car and the time of arrival. The iPhone has only one
   * size for each connection, and the car's CarPlay program cannot tell it another one meanwhile */
  void show() { view->quickWindow()->update(); }

protected:
  /* right after a change the unit may not have settled the place yet: ask again for six seconds */
  void timerEvent(QTimerEvent *e) override
  {
    if (e->timerId() == beat) { onBeat(); return; }
    applyLayout();
    /* shown for two seconds and nothing drawn: the window is hidden and shown again, which brought the first frame of SPAppstore's early versions */
    if (allowed && !frames && ++blank % 8 == 0) {
      LOG("[view] no frame drawn yet: the window is shown again");
      view->window()->hide();
      view->window()->show();
      view->window()->requestActivate();
      if (blank < 40) ticks = 24;
    }
    if (--ticks <= 0 && timer) { killTimer(timer); timer = 0; LOG("[view] settled: state %u, %u frames drawn", last.layoutState, frames); }
  }

private:
  /* a hundred times a second: whether what is shown has changed. Five times a second: how things stand. The phone's
   * pictures do not wait for this: see onPicture */
  void onBeat() { permit_tick(); if (beats++ % 20) return; shell_flush_pending(); }

  void watch()
  {
    ticks = 24;
    if (!timer) timer = startTimer(250, Qt::CoarseTimer);
  }

  void render(bool on)
  {
    if (on == allowed || (on && !loaded)) return;
    allowed = on;
    LOG("[view] window %s", on ? "shown" : "hidden");
    if (!on) { view->window()->hide(); return; }
    if (plain && !frames) {
      HANDLE h = CreateFileW(plain_mark, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
      if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    }
    view->window()->show();
    view->window()->requestActivate();
  }

  QIVIBuiltInSystemUI *sysui;
  int timer, ticks;
  bool changing, allowed, loaded;
  unsigned frames, blank;
  int beat;                                            /* the timer of onBeat */
  int described;                                       /* the tile: 0 to be given, 1 name and picture, 2 empty */
  unsigned beats, seen;
  int coming = 0;                                      /* 1: the signal of a new picture is on its way to onPicture */
  int shown;                                           /* the size of the picture that is on the screen, 0: none */
  SystemUI_LayoutInfo last;
};

static void shell_static_metacall(QObject *o, QMetaObject::Call c, int id, void **a)
{
  ViewShell *s = static_cast<ViewShell *>(o);
  if (c != QMetaObject::InvokeMetaMethod) return;
  if (id == 0) s->onChose(a);
  else if (id == 1) s->onWill();
  else if (id == 2) s->onDid();
  else if (id == 3) s->onFrame();
  else if (id == 4) s->onStop();
}

static bool link_signal(QObject *sender, const char *signal, QObject *receiver, const char *slot, const char *what, Qt::ConnectionType how = Qt::AutoConnection)
{
  /* "2" and "1" are what Qt's SIGNAL() and SLOT() macros put in front */
  QMetaObject::Connection c = QObject::connect(sender, signal, receiver, slot, how);
  LOG("[view] connect %s: %s", what, c.d_ptr ? "ok" : "FAILED");
  return c.d_ptr != 0;
}

/* ---- IVIExtension.dll, loaded while running ------------------------------------------ */

struct LateImport { void **slot; const char *name; };
extern "C" LateImport late_IVIExtension[];                /* made by ihu/toolchain.py from qt.imports */

static bool load_ivi()
{
  HANDLE m = LoadLibraryW(L"IVIExtension.dll");
  if (!m) { LOG("[view] IVIExtension.dll cannot be loaded, error %u", GetLastError()); return false; }
  for (LateImport *f = late_IVIExtension; f->slot; f++) {
    wchar_t w[200];
    int i = 0;
    for (; f->name[i] && i < 199; i++) w[i] = (wchar_t)f->name[i];
    w[i] = 0;
    *f->slot = GetProcAddressW(m, w);
    if (!*f->slot) { LOG("[view] IVIExtension.dll has no %s", f->name); return false; }
  }
  register_app = (register_fn)GetProcAddressW(m, L"?registerAppDescriptions@QIVIBuiltInSystemUI@@QAAXVQString@@00W4SliderType@1@III_N@Z");
  if (!register_app) LOG("[view] IVIExtension.dll cannot register a name for the tile");
  wsprintfW(tile_picture, L"%sapp\\tile_icon.png", g_base);
  LOG("[view] IVIExtension.dll loaded");
  return true;
}

/* ---- setting it up ------------------------------------------------------------------- */

ViewShell *shell_start(QQuickView *view)
{
  QIVIBuiltInSystemUI *sysui = load_ivi() ? new (ihu_alloc(1024)) QIVIBuiltInSystemUI() : 0;
  shell_meta.d.superdata = qobject_meta_import;
  ViewShell *shell = new (ihu_alloc(sizeof(ViewShell) + 64)) ViewShell(view, sysui);
  g_shell = shell;
  link_signal(view->object(), "2frameSwapped()", shell, "1onFrame()", "frameSwapped");
  if (sysui) {
    link_signal(sysui->object(), "2notifyWillSetWidgetState()", shell, "1onWill()", "notifyWillSetWidgetState");
    link_signal(sysui->object(), "2notifyDidSetWidgetState()", shell, "1onDid()", "notifyDidSetWidgetState");
    SystemUI_StartUpInfo st = sysui->requestGetStartUpInformation();
    LOG("[view] start-up info: resume=%u category=%u audio=%u", st.isResume, st.appCategory, st.audioPriority);
    sysui->requestSwitchImageOperationOnTile(true);
  }
  return shell;
}

void shell_qml_loaded(ViewShell *shell)
{
  QObject *root = reinterpret_cast<QObject *>(shell->view->rootObject());
  if (root) {
    /* onChose is declared as a signal of this object (the signal has to be first in the meta-object), so the
     * receiver's code is QSIGNAL_CODE ("2"): indexOfSlotRelative would only look at the methods after signalCount */
    link_signal(root, "2stationChosen(QString,QString,QString)", shell, "2onChose(QString,QString)", "stationChosen");
    link_signal(root, "2stopAsked()", shell, "1onStop()", "stopAsked");
  }
  else LOG("[view] the QML did not load");
  shell->start();
}


/* ---- what main.cpp fills into the page ---- */

/* main.cpp calls these from its own threads (fetch_catalog, follow), while QML properties may only be
 * touched on the GUI thread. So here they only copy into a small pending buffer; the GUI thread applies
 * it from its beat timer via shell_flush_pending(). */

static volatile int pend_catalog, pend_status, pend_now, pend_playing;
static char *pend_catalog_text;
static char pend_status_text[256];
static char pend_now_key[128], pend_now_name[128];
static int  pend_playing_val;

void shell_set_catalog(const FmStation *s, int n)
{
  if (!g_shell) return;
  int cap = 64 + n * (FM_KEY_MAX + FM_NAME_MAX + FM_LOGO_MAX + FM_URL_MAX + 8), i = 0, k;
  char *text = (char *)ihu_alloc((unsigned)cap);
  for (k = 0; k < n; k++) {
    const char *parts[4];
    int p;
    parts[0] = s[k].key; parts[1] = s[k].name; parts[2] = s[k].logo;
    parts[3] = s[k].url[0] ? s[k].url : (s[k].url_hi[0] ? s[k].url_hi : s[k].url_low);
    for (p = 0; p < 4; p++) { const char *q = parts[p]; while (*q && i < cap - 2) text[i++] = *q++; if (p < 3) text[i++] = (char)9; }
    text[i++] = (char)10;
  }
  text[i] = 0;
  pend_catalog_text = text;
  pend_catalog = 1;
}

void shell_set_status(const char *t)
{
  if (!g_shell) return;
  int i = 0;
  const char *q = t ? t : "";
  while (*q && i < (int)sizeof pend_status_text - 1) pend_status_text[i++] = *q++;
  pend_status_text[i] = 0;
  pend_status = 1;
}

void shell_set_playing(int on) { if (g_shell) { pend_playing_val = on; pend_playing = 1; } }

void shell_set_now(const char *key, const char *name)
{
  if (!g_shell) return;
  int i = 0;
  for (; key && key[i] && i < (int)sizeof pend_now_key - 1; i++) pend_now_key[i] = key[i];
  pend_now_key[i] = 0;
  i = 0;
  for (; name && name[i] && i < (int)sizeof pend_now_name - 1; i++) pend_now_name[i] = name[i];
  pend_now_name[i] = 0;
  pend_now = 1;
}

/* on the GUI thread: move what the workers left into the page */
static void shell_flush_pending(void)
{
  if (!g_shell) return;
  if (pend_catalog) {
    g_shell->setTextA("catalog", pend_catalog_text ? pend_catalog_text : "");
    if (pend_catalog_text) { ihu_free(pend_catalog_text); pend_catalog_text = 0; }
    g_shell->set("loading", 0);
    pend_catalog = 0;
  }
  if (pend_status)  { g_shell->setTextA("status", pend_status_text); pend_status = 0; }
  if (pend_now)     { g_shell->setTextA("nowKey", pend_now_key); g_shell->setTextA("nowName", pend_now_name); pend_now = 0; }
  if (pend_playing) { g_shell->set("playing", pend_playing_val); pend_playing = 0; }
}

ViewShell *shell_current() { return g_shell; }
