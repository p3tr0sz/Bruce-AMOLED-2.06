// Wi-Fi driver calls: accepted, nothing is transmitted.
#pragma once
#include "esp_wifi_types.h"
#ifdef __cplusplus
extern "C" {
#endif
static inline esp_err_t esp_wifi_init(const wifi_init_config_t *c) { (void)c; return ESP_OK; }
static inline esp_err_t esp_wifi_deinit(void) { return ESP_OK; }
static inline esp_err_t esp_wifi_start(void) { return ESP_OK; }
static inline esp_err_t esp_wifi_stop(void) { return ESP_OK; }
static inline esp_err_t esp_wifi_set_mode(wifi_mode_t m) { (void)m; return ESP_OK; }
static inline esp_err_t esp_wifi_get_mode(wifi_mode_t *m) { if (m) *m = WIFI_MODE_NULL; return ESP_OK; }
static inline esp_err_t esp_wifi_set_storage(wifi_storage_t s) { (void)s; return ESP_OK; }
static inline esp_err_t esp_wifi_set_ps(wifi_ps_type_t t) { (void)t; return ESP_OK; }
static inline esp_err_t esp_wifi_set_max_tx_power(int8_t p) { (void)p; return ESP_OK; }
static inline esp_err_t esp_wifi_set_country(const wifi_country_t *c) { (void)c; return ESP_OK; }
static inline esp_err_t esp_wifi_set_channel(uint8_t p, wifi_second_chan_t s) { (void)p; (void)s; return ESP_OK; }
static inline esp_err_t esp_wifi_get_channel(uint8_t *p, wifi_second_chan_t *s) { if (p) *p = 1; if (s) *s = WIFI_SECOND_CHAN_NONE; return ESP_OK; }
static inline esp_err_t esp_wifi_set_promiscuous(bool en) { (void)en; return ESP_OK; }
static inline esp_err_t esp_wifi_set_promiscuous_rx_cb(wifi_promiscuous_cb_t cb) { (void)cb; return ESP_OK; }
static inline esp_err_t esp_wifi_set_promiscuous_filter(const wifi_promiscuous_filter_t *f) { (void)f; return ESP_OK; }
static inline esp_err_t esp_wifi_80211_tx(wifi_interface_t ifx, const void *b, int len, bool seq) { (void)ifx; (void)b; (void)len; (void)seq; return ESP_OK; }
static inline esp_err_t esp_wifi_set_mac(wifi_interface_t ifx, const uint8_t *mac) { (void)ifx; (void)mac; return ESP_OK; }
static inline esp_err_t esp_wifi_get_mac(wifi_interface_t ifx, uint8_t *mac) { (void)ifx; for (int i = 0; i < 6; i++) mac[i] = 0; return ESP_OK; }
static inline esp_err_t esp_wifi_set_config(wifi_interface_t ifx, wifi_config_t *c) { (void)ifx; (void)c; return ESP_OK; }
static inline esp_err_t esp_wifi_get_config(wifi_interface_t ifx, wifi_config_t *c) { (void)ifx; (void)c; return ESP_OK; }
static inline esp_err_t esp_wifi_disconnect(void) { return ESP_OK; }
static inline esp_err_t esp_wifi_deauth_sta(uint16_t aid) { (void)aid; return ESP_OK; }
static inline esp_err_t esp_wifi_ap_get_sta_list(wifi_sta_list_t *l) { if (l) l->num = 0; return ESP_OK; }
static inline esp_err_t esp_wifi_sta_get_ap_info(wifi_ap_record_t *r) { (void)r; return ESP_FAIL; }
#ifdef __cplusplus
}
#endif
