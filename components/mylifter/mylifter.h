#pragma once

#ifdef USE_ESP32

#include <string>
#include <vector>

#include "esphome/components/ble_client/ble_client.h"
#include "esphome/core/component.h"
#include "esphome/core/defines.h"
#include "esphome/core/preferences.h"
#ifdef USE_BINARY_SENSOR
#include "esphome/components/binary_sensor/binary_sensor.h"
#endif
#ifdef USE_SENSOR
#include "esphome/components/sensor/sensor.h"
#endif
#ifdef USE_TEXT_SENSOR
#include "esphome/components/text_sensor/text_sensor.h"
#endif
#ifdef USE_BUTTON
#include "esphome/components/button/button.h"
#endif
#include "protocol.h"

namespace esphome::mylifter {

class MyLifter;

/// One lifter: BLE plumbing, authentication and its last reported state.
class Lifter : public ble_client::BLEClientNode {
 public:
  void gattc_event_handler(esp_gattc_cb_event_t event, esp_gatt_if_t gattc_if,
                           esp_ble_gattc_cb_param_t *param) override;
  void set_passkey(uint64_t key) {
    this->passkey_ = key;
    this->has_passkey_ = true;
    this->passkey_from_yaml_ = true;
  }

 protected:
  friend class MyLifter;

  void setup_(MyLifter *hub, uint8_t number);
  bool write_(const uint8_t *data, size_t len);
  void reset_link_();
  void handle_notify_(const uint8_t *data, uint16_t len);
  bool ready_() const { return this->notify_ready_ && this->authed_; }
  /// Has answered a move frame within the last second on this connection.
  bool fresh_(uint32_t now) const;

  MyLifter *hub_{nullptr};
  uint8_t number_{0};

  uint16_t command_handle_{0};
  uint16_t response_handle_{0};
  bool notify_ready_{false};
  uint32_t last_request_{0};  // last passkey frame sent (get or authenticate)

  uint64_t passkey_{0};
  bool has_passkey_{false};
  bool passkey_from_yaml_{false};
  bool passkey_rejected_{false};
  bool authed_{false};
  ESPPreferenceObject pref_;

  bool replied_{false};  // got a move reply on this connection
  bool known_{false};    // ever got a move reply
  uint32_t last_reply_{0};
  MoveReply state_{};

#ifdef USE_SENSOR
  sensor::Sensor *position_sensor_{nullptr};
  sensor::Sensor *load_sensor_{nullptr};
#endif
#ifdef USE_TEXT_SENSOR
  text_sensor::TextSensor *error_text_sensor_{nullptr};
#endif
};

enum class Request : uint8_t { NONE, RAISE, LOWER, JOG_UP, JOG_DOWN, REFRESH, CLEAR_ERROR, PAIR };

/// Drives one lifter, or a locked group of them as a unit.
///
/// Like the phone app, it sends the same move code and the group's average position to every lifter each
/// 200 ms. Everything stops if any lifter drops, goes quiet, reports an error or drifts out of level.
class MyLifter : public Component {
 public:
  void setup() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::AFTER_BLUETOOTH; }

  void add_lifter(Lifter *lifter) { this->lifters_.push_back(lifter); }
  void add_pause_client(ble_client::BLEClient *client) { this->pause_clients_.push_back(client); }
  void set_connect_timeout(uint32_t ms) { this->connect_timeout_ = ms; }
  void set_idle_disconnect(uint32_t ms) { this->idle_disconnect_ = ms; }
  void set_jog_duration(uint32_t ms) { this->jog_duration_ = ms; }
  void set_max_move_time(uint32_t ms) { this->max_move_time_ = ms; }

  /// Connects if needed, then carries out the request.
  void request(Request request);
  /// Stops now and drops any request still waiting for a connection.
  void stop();

  bool is_moving() const;
  bool is_connected() const;
  bool is_paired() const;

#ifdef USE_SENSOR
  void set_position_sensor(uint8_t lifter, sensor::Sensor *s) { this->lifters_[lifter]->position_sensor_ = s; }
  void set_load_sensor(uint8_t lifter, sensor::Sensor *s) { this->lifters_[lifter]->load_sensor_ = s; }
#endif
#ifdef USE_TEXT_SENSOR
  void set_error_text_sensor(uint8_t lifter, text_sensor::TextSensor *s) {
    this->lifters_[lifter]->error_text_sensor_ = s;
  }
  void set_status_text_sensor(text_sensor::TextSensor *s) { this->status_text_sensor_ = s; }
#endif
#ifdef USE_BINARY_SENSOR
  void set_moving_binary_sensor(binary_sensor::BinarySensor *s) { this->moving_binary_sensor_ = s; }
  void set_connected_binary_sensor(binary_sensor::BinarySensor *s) { this->connected_binary_sensor_ = s; }
  void set_paired_binary_sensor(binary_sensor::BinarySensor *s) { this->paired_binary_sensor_ = s; }
#endif

 protected:
  friend class Lifter;

  void tick_();
  void authenticate_(uint32_t now);
  void process_request_(uint32_t now);
  void start_move_(MoveCode code, uint32_t now);
  void supervise_move_(uint32_t now);
  void check_level_(uint32_t now);
  void finish_move_(const char *status);
  void fault_stop_(const char *why);
  void send_move_frames_();
  int32_t average_position_() const;
  void open_session_();
  void close_session_();
  bool all_fresh_(uint32_t now) const;
  void set_status_(const char *fmt, ...) __attribute__((format(printf, 2, 3)));
  void publish_(uint32_t now);

  void on_lifter_disconnected_(Lifter *lifter);
  void on_move_reply_(Lifter *lifter, uint8_t previous_error);
  void on_nack_(Lifter *lifter, uint8_t command, uint8_t reason);

  std::vector<Lifter *> lifters_;
  std::vector<ble_client::BLEClient *> pause_clients_;
  uint32_t connect_timeout_{45000};
  uint32_t idle_disconnect_{30000};
  uint32_t jog_duration_{1500};
  uint32_t max_move_time_{120000};

  bool session_open_{false};
  Request pending_{Request::NONE};
  uint32_t pending_since_{0};
  uint32_t last_activity_{0};

  MoveCode move_code_{MOVE_STOP};
  uint32_t move_started_{0};
  bool seen_moving_{false};
  uint8_t level_strikes_{0};
  bool level_fault_{false};

  std::string status_{"Idle"};
  uint32_t last_publish_{0};
#ifdef USE_TEXT_SENSOR
  text_sensor::TextSensor *status_text_sensor_{nullptr};
#endif
#ifdef USE_BINARY_SENSOR
  binary_sensor::BinarySensor *moving_binary_sensor_{nullptr};
  binary_sensor::BinarySensor *connected_binary_sensor_{nullptr};
  binary_sensor::BinarySensor *paired_binary_sensor_{nullptr};
#endif
};

#ifdef USE_BUTTON
class MyLifterButton : public button::Button, public Parented<MyLifter> {
 public:
  explicit MyLifterButton(Request request) : request_(request) {}

 protected:
  void press_action() override { this->parent_->request(this->request_); }
  Request request_;
};

class MyLifterStopButton : public button::Button, public Parented<MyLifter> {
 protected:
  void press_action() override { this->parent_->stop(); }
};
#endif

}  // namespace esphome::mylifter

#endif  // USE_ESP32
