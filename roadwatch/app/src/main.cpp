/* main.cpp - Road Watch: the car's position and the road sign it reports, on the centre screen (IHU 3.2).
 *
 * Position: QtVictoriaIF.dll, QVICIFLocation (the same calls Nearby makes in a car, where they were right).
 * Sign:     QtVictoriaIF.dll, QVICIFCarStat (RequestADASInformation) - a callback table watches every slot
 *           and logs the number and the three arguments; one trip will show which slot is the ADAS one.
 * Every line goes to \HDD3\homebrew\logs\RoadWatch\view.log and is copied to \SD and \UH1 (applog). */
#include "args.h"
#include "view.h"
#include <ihu/ihu.h>
#include "shell.h"
#include "util.h"
#include "gps.h"
#include "adas.h"

void operator delete(void *) noexcept {}
void operator delete(void *, unsigned int) noexcept {}

extern "C" { wchar_t g_base[260], g_data[300]; }

static QString qs(const wchar_t *s) { return QString::fromWCharArray((const ushort_t *)s, (int)ihu_wcslen(s)); }
static void on_qt_message(QtMsgType type, const QMessageLogContext &, const QString &text)
{
  LOG("[qt %d] %S", (int)type, (const wchar_t *)text.utf16());
}

/* thousandths of an arcsecond to millionths of a degree, rounded: the same as Nearby's glue.c */
static int millionths(int v)
{
  unsigned a = v < 0 ? 0u - (unsigned)v : (unsigned)v;
  unsigned d = (a * 5u + 9u) / 18u;
  return v < 0 ? -(int)d : (int)d;
}

static void coord(char *out, int cap, int m, const char *neg, const char *pos)
{
  const char *hem = m < 0 ? neg : pos;
  unsigned a = m < 0 ? 0u - (unsigned)m : (unsigned)m;
  fmt(out, cap, "%u.%06u %s", a / 1000000u, a % 1000000u, hem);
}

/* square root without libm: Newton */
static double my_sqrt(double x)
{
  double r;
  int i;
  if (x <= 0.0) return 0.0;
  r = x;
  for (i = 0; i < 16; i++) r = 0.5 * (r + x / r);
  return r;
}

/* one thread: the position and the ADAS request; it only fills the page's pending buffers */
static DWORD __stdcall tracker(void *)
{
  int gps_ok = gps_start();
  int adas_ok = adas_start();
  unsigned seen = 0, seen_adas = 0;
  int last_lon = 0, last_lat = 0;
  unsigned long last_tick = 0, last_poke = 0;
  char where[96], sp[48];
  int first = 1;

  LOG("[gps] start: %d   [adas] start: %d", gps_ok, adas_ok);
  shell_set_status(gps_ok ? (adas_ok ? "Position: on, ADAS: asked" : "Position: on, ADAS: no") : "Position: no");
  shell_set_where("-");
  for (;;) {
    unsigned n, an;
    int lon = 0, lat = 0;

    Sleep(200);
    n = gps_read(&lon, &lat);
    if (n != seen) {
      unsigned long now = GetTickCount();
      seen = n;
      if (n > 0) {
        int mlon = millionths(lon), mlat = millionths(lat);
        coord(where, (int)sizeof where, mlat, "S", "N");
        {
          char e[48];
          coord(e, (int)sizeof e, mlon, "W", "E");
          {
            char both[128];
            fmt(both, (int)sizeof both, "%s   %s", where, e);
            shell_set_where(both);
          }
        }
        if (!first && last_tick && now > last_tick) {
          double dlat = (double)(mlat - last_lat) / 1000000.0;
          double dlon = (double)(mlon - last_lon) / 1000000.0;
          double coslat = 0.64;                       /* 55 degrees, good enough for a browse number */
          double mlat2 = dlat * 111320.0, mlon2 = dlon * 111320.0 * coslat;
          double dist = my_sqrt(mlat2 * mlat2 + mlon2 * mlon2);
          unsigned long dt = now - last_tick;
          fmt(sp, (int)sizeof sp, "%u km/h", (unsigned)(dist * 3.6 * 1000.0 / (double)dt));
          shell_set_speed(sp);
        }
        first = 0;
        last_lon = mlon; last_lat = mlat; last_tick = now;
        shell_set_counts((int)(n > 1000000 ? 1000000 : n), gps_last_sats());
      }
    }
    an = adas_seq();
    if (an != seen_adas) {
      seen_adas = an;
      shell_set_adas(adas_text());
      shell_set_sign(adas_text());
      LOG("[adas] got a callback: %s", adas_text());
    }
    /* ask the unit for the ADAS information again every 2 s (not on every turn of the loop) */
    if (adas_ok) {
      unsigned long t = GetTickCount();
      if (t - last_poke >= 2000u) { adas_poke(); last_poke = t; }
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
  dir[n] = 0;
  int b = n - 1;
  while (b > 0 && dir[b - 1] != (wchar_t)92) b--;
  for (int i = 0; i < b; i++) g_base[i] = dir[i];
  wsprintfW(path, L"%sdata", g_base);
  CreateDirectoryW(path, 0);
  wsprintfW(g_data, L"%sdata\\", g_base);
  args_get(&args);

  fm_log_share();                                          /* the shared log folder, as Homebrew does */
  LOG("[view] " APP_NAME " " APP_VERSION " in %S", dir);

  wsprintfW(qdir, L"%sqml", dir);
  wsprintfW(path, L"%s\\main.qml", qdir);

  qInstallMessageHandler(on_qt_message);
  new (ihu_alloc(1024)) QGuiApplication(args.argc, args.argv, 0x050100);
  QQuickView *view = new (ihu_alloc(1024)) QQuickView(0);
  LOG("[view] Qt is up");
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

  CreateThread(0, 65536, tracker, 0, 0, 0);
  LOG("[view] entering the event loop");
  return QGuiApplication::exec();
}
