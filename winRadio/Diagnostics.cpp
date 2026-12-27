#include "Diagnostics.h"

Diagnostics diagnostics;

void Diagnostics::clear() {
  _message = "";
  _expiresAt = 0;
  _durationMs = 10000;
  _active = false;
  _fatal = false;
  _timerStarted = false;
}

void Diagnostics::setTemporary(const String &message, uint32_t durationMs) {
  _message = message;
  _expiresAt = 0;
  _durationMs = durationMs;
  _active = true;
  _fatal = false;
  _timerStarted = false;
}

void Diagnostics::setFatal(const String &message) {
  _message = message;
  _expiresAt = 0;
  _active = true;
  _fatal = true;
  _timerStarted = false;
}

bool Diagnostics::active() {
  if (_active && !_fatal) {
    if (!_timerStarted) {
      _expiresAt = millis() + _durationMs;
      _timerStarted = true;
    } else if ((int32_t)(millis() - _expiresAt) >= 0) {
      clear();
    }
  }
  return _active;
}

bool Diagnostics::fatal() const {
  return _active && _fatal;
}

String Diagnostics::displayMessage(const String &normalTitle) {
  return active() ? _message : normalTitle;
}
