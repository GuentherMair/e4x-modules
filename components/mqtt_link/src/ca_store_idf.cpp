#include "e4m/mqtt_link/ca_store.hpp"

#include <new>

#include "e4m/bus.hpp"
#include "e4m/events.hpp"
#include "e4m/product.hpp"
#include "e4m/settings/crc32.hpp"
#include "esp_log.h"
#include "mbedtls/x509_crt.h"
#include "nvs.h"
#include "sdkconfig.h"

namespace e4m::mqtt_link::ca {
namespace {

const char* const kTag = "mqtt_ca";
const char* const kKey = "mqtt_ca";

class Nvs {
 public:
  explicit Nvs(nvs_open_mode_t mode)
      : ok_(nvs_open(product::kNvsNamespace, mode, &h_) == ESP_OK) {}
  ~Nvs() {
    if (ok_) nvs_close(h_);
  }
  Nvs(const Nvs&) = delete;
  Nvs& operator=(const Nvs&) = delete;
  explicit operator bool() const { return ok_; }
  nvs_handle_t get() const { return h_; }

 private:
  nvs_handle_t h_ = 0;
  bool ok_;
};

bool parses(const char* pem, size_t len) {
  mbedtls_x509_crt crt;
  mbedtls_x509_crt_init(&crt);
  // The length of a PEM text counts its terminating zero.
  const int rc = mbedtls_x509_crt_parse(
      &crt, reinterpret_cast<const unsigned char*>(pem), len + 1);
  mbedtls_x509_crt_free(&crt);
  return rc == 0;
}

bool write(std::string_view pem) {
  const Nvs nvs(NVS_READWRITE);
  if (!nvs) return false;
  esp_err_t err = pem.empty()
                      ? nvs_erase_key(nvs.get(), kKey)
                      : nvs_set_blob(nvs.get(), kKey, pem.data(), pem.size());
  if (err == ESP_ERR_NVS_NOT_FOUND) return true;  // nothing to remove
  if (err == ESP_OK) err = nvs_commit(nvs.get());
  if (err != ESP_OK) {
    ESP_LOGE(kTag, "not stored: %s", esp_err_to_name(err));
  }
  return err == ESP_OK;
}

class NvsCaStore final : public ICaStore {
 public:
  size_t size() const override;
  bool has_public() const override {
#if CONFIG_MBEDTLS_CERTIFICATE_BUNDLE
    return true;
#else
    return false;
#endif
  }
  Result store(std::string_view pem) override;
};

ICaStore::Result NvsCaStore::store(std::string_view pem) {
  if (!pem.empty()) {
    if (!is_certificate_pem(pem)) return Result::NotACertificate;
    std::unique_ptr<char[]> text(new (std::nothrow) char[pem.size() + 1]);
    if (!text) return Result::Storage;
    pem.copy(text.get(), pem.size());
    text[pem.size()] = '\0';
    if (!parses(text.get(), pem.size())) return Result::NotACertificate;
  }
  if (!write(pem)) return Result::Storage;
  if (!bus::post(SysEvent::ConfigChanged, ConfigChanged{ConfigGroup::Mqtt},
                 bus::kCriticalWaitMs)) {
    ESP_LOGW(kTag, "change not announced: used from the next connection on");
  }
  return Result::Ok;
}

size_t NvsCaStore::size() const {
  const Nvs nvs(NVS_READONLY);
  size_t n = 0;
  if (!nvs || nvs_get_blob(nvs.get(), kKey, nullptr, &n) != ESP_OK) return 0;
  return n;
}

}  // namespace

ICaStore& store() {
  static NvsCaStore instance;
  return instance;
}

std::unique_ptr<char[]> load() {
  const Nvs nvs(NVS_READONLY);
  size_t n = 0;
  if (!nvs || nvs_get_blob(nvs.get(), kKey, nullptr, &n) != ESP_OK || n == 0) {
    return nullptr;
  }
  std::unique_ptr<char[]> text(new (std::nothrow) char[n + 1]);
  if (!text || nvs_get_blob(nvs.get(), kKey, text.get(), &n) != ESP_OK) {
    return nullptr;
  }
  text[n] = '\0';
  return text;
}

uint32_t tag() {
  const auto text = load();
  if (!text) return 0;
  const std::string_view s(text.get());
  const uint32_t crc = settings::crc32(
      reinterpret_cast<const uint8_t*>(s.data()), s.size());
  return crc != 0 ? crc : 1;
}

}  // namespace e4m::mqtt_link::ca
