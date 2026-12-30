/* main.cpp - fmplay Radio: the stations of fmplay.ru on a Volvo Sensus (IHU 3.2) head unit.
 *
 * QtArbiter starts this when the tile is opened. The page (qml\main.qml) shows the logos and the list; this file
 * fetches the catalog over ws2.dll (src/fmplay.c) and holds the copies of the window's parameters.
 *
 * The start-up is SPAppstore's, as in the CarPlay Core example that runs on a car. */
#include "args.h"
#include "view.h"
#include "shell.h"
#include "fmplay.h"
#include "aac_out.h"
#include "net_fw.h"
#include "net_permit.h"
#include "util.h"

void operator delete(void *) noexcept {}                 /* nothing here is ever freed */
void operator delete(void *, unsigned int) noexcept {}

extern "C" { wchar_t g_base[260], g_data[300]; }

static QString qs(const wchar_t *s) { return QString::fromWCharArray((const ushort_t *)s, (int)ihu_wcslen(s)); }
static void on_qt_message(QtMsgType type, const QMessageLogContext &, const QString &text)
{
  LOG("[qt %d] %S", (int)type, (const wchar_t *)text.utf16());
}

static FmStation *g_list;
static int g_count;

static DWORD __stdcall fetch_catalog(void *)
{
  static const char *urls[2] = {
    "http://109.239.133.242/stations_mobile.php",      /* what fmplay.ru/stations_mobile.json answers with */
    "https://fmplay.ru/stations_mobile.json"
  };
  char *body = 0;
  int len = 0, k, err = 0;
  shell_set_status("Loading the stations");
  for (k = 0; k < 2; k++) {
    if (!urls[k][0]) continue;
    LOG("[fmplay] GET %s", urls[k]);
    if (fm_http_get(urls[k], &body, &len, 0)) break;
    { int e = fm_http_err(); if (e != -3) err = e; }
    LOG("[fmplay] no answer from %s", urls[k]);
  }
  if (!body) {
    int e = err;
    char msg[64];
    LOG("[fmplay] сбой каталога, код %d", e);
    if (e == -2) str_copy(msg, "Cannot resolve the catalog address", sizeof msg);
    else if (e == -1) str_copy(msg, "Winsock did not open", sizeof msg);
    else if (e == -4) str_copy(msg, "The server sent nothing", sizeof msg);
    else if (e == -5) str_copy(msg, "The server did not take the request", sizeof msg);
    else if (e == -12) str_copy(msg, "Connect failed without a code", sizeof msg);
    else if (e == 10013) str_copy(msg, "The firewall blocked the connection", sizeof msg);
    else if (e == 10050 || e == 10051 || e == 10065) str_copy(msg, "No route to the catalog server", sizeof msg);
    else if (e == 10060 || e == 10061) str_copy(msg, "The catalog server is not answering", sizeof msg);
    else fmt(msg, sizeof msg, "Catalog error %d", e);
    shell_set_status(msg);
    return 0;
  }
  LOG("[fmplay] catalog: %d bytes", len);
  g_list = (FmStation *)ihu_alloc(sizeof(FmStation) * 400);
  g_count = fm_stations_json(body, len, g_list, 400);
  ihu_free(body);
  LOG("[fmplay] %d stations", g_count);
  shell_set_catalog(g_list, g_count);
  return 0;
}

static const FmStation *find_station(const char *key)
{
  int i;
  for (i = 0; i < g_count; i++) if (str_eq(g_list[i].key, key)) return &g_list[i];
  return 0;
}

static void on_chose(const char *key, const char *url)
{
  const FmStation *s = find_station(key);
  const char *u = url;
  if (s) {
    if (s->url[0]) u = s->url;
    else if (s->url_hi[0]) u = s->url_hi;
    else u = s->url_low;
  }
  LOG("[fmplay] chosen %s -> %s", key, u);
  shell_set_now(key, s ? s->name : key);
  shell_set_status("Connecting");
  if (aout_start(u)) shell_set_playing(1);
  else shell_set_status("Cannot start");
}

static void on_stop(void) { aout_stop(); shell_set_playing(0); shell_set_status("Stopped"); }

/* once in a while: what the player is doing, into the page */
static DWORD __stdcall follow(void *)
{
  int was = -1;
  for (;;) {
    Sleep(700);
    if (g_state != was) {
      was = g_state;
      if (g_state == AOUT_PLAYING) shell_set_status("Playing");
      else if (g_state == AOUT_NO_STREAM) { shell_set_status("The stream cannot be reached"); shell_set_playing(0); }
      else if (g_state == AOUT_NO_DECODER) { shell_set_status("No AAC decoder"); shell_set_playing(0); }
      else if (g_state == AOUT_NO_WAVE) { shell_set_status("No sound device"); shell_set_playing(0); }
    }
  }
  return 0;
}

extern "C" int ihu_main(void)
{
  static prog_args args;
  wchar_t dir[260], path[320], qdir[300];
  int n = (int)GetModuleFileNameW(0, dir, 260);
  while (n > 0 && dir[n - 1] != (wchar_t)92) n--;
  dir[n] = 0;                                              /* ...<PackageID>/app/ */
  int b = n - 1;
  while (b > 0 && dir[b - 1] != (wchar_t)92) b--;
  for (int i = 0; i < b; i++) g_base[i] = dir[i];
  wsprintfW(path, L"%sdata", g_base);
  CreateDirectoryW(path, 0);
  wsprintfW(g_data, L"%sdata\\", g_base);
  args_get(&args);
  LOG("[view] " APP_NAME " " APP_VERSION " in %S", dir);

  shell_set_callbacks(on_chose, on_stop);

  wsprintfW(qdir, L"%sqml", dir);
  wsprintfW(path, L"%s\\main.qml", qdir);

  qInstallMessageHandler(on_qt_message);
  new (ihu_alloc(1024)) QGuiApplication(args.argc, args.argv, 0x050100);
  QQuickView *view = new (ihu_alloc(1024)) QQuickView(0);
  LOG("[view] Qt is up");
  permit_init();   /* QtVictoriaIF.dll: регистрировать хост в сетевом фреймворке машины (как Homebrew 1.7.0) */
  view->setResizeMode(QQuickView::SizeRootObjectToView);
  {
    QSurfaceFormat f = view->window()->requestedFormat();
    if (!shell_plain()) f.setSamples(8);
    view->window()->setFormat(f);
    view->window()->resize(768, 1024);
    view->quickWindow()->setColor(QColor(Qt::transparent));
    view->quickWindow()->setClearBeforeRendering(true);
  }

  ViewShell *shell = shell_start(view);
  view->setSource(QUrl::fromLocalFile(qs(path)));
  shell_qml_loaded(shell);

  net_allow_out(1);   /* разрешить исходящие: каталог 80, потоки 8000, логотипы 443, DNS 53 */
  CreateThread(0, 65536, fetch_catalog, 0, 0, 0);
  CreateThread(0, 8192, follow, 0, 0, 0);          /* the list comes while the page is already up */
  LOG("[view] entering the event loop");
  int rc = QGuiApplication::exec();
  return rc;
}
