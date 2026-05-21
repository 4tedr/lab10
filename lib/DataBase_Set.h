#pragma once

#include "DataBase.h"

// SADD

inline std::expected<size_t, DBErrors>
DataBase::Set_SAdd_Many(std::string_view key, std::span<std::string> members) {
  if (members.empty())
    return 0;

  auto opened = Helper_OpenOrCreate<SetCase>(key);
  if (!opened)
    return std::unexpected(opened.error());
  auto [handle, created] = *opened;

  size_t est = 0;
  for (const auto& m : members)
    est += sizeof(std::string) + m.capacity();

  if (!Helper_TryReserveDelta(est)) {
    if (created)
      Helper_RollbackEmpty(key);
    return std::unexpected(BASE_OVER_FLOW);
  }

  if (members.size() >= 2)
    handle.case_ptr->value.reserve(handle.case_ptr->value.size()
                                   + members.size());

  size_t added = 0;
  for (auto& m : members) {
    size_t cost = handle.case_ptr->add_cost(std::move(m));
    if (cost) {
      Helper_Apply(*handle.cell, cost);
      ++added;
    }
  }
  return added;
}

// SREM

inline std::expected<size_t, DBErrors>
DataBase::Set_SRem_Many(std::string_view key,
                        std::span<const std::string> members) {
  auto fetched = Helper_FetchAs<SetCase>(key);
  if (!fetched) {
    if (fetched.error() == KEY_NOTFOUND)
      return 0;
    return std::unexpected(fetched.error());
  }

  SetCase* set_ptr = fetched->case_ptr;
  Cell* cell = fetched->cell;

  size_t removed = 0;
  for (const auto& m : members) {
    size_t cost = set_ptr->remove_cost(m);
    if (cost) {
      Helper_Reduce(*cell, cost);
      ++removed;
    }
  }

  if (set_ptr->value.empty())
    Helper_EraseIterator(_data_base.find(key));

  return removed;
}

// SISMEMBER

inline std::expected<bool, DBErrors>
DataBase::Set_SIsMember(std::string_view key, std::string_view value) {
  auto fetched = Helper_FetchAs<SetCase>(key);
  if (!fetched) {
    if (fetched.error() == KEY_NOTFOUND)
      return false;
    return std::unexpected(fetched.error());
  }
  return fetched->case_ptr->value.contains(value);
}

// SMEMBERS

inline std::expected<std::vector<std::string>, DBErrors>
DataBase::Set_SMembers(std::string_view key) {
  auto fetched = Helper_FetchAs<SetCase>(key);
  if (!fetched) {
    if (fetched.error() == KEY_NOTFOUND)
      return std::vector<std::string>{};
    return std::unexpected(fetched.error());
  }

  std::vector<std::string> out;
  out.reserve(fetched->case_ptr->value.size());
  for (const auto& s : fetched->case_ptr->value)
    out.push_back(s);
  return out;
}

// SCARD

inline std::expected<size_t, DBErrors>
DataBase::Set_SCard(std::string_view key) {
  auto fetched = Helper_FetchAs<SetCase>(key);
  if (!fetched) {
    if (fetched.error() == KEY_NOTFOUND)
      return 0;
    return std::unexpected(fetched.error());
  }
  return fetched->case_ptr->value.size();
}

// SUNION

inline std::expected<TransparentStringSet, DBErrors>
DataBase::Set_SUnion_Many(std::span<const std::string> keys) {
  auto sets = Helper_GatherSetsImpl(keys);
  if (!sets)
    return std::unexpected(sets.error());

  TransparentStringSet out;
  for (auto* s : *sets)
    if (s)
      out.insert(s->begin(), s->end());
  return out;
}

// SINTER

inline std::expected<TransparentStringSet, DBErrors>
DataBase::Set_SIntern_Many(std::span<const std::string> keys) {
  auto sets = Helper_GatherSetsImpl(keys);
  if (!sets)
    return std::unexpected(sets.error());

  TransparentStringSet out;
  if (sets->empty())
    return out;
  for (auto* s : *sets)
    if (!s)
      return out;

  size_t smallest = 0;
  for (size_t i = 1; i < sets->size(); ++i)
    if ((*sets)[i]->size() < (*sets)[smallest]->size())
      smallest = i;

  const auto* base = (*sets)[smallest];
  out.reserve(base->size());

  for (const auto& v : *base) {
    bool in_all = true;
    for (size_t i = 0; i < sets->size(); ++i) {
      if (i == smallest)
        continue;
      if (!(*sets)[i]->contains(v)) {
        in_all = false;
        break;
      }
    }
    if (in_all)
      out.insert(v);
  }
  return out;
}

// SDIFF

inline std::expected<TransparentStringSet, DBErrors>
DataBase::Set_SDiff_Many(std::span<const std::string> keys) {
  auto sets = Helper_GatherSetsImpl(keys);
  if (!sets)
    return std::unexpected(sets.error());

  TransparentStringSet out;
  if (sets->empty() or !(*sets)[0])
    return out;

  out.reserve((*sets)[0]->size());
  for (const auto& v : *(*sets)[0]) {
    bool excluded = false;
    for (size_t i = 1; i < sets->size(); ++i) {
      const auto* s = (*sets)[i];
      if (s and s->contains(v)) {
        excluded = true;
        break;
      }
    }
    if (!excluded)
      out.insert(v);
  }
  return out;
}

// SMOVE

inline std::expected<bool, DBErrors>
DataBase::Set_SMove(std::string_view source, std::string_view dest,
                    std::string_view member) {
  auto src = Helper_FetchAs<SetCase>(source);
  if (!src) {
    if (src.error() == KEY_NOTFOUND)
      return false;
    return std::unexpected(src.error());
  }
  auto src_iter = src->case_ptr->value.find(member);
  if (src_iter == src->case_ptr->value.end())
    return false;

  auto dest_opt = Helper_FindOptionalSet(dest);
  if (!dest_opt)
    return std::unexpected(dest_opt.error());

  auto node_handle = src->case_ptr->value.extract(src_iter);
  size_t cost = sizeof(std::string) + node_handle.value().capacity();
  Helper_Reduce(*src->cell, cost);
  bool src_empty = src->case_ptr->value.empty();

  if (dest_opt->set_ptr) {
    Helper_SMoveDeposit(*dest_opt->set_ptr, *dest_opt->cell,
                        std::move(node_handle));
  } else {
    auto err = Helper_SMoveCreateDest(dest, *src->case_ptr, *src->cell,
                                      std::move(node_handle), cost);
    if (err)
      return std::unexpected(*err);
  }

  if (src_empty) {
    if (auto it_s = _data_base.find(source); it_s != _data_base.end())
      Helper_EraseIterator(it_s);
  }
  return true;
}
