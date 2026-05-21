#pragma once

#include "DataBase.h"

// SET

inline std::optional<DBErrors>
DataBase::Set_String(std::string_view key, std::string value) {
  StringCase node;
  size_t payload = node.init_cost(std::move(value));

  Cell cell;
  cell.data_size = sizeof(Cell) + payload;
  cell.body = std::move(node);

  if (!Helper_Insert(key, std::move(cell)))
    return BASE_OVER_FLOW;
  return std::nullopt;
}

// GET

inline std::expected<std::string, DBErrors>
DataBase::Get_String(std::string_view key) {
  auto fetched = Helper_FetchAs<StringCase>(key);
  if (!fetched)
    return std::unexpected(fetched.error());
  return fetched->case_ptr->value;
}

// STRLEN

inline std::expected<size_t, DBErrors>
DataBase::StrLen_String(std::string_view key) {
  auto fetched = Helper_FetchAs<StringCase>(key);
  if (!fetched)
    return std::unexpected(fetched.error());
  return fetched->case_ptr->value.size();
}

// APPEND

inline std::expected<bool, DBErrors>
DataBase::Append_String(std::string_view key, std::string_view value) {
  auto fetched = Helper_FetchAs<StringCase>(key);
  if (!fetched)
    return std::unexpected(fetched.error());

  std::ptrdiff_t delta = fetched->case_ptr->append_cost(value);
  Helper_ApplyDelta(*fetched->cell, delta);
  return true;
}

// EXPIRE

inline std::expected<bool, DBErrors>
DataBase::Expire_String(std::string_view key, long long seconds) {
  auto it = _data_base.find(key);
  if (it == _data_base.end() or !Helper_IsAlive(it))
    return std::unexpected(KEY_NOTFOUND);

  it->second.expire = SteadyClock::now() + std::chrono::seconds{seconds};
  return true;
}

// TTL

inline std::expected<std::optional<SteadyClock::time_point>, DBErrors>
DataBase::TTL_String(std::string_view key) {
  auto it = _data_base.find(key);
  if (it == _data_base.end() or !Helper_IsAlive(it))
    return std::unexpected(KEY_NOTFOUND);
  return it->second.expire;
}
