/* net_route.h — путь к интернету на IHU.
 *
 * На машине интернет приходит не через маршрут по умолчанию, а через адаптер
 * телефона (Bluetooth-PAN) или OEM-линк. Обычный connect() тогда отвечает
 * «нет маршрута» (10050/10051/10065). Здесь то же, что делает Homebrew
 * (SPAppstore, core/platform/route_ihu.c): находим интернет-адаптер, привязываем
 * к нему сокет и добавляем /32 маршрут к адресу назначения через шлюз телефона.
 */
#pragma once

int  net_route_init(void);                    /* 1, если iphlpapi и ws2 доступны */
int  net_last_error(void);                    /* WSAGetLastError() из ws2 */
void net_bind_internet(unsigned sock, unsigned target); /* привязать сокет к интернет-адаптеру */
int  net_add_host_route(unsigned dest);       /* /32 маршрут; 0 — успех, иначе -1 */