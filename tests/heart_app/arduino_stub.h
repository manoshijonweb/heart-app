// Just enough of Arduino and ESP-IDF to run C3_heart_app.ino on a PC.
// run.sh makes headers named WiFi.h and so on that all include this file.
#pragma once
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
using std::max;
using std::min;

#define IRAM_ATTR
#define constrain(v, lo, hi) ((v) < (lo) ? (lo) : ((v) > (hi) ? (hi) : (v)))

// ---------------- Time ----------------
inline int64_t esp_timer_get_time() { static auto t0 = std::chrono::steady_clock::now(); return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count(); }
inline uint32_t millis() { return (uint32_t)(esp_timer_get_time() / 1000); }
inline void delay(uint32_t ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms < 5 ? ms : 5)); }
inline uint32_t esp_random() { return 0x5eed1234; }
inline size_t strlcpy(char* d, const char* s, size_t n) { size_t k = strlen(s); if(n) { size_t m = k < n - 1 ? k : n - 1; memcpy(d, s, m); d[m] = 0; } return k; }

// ---------------- USB: lines come in on stdin, answers go out on stdout ----------------
struct FakeIP {};
struct FakeSerial {
  std::deque<char> in; std::mutex lock;
  void setTxBufferSize(int) {}
  void begin(int) {}
  int  available() { std::lock_guard<std::mutex> g(lock); return (int)in.size(); }
  int  read() { std::lock_guard<std::mutex> g(lock); char c = in.front(); in.pop_front(); return (unsigned char)c; }
  size_t write(const uint8_t* p, size_t n) { size_t k = fwrite(p, 1, n, stdout); fflush(stdout); return k; }
  void println(const char* s = "") { printf("%s\n", s); }
  void println(FakeIP) { println("192.168.4.1"); }
  void printf(const char* f, ...) { va_list a; va_start(a, f); vfprintf(stdout, f, a); va_end(a); fflush(stdout); }
};
inline FakeSerial Serial;

// ---------------- Memory ----------------
#define MALLOC_CAP_8BIT 0
inline volatile int64_t dipUntil = 0;                      // memory dips for a moment while data goes to a phone
inline size_t heap_caps_get_largest_free_block(int) { return esp_timer_get_time() < dipUntil ? 60000 : 110000; }
inline size_t heap_caps_get_free_size(int) { return esp_timer_get_time() < dipUntil ? 77000 : 190000; }
struct FakeEsp { uint32_t getFreeHeap() { return 190000; } };
inline FakeEsp ESP;

// ---------------- Tasks: everything runs in one ----------------
typedef int SemaphoreHandle_t;
#define portMAX_DELAY 0
#define pdPASS 1
inline SemaphoreHandle_t xSemaphoreCreateMutex() { return 1; }
inline void xSemaphoreTake(SemaphoreHandle_t, int) {}
inline void xSemaphoreGive(SemaphoreHandle_t) {}
inline int  xTaskCreate(void (*)(void*), const char*, int, void*, int, void*) { return pdPASS; }
inline void vTaskDelay(int) {}

// ---------------- WiFi and web server: not used on a PC ----------------
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define WIFI_AP 0
#define WIFI_POWER_8_5dBm 0
struct FakeWiFi { void mode(int) {} void setTxPower(int) {} bool softAP(const char*, const char*, int, bool, int) { return true; } FakeIP softAPIP() { return {}; } };
inline FakeWiFi WiFi;
typedef void* httpd_handle_t;
struct httpd_req_t { const char* uri; };
struct httpd_config_t { int stack_size, max_req_hdr_len; bool lru_purge_enable; int uri_match_fn; esp_err_t (*open_fn)(httpd_handle_t, int); };
struct httpd_uri_t { const char* uri; int method; esp_err_t (*handler)(httpd_req_t*); };
#define IPPROTO_TCP 0
#define TCP_NODELAY 0
inline int setsockopt(int, int, int, const void*, int) { return 0; }
#define HTTPD_DEFAULT_CONFIG() httpd_config_t{}
#define HTTP_GET 0
#define httpd_uri_match_wildcard 0
inline esp_err_t httpd_start(httpd_handle_t*, httpd_config_t*) { return ESP_OK; }
inline esp_err_t httpd_register_uri_handler(httpd_handle_t, httpd_uri_t*) { return ESP_OK; }
inline esp_err_t httpd_resp_send(httpd_req_t*, const char*, size_t) { return ESP_OK; }
inline esp_err_t httpd_resp_send_chunk(httpd_req_t*, const char*, size_t) { return ESP_OK; }
inline esp_err_t httpd_resp_set_status(httpd_req_t*, const char*) { return ESP_OK; }
inline esp_err_t httpd_resp_set_type(httpd_req_t*, const char*) { return ESP_OK; }
inline esp_err_t httpd_resp_set_hdr(httpd_req_t*, const char*, const char*) { return ESP_OK; }
inline esp_err_t httpd_req_get_url_query_str(httpd_req_t*, char*, size_t) { return ESP_OK; }
// Same behaviour as the real one: finds name=value between & signs, fails if missing or too long
inline esp_err_t httpd_query_key_value(const char* q, const char* name, char* out, size_t size) {
  size_t n = strlen(name);
  for(const char* p = q; p && *p; p = strchr(p, '&') ? strchr(p, '&') + 1 : nullptr) {
    if(strncmp(p, name, n) || p[n] != '=') continue;
    size_t k = strcspn(p + n + 1, "&");
    if(k >= size) return -1;
    memcpy(out, p + n + 1, k); out[k] = 0;
    return ESP_OK;
  }
  return -1;
}

// ---------------- Microphone ----------------
enum { ADC_ATTEN_DB_12, ADC_UNIT_1, ADC_CONV_SINGLE_UNIT_1, ADC_DIGI_OUTPUT_FORMAT_TYPE2, GPIO_PULLDOWN_ONLY };
#define SOC_ADC_DIGI_MAX_BITWIDTH 12
#define SOC_ADC_DIGI_RESULT_BYTES 4
typedef void* adc_continuous_handle_t;
struct adc_continuous_handle_cfg_t { int max_store_buf_size, conv_frame_size; };
struct adc_digi_pattern_config_t { int atten, channel, unit, bit_width; };
struct adc_continuous_config_t { int pattern_num; adc_digi_pattern_config_t* adc_pattern; int sample_freq_hz, conv_mode, format; };
struct adc_continuous_evt_data_t {};
struct adc_continuous_evt_cbs_t { bool (*on_conv_done)(adc_continuous_handle_t, const adc_continuous_evt_data_t*, void*); bool (*on_pool_ovf)(adc_continuous_handle_t, const adc_continuous_evt_data_t*, void*); };
struct adc_digi_output_data_t { struct { uint32_t data : 12, reserved : 1, channel : 3, unit : 1, rest : 15; } type2; };
typedef int gpio_num_t;
inline esp_err_t gpio_set_pull_mode(gpio_num_t, int) { return ESP_OK; }
inline esp_err_t adc_continuous_new_handle(adc_continuous_handle_cfg_t*, adc_continuous_handle_t*) { return ESP_OK; }
inline esp_err_t adc_continuous_config(adc_continuous_handle_t, adc_continuous_config_t*) { return ESP_OK; }
inline esp_err_t adc_continuous_register_event_callbacks(adc_continuous_handle_t, adc_continuous_evt_cbs_t*, void*) { return ESP_OK; }
inline esp_err_t adc_continuous_start(adc_continuous_handle_t) { return ESP_OK; }
esp_err_t adc_continuous_read(adc_continuous_handle_t, uint8_t* out, uint32_t size, uint32_t* got, uint32_t);      // in app_on_pc.cpp
