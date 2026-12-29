/* net_fw.h — разрешения исходящих соединений в WFP-файрволе IHU.
 *
 * На устройстве исходящие подключения для homebrew по умолчанию заблокированы
 * (есть блокирующий подслой самой системы). Здесь, как Homebrew
 * (core/platform/firewall_ihu.c), открывается «жёсткий permit» на нужные порты.
 */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/* открыть (on=1) или закрыть (on=0) правила. 0 — успех, иначе код ошибки. */
int net_allow_out(int on);

#ifdef __cplusplus
}
#endif