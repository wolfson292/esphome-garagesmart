#include "mylifter.h"

#ifdef USE_ESP32

#include <algorithm>
#include <cinttypes>
#include <cmath>
#include <cstdarg>
#include <cstdio>

#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"

namespace esphome::mylifter {

static const char *const TAG = "mylifter";
namespace espbt = esphome::esp32_ble_tracker;

static const char *const SERVICE_UUID = "56d5862a-0899-4eeb-a5a7-af43c5ccf11e";
static const char *const COMMAND_UUID = "a886c7ec-31ee-48d6-9aa8-35291b21780f";
static const char *const RESPONSE_UUID = "00eff2b2-e420-4d23-9bdd-802af59aeb6f";

// Same values as the phone app, except where noted.
static constexpr uint32_t TICK_MS = 200;
static constexpr uint32_t REPLY_TIMEOUT_MS = 1000;
static constexpr int64_t LEVEL_LIMIT = 800;
static constexpr uint8_t LEVEL_STRIKES = 5;
static constexpr uint32_t LEVEL_MAX_AGE_MS = 400;
static constexpr uint8_t FULL_SPEED = 100;
// Ours, not the app's.
static constexpr uint32_t SMART_START_TIMEOUT_MS = 3000;
static constexpr uint32_t PASSKEY_RETRY_MS = 1000;
static constexpr uint32_t PUBLISH_MS = 1000;
static constexpr float POSITION_JITTER = 2.0f;

struct StoredPasskey {
  uint64_t key;
  bool valid;
} __attribute__((packed));

// ---------------------------------------------------------------- Lifter

void Lifter::setup_(MyLifter *hub, uint8_t number) {
  this->hub_ = hub;
  this->number_ = number;
  char seed[32];
  snprintf(seed, sizeof(seed), "mylifter%012" PRIX64, this->parent()->get_address());
  this->pref_ = global_preferences->make_preference<StoredPasskey>(fnv1_hash(seed));
  StoredPasskey stored{};
  if (!this->has_passkey_ && this->pref_.load(&stored) && stored.valid) {
    this->passkey_ = stored.key;
    this->has_passkey_ = true;
  }
}

void Lifter::reset_link_() {
  this->command_handle_ = 0;
  this->response_handle_ = 0;
  this->notify_ready_ = false;
  this->authed_ = false;
  this->replied_ = false;
  this->last_request_ = 0;
  this->state_.status = 0;
}

bool Lifter::fresh_(uint32_t now) const {
  return this->ready_() && this->replied_ && now - this->last_reply_ <= REPLY_TIMEOUT_MS;
}

bool Lifter::write_(const uint8_t *data, size_t len) {
  if (!this->notify_ready_)
    return false;
  const esp_err_t err = esp_ble_gattc_write_char(this->parent()->get_gattc_if(), this->parent()->get_conn_id(),
                                                 this->command_handle_, len, const_cast<uint8_t *>(data),
                                                 ESP_GATT_WRITE_TYPE_NO_RSP, ESP_GATT_AUTH_REQ_NONE);
  if (err != ESP_OK)
    ESP_LOGW(TAG, "Lifter %u: write failed: %s", this->number_, esp_err_to_name(err));
  return err == ESP_OK;
}

void Lifter::gattc_event_handler(esp_gattc_cb_event_t event, esp_gatt_if_t gattc_if,
                                 esp_ble_gattc_cb_param_t *param) {
  switch (event) {
    case ESP_GATTC_SEARCH_CMPL_EVT: {
      const auto service = espbt::ESPBTUUID::from_raw(SERVICE_UUID);
      auto *command = this->parent()->get_characteristic(service, espbt::ESPBTUUID::from_raw(COMMAND_UUID));
      auto *response = this->parent()->get_characteristic(service, espbt::ESPBTUUID::from_raw(RESPONSE_UUID));
      if (command == nullptr || response == nullptr) {
        ESP_LOGE(TAG, "Lifter %u: %s is not a myLIFTER", this->number_, this->parent()->address_str());
        this->node_state = espbt::ClientState::ESTABLISHED;
        break;
      }
      this->command_handle_ = command->handle;
      this->response_handle_ = response->handle;
      const esp_err_t err = this->parent()->register_for_notify(this->response_handle_);
      if (err != ESP_OK)
        ESP_LOGW(TAG, "Lifter %u: can't subscribe: %s", this->number_, esp_err_to_name(err));
      break;
    }
    case ESP_GATTC_REG_FOR_NOTIFY_EVT:
      if (param->reg_for_notify.handle == this->response_handle_) {
        this->node_state = espbt::ClientState::ESTABLISHED;
        this->notify_ready_ = true;
        ESP_LOGI(TAG, "Lifter %u: connected", this->number_);
      }
      break;
    case ESP_GATTC_NOTIFY_EVT:
      if (this->response_handle_ != 0 && param->notify.handle == this->response_handle_)
        this->handle_notify_(param->notify.value, param->notify.value_len);
      break;
    case ESP_GATTC_DISCONNECT_EVT:
    case ESP_GATTC_CLOSE_EVT:
      if (this->command_handle_ != 0) {
        ESP_LOGI(TAG, "Lifter %u: disconnected", this->number_);
        this->reset_link_();
        this->hub_->on_lifter_disconnected_(this);
      }
      break;
    default:
      break;
  }
}

void Lifter::handle_notify_(const uint8_t *data, uint16_t len) {
  if (len < 3)
    return;
  switch (data[0]) {
    case CMD_ACK:
      if (data[2] == CMD_PASSKEY && !this->authed_) {
        this->authed_ = true;
        ESP_LOGI(TAG, "Lifter %u: authenticated", this->number_);
      }
      break;
    case CMD_NACK:
      if (len >= 4)
        this->hub_->on_nack_(this, data[2], data[3]);
      break;
    case CMD_PASSKEY:
      if (data[1] == 6 && len >= 8) {
        this->passkey_ = decode_passkey(data + 2);
        this->has_passkey_ = true;
        this->passkey_rejected_ = false;
        this->last_request_ = 0;  // authenticate on the next tick
        StoredPasskey stored{this->passkey_, true};
        this->pref_.save(&stored);
        global_preferences->sync();
        ESP_LOGI(TAG, "Lifter %u: passkey received and saved", this->number_);
        if (this->passkey_from_yaml_)
          ESP_LOGW(TAG, "Lifter %u: the passkey in the YAML takes over again after a reboot", this->number_);
      }
      break;
    case CMD_MOVE: {
      MoveReply reply{};
      if (!decode_move_reply(data, len, reply))
        break;
      const uint8_t previous_error = this->state_.error;
      this->state_ = reply;
      this->last_reply_ = millis();
      this->replied_ = this->known_ = true;
      this->hub_->on_move_reply_(this, previous_error);
      break;
    }
    default:
      break;
  }
}

// ---------------------------------------------------------------- MyLifter

void MyLifter::setup() {
  uint8_t number = 1;
  for (auto *lifter : this->lifters_) {
    lifter->setup_(this, number++);
    // The lifters take one connection at a time, so only connect on demand: otherwise the phone app is locked out.
    lifter->parent()->set_auto_connect(false);
  }
  this->set_interval("tick", TICK_MS, [this]() { this->tick_(); });
}

void MyLifter::dump_config() {
  ESP_LOGCONFIG(TAG,
                "myLIFTER:\n"
                "  Connect timeout: %" PRIu32 " ms\n"
                "  Idle disconnect: %" PRIu32 " ms\n"
                "  Jog duration: %" PRIu32 " ms\n"
                "  Max move time: %" PRIu32 " ms\n"
                "  Clients paused during use: %u",
                this->connect_timeout_, this->idle_disconnect_, this->jog_duration_, this->max_move_time_,
                (unsigned) this->pause_clients_.size());
  for (auto *lifter : this->lifters_) {
    ESP_LOGCONFIG(TAG, "  Lifter %u: %s, %s", lifter->number_, lifter->parent()->address_str(),
                  lifter->has_passkey_ ? "paired" : "not paired");
  }
}

bool MyLifter::is_moving() const {
  return std::any_of(this->lifters_.begin(), this->lifters_.end(),
                     [](const Lifter *l) { return l->state_.status == 1; });
}
bool MyLifter::is_connected() const {
  return std::all_of(this->lifters_.begin(), this->lifters_.end(), [](const Lifter *l) { return l->ready_(); });
}
bool MyLifter::is_paired() const {
  return std::all_of(this->lifters_.begin(), this->lifters_.end(),
                     [](const Lifter *l) { return l->has_passkey_ && !l->passkey_rejected_; });
}
bool MyLifter::all_fresh_(uint32_t now) const {
  return std::all_of(this->lifters_.begin(), this->lifters_.end(), [now](const Lifter *l) { return l->fresh_(now); });
}

void MyLifter::set_status_(const char *fmt, ...) {
  char buf[128];
  va_list args;
  va_start(args, fmt);
  vsnprintf(buf, sizeof(buf), fmt, args);
  va_end(args);
  if (this->status_ == buf)
    return;
  this->status_ = buf;
  ESP_LOGI(TAG, "Status: %s", buf);
#ifdef USE_TEXT_SENSOR
  if (this->status_text_sensor_ != nullptr)
    this->status_text_sensor_->publish_state(this->status_);
#endif
}

// Connections go through the BLE tracker (auto_connect) rather than BLEClient::connect(): the tracker learns the
// address type, opens one connection at a time and recovers from failed attempts. A direct connect() has no timeout,
// and one stuck attempt blocks every other BLE client on the device.
void MyLifter::open_session_() {
  this->last_activity_ = millis();
  if (this->session_open_)
    return;
  this->session_open_ = true;
  for (auto *client : this->pause_clients_)
    client->set_auto_connect(false);
  for (auto *lifter : this->lifters_)
    lifter->parent()->set_auto_connect(true);
}

void MyLifter::close_session_() {
  if (!this->session_open_)
    return;
  this->session_open_ = false;
  ESP_LOGI(TAG, "Releasing the lifters");
  for (auto *lifter : this->lifters_) {
    lifter->parent()->set_auto_connect(false);
    if (lifter->parent()->state() != espbt::ClientState::IDLE)
      lifter->parent()->disconnect();
  }
  for (auto *client : this->pause_clients_)
    client->set_auto_connect(true);
}

void MyLifter::request(Request request) {
  if (request == Request::NONE)
    return;
  if (request != Request::PAIR && !this->is_paired()) {
    this->set_status_("Not paired: press Pair, then the pairing button on each lifter");
    return;
  }
  // A new request replaces whatever is running. Reversing under load goes through a stop first.
  if (this->move_code_ != MOVE_STOP) {
    this->finish_move_("Stopped");
    this->send_move_frames_();
  }
  if (request == Request::PAIR) {
    for (auto *lifter : this->lifters_)
      lifter->passkey_rejected_ = lifter->passkey_rejected_ && !lifter->passkey_from_yaml_;
  }
  this->open_session_();
  this->pending_ = request;
  this->pending_since_ = millis();
  if (!this->is_connected())
    this->set_status_("Connecting");
}

void MyLifter::stop() {
  this->pending_ = Request::NONE;
  this->last_activity_ = millis();
  this->move_code_ = MOVE_STOP;
  this->send_move_frames_();  // don't wait for the next tick
  this->set_status_("Stopped");
}

int32_t MyLifter::average_position_() const {
  int64_t sum = 0;
  for (const auto *lifter : this->lifters_)
    sum += lifter->state_.position;
  return static_cast<int32_t>(sum / static_cast<int64_t>(this->lifters_.size()));
}

// One frame, the same for all. Each write is independent, so one stalled link can't hold back a Stop for the others.
void MyLifter::send_move_frames_() {
  const auto frame = encode_move(this->move_code_, this->move_code_ == MOVE_STOP ? 0 : FULL_SPEED,
                                 this->average_position_());
  for (auto *lifter : this->lifters_) {
    if (lifter->ready_())
      lifter->write_(frame.data(), frame.size());
  }
}

void MyLifter::finish_move_(const char *status) {
  this->move_code_ = MOVE_STOP;
  this->last_activity_ = millis();
  this->set_status_("%s", status);
}

void MyLifter::fault_stop_(const char *why) {
  this->move_code_ = MOVE_STOP;
  this->pending_ = Request::NONE;
  this->last_activity_ = millis();
  this->send_move_frames_();
  ESP_LOGW(TAG, "Stopping: %s", why);
  this->set_status_("Stopped: %s", why);
}

void MyLifter::tick_() {
  const uint32_t now = millis();
  if (this->session_open_) {
    this->authenticate_(now);
    this->process_request_(now);
    this->supervise_move_(now);
    this->check_level_(now);
    // Stop frames keep flowing while idle, as in the app: they keep the readings current, and a lifter hangs up after
    // about 5 s without them.
    this->send_move_frames_();
    if (this->move_code_ == MOVE_STOP && this->pending_ == Request::NONE &&
        now - this->last_activity_ > this->idle_disconnect_)
      this->close_session_();
  }
  this->publish_(now);
}

void MyLifter::authenticate_(uint32_t now) {
  for (auto *lifter : this->lifters_) {
    if (!lifter->notify_ready_ || lifter->authed_)
      continue;
    if (lifter->last_request_ != 0 && now - lifter->last_request_ < PASSKEY_RETRY_MS)
      continue;
    if (lifter->has_passkey_ && !lifter->passkey_rejected_) {
      const auto frame = encode_passkey(lifter->passkey_);
      lifter->write_(frame.data(), frame.size());
      lifter->last_request_ = now;
    } else if (this->pending_ == Request::PAIR) {
      static constexpr uint8_t GET_PASSKEY[] = {CMD_PASSKEY, 0};
      lifter->write_(GET_PASSKEY, sizeof(GET_PASSKEY));
      lifter->last_request_ = now;
    }
  }
}

void MyLifter::process_request_(uint32_t now) {
  if (this->pending_ == Request::NONE)
    return;
  // Need a real position from every lifter first: a move frame carries the average.
  if (!this->is_connected() || !this->all_fresh_(now)) {
    const uint32_t limit = this->pending_ == Request::PAIR ? this->connect_timeout_ * 2 : this->connect_timeout_;
    if (now - this->pending_since_ > limit) {
      const bool pairing = this->pending_ == Request::PAIR;
      this->pending_ = Request::NONE;
      for (auto *lifter : this->lifters_) {
        if (lifter->fresh_(now))
          continue;
        if (!lifter->notify_ready_) {
          this->set_status_("Can't connect to lifter %u (is the phone app open?)", lifter->number_);
        } else if (pairing && !lifter->authed_) {
          this->set_status_("Pairing timed out: lifter %u's button wasn't pressed", lifter->number_);
        } else {
          this->set_status_("Lifter %u isn't answering", lifter->number_);
        }
        break;
      }
      this->close_session_();
    }
    return;
  }

  const Request request = this->pending_;
  this->pending_ = Request::NONE;
  this->last_activity_ = now;
  switch (request) {
    case Request::RAISE:
      this->start_move_(MOVE_SMART_UP, now);
      break;
    case Request::LOWER:
      this->start_move_(MOVE_SMART_DOWN, now);
      break;
    case Request::JOG_UP:
      this->start_move_(MOVE_UP, now);
      break;
    case Request::JOG_DOWN:
      this->start_move_(MOVE_DOWN, now);
      break;
    case Request::CLEAR_ERROR: {
      static constexpr uint8_t CLEAR_ERROR[] = {CMD_CLEAR_ERROR, 0};
      for (auto *lifter : this->lifters_)
        lifter->write_(CLEAR_ERROR, sizeof(CLEAR_ERROR));
      this->level_fault_ = false;
      this->level_strikes_ = 0;
      this->set_status_("Errors cleared");
      break;
    }
    case Request::PAIR:
      this->set_status_("Paired");
      break;
    default:
      this->set_status_("Idle");
      break;
  }
}

void MyLifter::start_move_(MoveCode code, uint32_t now) {
  if (this->level_fault_) {
    this->set_status_("Blocked: lifters are out of level. Recalibrate in the phone app, then Clear Error");
    return;
  }
  for (auto *lifter : this->lifters_) {
    if (is_hard_error(lifter->state_.error)) {
      this->set_status_("Blocked: lifter %u: %s. Press Clear Error", lifter->number_,
                        error_to_string(lifter->state_.error));
      return;
    }
  }
  this->move_code_ = code;
  this->move_started_ = now;
  this->seen_moving_ = false;
  switch (code) {
    case MOVE_SMART_UP:
      this->set_status_("Raising");
      break;
    case MOVE_SMART_DOWN:
      this->set_status_("Lowering");
      break;
    default:
      this->set_status_(code == MOVE_UP ? "Jogging up" : "Jogging down");
      break;
  }
}

void MyLifter::supervise_move_(uint32_t now) {
  if (this->move_code_ == MOVE_STOP)
    return;
  this->last_activity_ = now;
  for (auto *lifter : this->lifters_) {
    if (!lifter->fresh_(now)) {
      char why[40];
      snprintf(why, sizeof(why), "lifter %u stopped answering", lifter->number_);
      this->fault_stop_(why);
      return;
    }
  }
  const uint32_t elapsed = now - this->move_started_;
  const bool smart = this->move_code_ == MOVE_SMART_UP || this->move_code_ == MOVE_SMART_DOWN;
  if (elapsed > this->max_move_time_) {
    this->fault_stop_("maximum move time reached");
  } else if (smart && !this->seen_moving_ && elapsed > SMART_START_TIMEOUT_MS) {
    this->fault_stop_("didn't move (already there, or no Smart Point set)");
  } else if (smart && this->seen_moving_ && !this->is_moving()) {
    this->finish_move_("Idle");
  } else if (!smart && elapsed >= this->jog_duration_) {
    this->finish_move_("Idle");
  }
}

void MyLifter::check_level_(uint32_t now) {
  if (this->lifters_.size() < 2)
    return;
  int64_t low = INT32_MAX, high = INT32_MIN;
  for (const auto *lifter : this->lifters_) {
    if (!lifter->replied_ || now - lifter->last_reply_ > LEVEL_MAX_AGE_MS)
      return;
    low = std::min<int64_t>(low, lifter->state_.position);
    high = std::max<int64_t>(high, lifter->state_.position);
  }
  if (high - low <= LEVEL_LIMIT) {
    this->level_strikes_ = 0;
  } else if (!this->level_fault_ && ++this->level_strikes_ >= LEVEL_STRIKES) {
    this->level_fault_ = true;
    this->fault_stop_("lifters are out of level. Recalibrate in the phone app");
  }
}

void MyLifter::on_lifter_disconnected_(Lifter *lifter) {
  if (this->move_code_ == MOVE_STOP)
    return;
  char why[32];
  snprintf(why, sizeof(why), "lifter %u disconnected", lifter->number_);
  this->fault_stop_(why);
}

void MyLifter::on_move_reply_(Lifter *lifter, uint8_t previous_error) {
  const uint8_t error = lifter->state_.error;
  if (error != previous_error && error != 0)
    ESP_LOGW(TAG, "Lifter %u reports %u: %s", lifter->number_, error, error_to_string(error));
  if (this->move_code_ == MOVE_STOP)
    return;
  if (lifter->state_.status == 1)
    this->seen_moving_ = true;
  // Warnings (e.g. resting at a Smart Point) can linger from the last move; only a new one ends this move.
  if (is_hard_error(error) || (error != 0 && error != previous_error)) {
    char why[64];
    snprintf(why, sizeof(why), "lifter %u: %s", lifter->number_, error_to_string(error));
    this->fault_stop_(why);
  }
}

void MyLifter::on_nack_(Lifter *lifter, uint8_t command, uint8_t reason) {
  if (command == CMD_PASSKEY && reason == NACK_PASSKEY_NOT_READY) {
    if (this->pending_ == Request::PAIR)
      this->set_status_("Press the pairing button on lifter %u", lifter->number_);
    return;
  }
  ESP_LOGW(TAG, "Lifter %u refused command 0x%02X (reason 0x%02X)", lifter->number_, command, reason);
  if (command == CMD_PASSKEY && reason == NACK_BAD_PASSKEY) {
    lifter->authed_ = false;
    lifter->passkey_rejected_ = true;
    if (this->pending_ != Request::PAIR) {
      this->pending_ = Request::NONE;
      this->set_status_("Lifter %u rejected its passkey. Pair again", lifter->number_);
    }
  } else if (command == CMD_MOVE && this->move_code_ != MOVE_STOP) {
    this->fault_stop_("a lifter refused the move command");
  }
}

void MyLifter::publish_(uint32_t now) {
#ifdef USE_BINARY_SENSOR
  if (this->moving_binary_sensor_ != nullptr)
    this->moving_binary_sensor_->publish_state(this->is_moving());
  if (this->connected_binary_sensor_ != nullptr)
    this->connected_binary_sensor_->publish_state(this->is_connected());
  if (this->paired_binary_sensor_ != nullptr)
    this->paired_binary_sensor_->publish_state(this->is_paired());
#endif
  if (this->last_publish_ != 0 && now - this->last_publish_ < PUBLISH_MS)
    return;
  this->last_publish_ = now;
#ifdef USE_TEXT_SENSOR
  if (this->status_text_sensor_ != nullptr && !this->status_text_sensor_->has_state())
    this->status_text_sensor_->publish_state(this->status_);
#endif
  for (auto *lifter : this->lifters_) {
#ifdef USE_TEXT_SENSOR
    if (auto *s = lifter->error_text_sensor_; s != nullptr) {
      const char *text = error_to_string(lifter->state_.error);
      if (!s->has_state() || s->state != text)
        s->publish_state(text);
    }
#endif
#ifdef USE_SENSOR
    if (!lifter->known_)
      continue;
    const auto publish = [](sensor::Sensor *s, float value) {
      if (s != nullptr && (!s->has_state() || s->get_raw_state() != value))
        s->publish_state(value);
    };
    // At rest the encoder flickers by a count or two; don't fill the history with that.
    if (auto *p = lifter->position_sensor_;
        p != nullptr && (lifter->state_.status == 1 || !p->has_state() ||
                         std::fabs(p->get_raw_state() - lifter->state_.position) > POSITION_JITTER))
      publish(p, lifter->state_.position);
    publish(lifter->load_sensor_, lifter->state_.load);
#endif
  }
}

}  // namespace esphome::mylifter

#endif  // USE_ESP32
