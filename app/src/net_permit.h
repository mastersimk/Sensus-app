/* net_permit.h - регистрация хоста в сетевом фреймворке машины (QVICIFStreamCore, QtVictoriaIF.dll).
 *
 * На IHU файрвол открывает адрес приложению, только когда его view (Qt-процесс) регистрирует
 * хост через фреймворк. Так делает Homebrew 1.7.0 (core/net/permit.c, view/permit_view.h,
 * docs/internet.md). В fmplay view и рабочие потоки живут в одном процессе: Qt-поток крутит
 * permit_tick() в своём таймере (как PermitPump в Homebrew), рабочие потоки зовут
 * permit_acquire() перед connect. Если QtVictoriaIF.dll на этой системе нет (ПК, эмулятор),
 * permit_acquire() сразу возвращает 0 — соединение идёт как раньше. */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

void permit_init(void);                                     /* main thread, once, after the Qt application object exists */
void permit_tick(void);                                     /* main thread: from the view's timer */
int  permit_acquire(const char *host, char *why, int whycap); /* any thread; 0 = granted or not needed */
/* Same, but the registration names the real scheme and port of the destination. The unit opens the
 * address only for the URL it is given: a catalog fetched over http:80 needs http:80, not https:443. */
int  permit_acquire_url(const char *scheme, const char *host, unsigned port, char *why, int whycap);
int  permit_held(const char *host);
void permit_release(void);

#ifdef __cplusplus
}
#endif
