#pragma once

#include "DataBase.h"

// LPUSH

inline std::optional<DBErrors>
DataBase::List_LPush_Many(std::string_view key, std::span<std::string> values) {
  return Helper_ListPushMany<true>(key, values);
}

// RPUSH

inline std::optional<DBErrors>
DataBase::List_RPush_Many(std::string_view key, std::span<std::string> values) {
  return Helper_ListPushMany<false>(key, values);
}

// LPOP

inline std::expected<std::vector<std::string>, DBErrors>
DataBase::List_LPOP(std::string_view key, size_t given_count) {
  return Helper_ListPopN<true>(key, given_count);
}

inline std::expected<std::string, DBErrors>
DataBase::List_LPOP(std::string_view key) {
  auto r = Helper_ListPopN<true>(key, 1);
  if (!r)
    return std::unexpected(r.error());
  return std::move((*r)[0]);
}

// RPOP

inline std::expected<std::vector<std::string>, DBErrors>
DataBase::List_RPOP(std::string_view key, size_t given_count) {
  return Helper_ListPopN<false>(key, given_count);
}

inline std::expected<std::string, DBErrors>
DataBase::List_RPOP(std::string_view key) {
  auto r = Helper_ListPopN<false>(key, 1);
  if (!r)
    return std::unexpected(r.error());
  return std::move((*r)[0]);
}

// LLEN

inline std::expected<size_t, DBErrors>
DataBase::List_Len(std::string_view key) {
  auto fetched = Helper_FetchAs<ListCase>(key);
  if (!fetched)
    return std::unexpected(fetched.error());
  return fetched->case_ptr->value.size();
}

// LRANGE

inline std::expected<std::vector<std::string>, DBErrors>
DataBase::List_LRange(std::string_view key, int start, int end) {
  auto fetched = Helper_FetchAs<ListCase>(key);
  if (!fetched)
    return std::unexpected(fetched.error());

  ListCase* list_ptr = fetched->case_ptr;
  int size = static_cast<int>(list_ptr->value.size());

  int norm_start = start < 0 ? start + size : start;
  int norm_end = end < 0 ? end + size : end;

  norm_start = std::max(norm_start, 0);
  norm_end = std::min(norm_end, size - 1);

  if (norm_start > norm_end)
    return std::vector<std::string>{};

  return std::vector<std::string>(list_ptr->value.begin() + norm_start,
                                  list_ptr->value.begin() + norm_end + 1);
}

// LINDEX

inline std::expected<std::string, DBErrors>
DataBase::List_LIndex(std::string_view key, int index) {
  auto fetched = Helper_FetchAs<ListCase>(key);
  if (!fetched)
    return std::unexpected(fetched.error());

  ListCase* list_ptr = fetched->case_ptr;
  int size = static_cast<int>(list_ptr->value.size());
  int normalized = index < 0 ? index + size : index;

  if (normalized < 0 or normalized >= size)
    return std::unexpected(INDEX_OUT_OF_RANGE);

  return list_ptr->value[normalized];
}

// LSET

inline std::optional<DBErrors>
DataBase::List_LSet(std::string_view key, int index, std::string value) {
  auto fetched = Helper_FetchAs<ListCase>(key);
  if (!fetched)
    return fetched.error();

  ListCase* list_ptr = fetched->case_ptr;
  Cell* cell = fetched->cell;
  int size = static_cast<int>(list_ptr->value.size());
  int normalized = index < 0 ? index + size : index;

  if (normalized < 0 or normalized >= size)
    return INDEX_OUT_OF_RANGE;

  size_t old_cap = list_ptr->value[normalized].capacity();
  size_t new_cap_estimate = value.capacity();
  if (new_cap_estimate > old_cap) {
    if (!Helper_TryReserveDelta(new_cap_estimate - old_cap))
      return BASE_OVER_FLOW;
  }

  std::ptrdiff_t delta =
      list_ptr->set_at_cost(static_cast<size_t>(normalized), std::move(value));
  Helper_ApplyDelta(*cell, delta);
  return std::nullopt;
}

// LINSERT

inline std::optional<DBErrors>
DataBase::List_LInsert(std::string_view key, bool before,
                       std::string_view pivot, std::string value) {
  auto fetched = Helper_FetchAs<ListCase>(key);
  if (!fetched)
    return fetched.error();

  ListCase* list_ptr = fetched->case_ptr;
  Cell* cell = fetched->cell;

  auto pivot_iter =
      std::find(list_ptr->value.begin(), list_ptr->value.end(), pivot);
  if (pivot_iter == list_ptr->value.end())
    return ELEMENT_NOT_FOUND;

  size_t est = sizeof(std::string) + value.capacity();
  if (!Helper_TryReserveDelta(est))
    return BASE_OVER_FLOW;

  auto insertion_pos = before ? pivot_iter : pivot_iter + 1;
  Helper_Apply(*cell,
               list_ptr->insert_at_cost(insertion_pos, std::move(value)));
  return std::nullopt;
}
