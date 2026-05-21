#pragma once

#include "DataBase.h"

// TYPE

inline std::string_view DataBase::type(std::string_view key) {
  auto it = _data_base.find(key);
  if (it == _data_base.end() or !Helper_IsAlive(it))
    return "none";
  return std::visit([](const auto& c) { return c.type_name; }, it->second.body);
}

// DEL

inline std::vector<bool>
DataBase::Global_Del_Many(std::span<const std::string> keys) {
  std::vector<bool> answer;
  answer.reserve(keys.size());
  for (const auto& key : keys) {
    auto it = _data_base.find(key);
    if (it == _data_base.end() or !Helper_IsAlive(it)) {
      answer.push_back(false);
      continue;
    }
    Helper_EraseIterator(it);
    answer.push_back(true);
  }
  return answer;
}

// EXISTS

inline std::vector<bool>
DataBase::Global_Exists_Many(std::span<const std::string> keys) {
  std::vector<bool> answer;
  answer.reserve(keys.size());
  for (const auto& key : keys) {
    auto it = _data_base.find(key);
    answer.push_back(it != _data_base.end() and Helper_IsAlive(it));
  }
  return answer;
}

// KEYS

inline std::vector<std::string>
DataBase::Global_Keys(std::string_view pattern) {
  std::vector<std::string> out;

  if (pattern == "*") {
    out.reserve(_data_base.size());
    auto now = SteadyClock::now();
    for (auto it = _data_base.begin(); it != _data_base.end();) {
      const auto& expire = it->second.expire;
      if (expire.has_value() and *expire <= now) {
        it = Helper_EraseIterator(it);
        continue;
      }
      out.push_back(it->first);
      ++it;
    }
    return out;
  }

  if (IsLiteralPattern(pattern)) {
    auto it = _data_base.find(pattern);
    if (it != _data_base.end() and Helper_IsAlive(it))
      out.push_back(it->first);
    return out;
  }

  auto now = SteadyClock::now();
  for (auto it = _data_base.begin(); it != _data_base.end();) {
    const auto& expire = it->second.expire;
    if (expire.has_value() and *expire <= now) {
      it = Helper_EraseIterator(it);
      continue;
    }
    if (MatchPattern(pattern, it->first))
      out.push_back(it->first);
    ++it;
  }
  return out;
}

// FLUSHDB

inline void DataBase::Global_Flush() {
  _data_base.clear();
  _current_memory = 0;
}

// CONFIG SET

inline bool DataBase::Global_ConfigSet(size_t bytes) {
  if (bytes == 0) {
    _max_memory.reset();
    return true;
  }
  if (_current_memory <= bytes) {
    _max_memory = bytes;
    return true;
  }
  Helper_ClearExpired();
  if (_current_memory <= bytes) {
    _max_memory = bytes;
    return true;
  }
  return false;
}

// MEMORY USAGE

inline size_t DataBase::Global_MemoryUsage(std::string_view key) {
  auto it = _data_base.find(key);
  if (it == _data_base.end() or !Helper_IsAlive(it))
    return 0;
  return it->second.data_size;
}
