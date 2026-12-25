#pragma once

#include <Arduino.h>

class Diagnostics {
public:
  void clear();
  void setTemporary(const String &message, uint32_t durationMs = 10000);
  void setFatal(const String &message);
  bool active();
  bool fatal() const;
  String displayMessage(const String &normalTitle);

private:
  String _message;
  uint32_t _expiresAt = 0;
  uint32_t _durationMs = 10000;
  bool _active = false;
  bool _fatal = false;
  bool _timerStarted = false;
};

extern Diagnostics diagnostics;
