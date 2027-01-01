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

/* ---- logos ---------------------------------------------------------------------------
 * Qt's Image cannot fetch http(s) on this unit, so the program downloads the station
 * pictures itself over ws2 (plain http) into <data>img\ and hands QML local file URLs.
 * The catalog's "logo" field is a relative name such as "img/silver.jpg"; the site serves
 * it under https://fmplay.ru/500x500/transparent_<name>, and the same address answers
 * over http as well. */

static char g_img_dir[300];                     /* "<data>img\" (ANSI, backslashes) */
static char g_logo_ref[400][FM_LOGO_MAX];       /* the catalog's own "logo" field */

static void w2c(const wchar_t *w, char *d, int cap)
{
  int i = 0;
  while (w[i] && i < cap - 1) { d[i] = (w[i] < 128) ? (char)w[i] : '?'; i++; }
  d[i] = 0;
}

static void a2w(const char *a, wchar_t *w)
{
  int i = 0;
  for (; a[i]; i++) w[i] = (wchar_t)(unsigned char)a[i];
  w[i] = 0;
}

static void logo_name(const char *key, char *out, int cap)
{
  int i = 0;
  for (; *key && i < cap - 1; key++) {
    char c = *key;
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) c = '_';
    out[i++] = c;
  }
  out[i] = 0;
}

static void logo_file_path(int i, char *out, int cap)   /* ANSI: "<data>img\<key>.jpg" */
{
  char a[80];
  logo_name(g_list[i].key, a, sizeof a);
  fmt(out, cap, "%s%s.jpg", g_img_dir, a);
}

/* 1: the picture is on disk and g_list[i].logo is now its file URL */
static int logo_local(int i)
{
  char p[300], url[300];
  wchar_t w[300];
  int k, n;

  logo_file_path(i, p, sizeof p);
  a2w(p, w);
  if (GetFileAttributesW(w) == 0xFFFFFFFFu) return 0;

  str_copy(url, "file://", sizeof url);
  n = (int)strlen(url);
  for (k = 0; p[k] && n < (int)sizeof url - 2; k++) url[n++] = (p[k] == 92) ? '/' : p[k];
  url[n] = 0;
  str_copy(g_list[i].logo, url, FM_LOGO_MAX);
  return 1;
}

static int logo_save(int i, const char *data, int len)
{
  char p[300];
  wchar_t w[300];
  HANDLE h;
  DWORD put = 0;

  logo_file_path(i, p, sizeof p);
  a2w(p, w);
  h = CreateFileW(w, 0x40000000 /*GENERIC_WRITE*/, 0, 0, 2 /*CREATE_ALWAYS*/, 0x80, 0);
  if (!h || h == (HANDLE)-1) return 0;
  if (!WriteFile(h, data, (DWORD)len, &put, 0)) put = 0;
  CloseHandle(h);
  return put == (DWORD)len;
}

static DWORD __stdcall logo_fetch(void *)
{
  int i, done = 0;
  for (i = 0; i < g_count; i++) {
    char url[400], *body = 0;
    int len = 0;
    unsigned char *b;

    if (!g_logo_ref[i][0] || g_list[i].logo[0]) continue;
    fmt(url, sizeof url, "http://fmplay.ru/500x500/transparent_%s", g_logo_ref[i]);
    if (!fm_http_get(url, &body, &len, 0)) continue;
    b = (unsigned char *)body;
    if (len > 500 && b[0] == 0xFF && b[1] == 0xD8) {
      if (logo_save(i, body, len) && logo_local(i)) {
        if (++done % 4 == 0) shell_set_catalog(g_list, g_count);
      }
    }
    ihu_free(body);
  }
  shell_set_catalog(g_list, g_count);
  LOG("[logo] downloaded %d of %d", done, g_count);
  return 0;
}

static DWORD __stdcall fetch_catalog(void *)
{
  static const char *urls[3] = {
    "http://fmplay.ru/stations_mobile.php",           /* the host name, as the permit registers it (Homebrew 1.7.0 style) */
    "http://109.239.133.242/stations_mobile.php",      /* what fmplay.ru/stations_mobile.json answers with */
    ""
  };
  char *body = 0;
  int len = 0, k, err = 0;
  shell_set_status("Loading the stations");
  for (k = 0; urls[k][0]; k++) {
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
  {
    int i;
    for (i = 0; i < g_count; i++) {
      str_copy(g_logo_ref[i], g_list[i].logo, FM_LOGO_MAX);   /* keep the catalog's own name */
      g_list[i].logo[0] = 0;
      logo_local(i);                                         /* a picture from an earlier run */
    }
  }
  shell_set_catalog(g_list, g_count);
  shell_set_status("");                                     /* the page shows the count of stations while there is no news */
  CreateThread(0, 65536, logo_fetch, 0, 0, 0);               /* the rest, over http, in the background */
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
  shell_set_playing(0);
  if (!aout_start(u)) shell_set_status("Cannot start");
}

static void on_stop(void) { aout_stop(); shell_set_playing(0); shell_set_status("Stopped"); }

/* once in a while: what the player is doing, into the page. The generation is watched too: a state that came and
 * went between two looks (a failed connect ends quickly) is still seen, so "Playing" comes down when the stream fails. */
static DWORD __stdcall follow(void *)
{
  int was = -1, was_gen = -1;
  for (;;) {
    int st, gn;
    Sleep(700);
    st = g_state; gn = g_gen;
    if (st != was || gn != was_gen) {
      int prev = was;
      was = st; was_gen = gn;
      if (st == AOUT_PLAYING) { shell_set_status("Playing"); shell_set_playing(1); }
      else if (st == AOUT_NO_STREAM) { shell_set_status("The stream cannot be reached"); shell_set_playing(0); }
      else if (st == AOUT_NO_DECODER) { shell_set_status("No AAC decoder"); shell_set_playing(0); }
      else if (st == AOUT_NO_WAVE) { shell_set_status("No sound device"); shell_set_playing(0); }
      else if (st == AOUT_STOPPED && prev == AOUT_PLAYING) { shell_set_status("Stopped"); shell_set_playing(0); }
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
  {
    char tmp[300];
    wsprintfW(path, L"%sdata\\img", g_base);
    CreateDirectoryW(path, 0);                     /* station pictures live here */
    w2c(g_data, tmp, sizeof tmp);
    fmt(g_img_dir, sizeof g_img_dir, "%simg\\", tmp);
  }
  args_get(&args);
  fm_log_share();                                          /* the shared log folder, as Homebrew does */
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
