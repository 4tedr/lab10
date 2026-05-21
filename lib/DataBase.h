#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <expected>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

using SteadyClock = std::chrono::steady_clock;

enum DBErrors {
  WRONG_TYPE,
  KEY_EXPIRED,
  KEY_NOTFOUND,
  INDEX_OUT_OF_RANGE,
  ELEMENT_NOT_FOUND,
  BASE_OVER_FLOW,
  SYNTAX_ERROR
};

struct StringHash {
  using is_transparent = void;
  size_t operator()(std::string_view sv) const noexcept {
    return std::hash<std::string_view>{}(sv);
  }
};

// PATTERN

inline bool MatchCharClass(std::string_view pat, size_t pos, char ch,
                           size_t& out_end) {
  size_t e = pos + 1;
  bool negate = false;
  if (e < pat.size() and pat[e] == '^') {
    negate = true;
    ++e;
  }
  bool m = false;
  while (e < pat.size() and pat[e] != ']') {
    if (e + 2 < pat.size() and pat[e + 1] == '-' and pat[e + 2] != ']') {
      if (ch >= pat[e] and ch <= pat[e + 2])
        m = true;
      e += 3;
    } else {
      if (ch == pat[e])
        m = true;
      ++e;
    }
  }
  if (e < pat.size())
    ++e;
  out_end = e;
  return m != negate;
}

inline bool MatchOneChar(std::string_view pat, size_t pi, std::string_view str,
                         size_t si, size_t& out_new_pi) {
  if (pi >= pat.size())
    return false;
  char pc = pat[pi];
  if (pc == '\\' and pi + 1 < pat.size()) {
    if (pat[pi + 1] == str[si]) {
      out_new_pi = pi + 2;
      return true;
    }
    return false;
  }
  if (pc == '?') {
    out_new_pi = pi + 1;
    return true;
  }
  if (pc == '[') {
    size_t end_pos;
    bool ok = MatchCharClass(pat, pi, str[si], end_pos);
    out_new_pi = end_pos;
    return ok;
  }
  if (pc == str[si]) {
    out_new_pi = pi + 1;
    return true;
  }
  return false;
}

inline bool MatchPattern(std::string_view pat, std::string_view str) {
  size_t pi = 0, si = 0;
  size_t star_pi = static_cast<size_t>(-1), star_si = 0;

  while (si < str.size()) {
    if (pi < pat.size() and pat[pi] == '*') {
      star_pi = pi++;
      star_si = si;
      continue;
    }
    size_t new_pi = pi;
    if (MatchOneChar(pat, pi, str, si, new_pi)) {
      pi = new_pi;
      ++si;
    } else if (star_pi != static_cast<size_t>(-1)) {
      pi = star_pi + 1;
      si = ++star_si;
    } else {
      return false;
    }
  }
  while (pi < pat.size() and pat[pi] == '*')
    ++pi;
  return pi == pat.size();
}

inline bool IsLiteralPattern(std::string_view pat) {
  for (char c : pat)
    if (c == '*' or c == '?' or c == '[' or c == '\\')
      return false;
  return true;
}

// GEO

inline double GeoHaversineKm(double lon1, double lat1, double lon2,
                             double lat2) {
  constexpr double R_KM = 6372.8;
  constexpr double PI = 3.14159265358979323846;
  auto rad = [](double d) { return d * PI / 180.0; };
  double dlat = rad(lat2 - lat1);
  double dlon = rad(lon2 - lon1);
  double s1 = std::sin(dlat / 2);
  double s2 = std::sin(dlon / 2);
  double a = s1 * s1 + std::cos(rad(lat1)) * std::cos(rad(lat2)) * s2 * s2;
  return 2 * R_KM * std::asin(std::sqrt(a));
}

inline double GeoUnitToKmFactor(std::string_view unit) {
  if (unit == "m")
    return 0.001;
  if (unit == "km")
    return 1.0;
  if (unit == "mi")
    return 1.609344;
  if (unit == "ft")
    return 0.0003048;
  return std::numeric_limits<double>::quiet_NaN();
}

// GEO PUBLIC

struct GeoEntry {
  double lon;
  double lat;
  std::string member;
};

struct GeoSearchOptions {
  double lon;
  double lat;
  double radius;
  std::string unit = "m";
  bool asc = true;
  std::optional<size_t> count = std::nullopt;
};

struct GeoFound {
  std::string member;
  double lon;
  double lat;
  double dist;
};

using TransparentStringSet =
    std::unordered_set<std::string, StringHash, std::equal_to<>>;
template <typename V>
using TransparentStringMap =
    std::unordered_map<std::string, V, StringHash, std::equal_to<>>;

// STRING CASE

struct StringCase {
  std::string value;
  static constexpr std::string_view type_name = "string";

  template <typename S>
  size_t init_cost(S&& s) {
    value = std::forward<S>(s);
    return value.capacity();
  }

  std::ptrdiff_t append_cost(std::string_view s) {
    size_t old_cap = value.capacity();
    value.append(s);
    return static_cast<std::ptrdiff_t>(value.capacity())
           - static_cast<std::ptrdiff_t>(old_cap);
  }
};

// LIST CASE

struct ListCase {
  std::deque<std::string> value;
  static constexpr std::string_view type_name = "list";

  size_t push_back_cost(std::string s) {
    value.push_back(std::move(s));
    return sizeof(std::string) + value.back().capacity();
  }

  size_t push_front_cost(std::string s) {
    value.push_front(std::move(s));
    return sizeof(std::string) + value.front().capacity();
  }

  size_t pop_front_cost() {
    size_t cost = sizeof(std::string) + value.front().capacity();
    value.pop_front();
    return cost;
  }

  size_t pop_back_cost() {
    size_t cost = sizeof(std::string) + value.back().capacity();
    value.pop_back();
    return cost;
  }

  template <typename S>
  std::ptrdiff_t set_at_cost(size_t i, S&& s) {
    size_t old_cost = sizeof(std::string) + value[i].capacity();
    value[i] = std::forward<S>(s);
    size_t new_cost = sizeof(std::string) + value[i].capacity();
    return static_cast<std::ptrdiff_t>(new_cost)
           - static_cast<std::ptrdiff_t>(old_cost);
  }

  template <typename It, typename S>
  size_t insert_at_cost(It it, S&& s) {
    auto inserted = value.insert(it, std::forward<S>(s));
    return sizeof(std::string) + inserted->capacity();
  }
};

// SET CASE

struct SetCase {
  TransparentStringSet value;
  static constexpr std::string_view type_name = "set";

  size_t add_cost(std::string s) {
    auto [it, ok] = value.insert(std::move(s));
    if (!ok)
      return 0;
    return sizeof(std::string) + it->capacity();
  }

  size_t remove_cost(std::string_view s) {
    auto it = value.find(s);
    if (it == value.end())
      return 0;
    size_t cost = sizeof(std::string) + it->capacity();
    value.erase(it);
    return cost;
  }
};

// GEO CASE

struct GeoCase {
  TransparentStringMap<std::pair<double, double>> value;
  std::unordered_map<int64_t, std::vector<std::string_view>> grid;
  static constexpr double CELL_DEG = 1.0;
  static constexpr std::string_view type_name = "zset";

  int64_t cell_key(double lon, double lat) const {
    auto lon_bin = static_cast<int32_t>(std::floor(lon / CELL_DEG));
    auto lat_bin = static_cast<int32_t>(std::floor(lat / CELL_DEG));
    return (static_cast<int64_t>(lat_bin) << 32)
           | static_cast<uint32_t>(lon_bin);
  }

  std::pair<size_t, bool> add_cost(std::string member, double lon, double lat) {
    auto [it, ok] = value.try_emplace(std::move(member), std::pair{lon, lat});
    if (!ok)
      it->second = {lon, lat};
    grid[cell_key(lon, lat)].push_back(std::string_view{it->first});
    if (!ok)
      return {0, false};
    return {sizeof(std::string) + it->first.capacity()
                + sizeof(std::pair<double, double>),
            true};
  }
};

// CELL

using CaseVariant = std::variant<StringCase, ListCase, SetCase, GeoCase>;

struct Cell {
  size_t data_size = sizeof(Cell);
  std::optional<SteadyClock::time_point> expire = std::nullopt;
  CaseVariant body;
};

// DATABASE

class DataBase {
 private:
  std::optional<size_t> _max_memory;
  size_t _current_memory = 0;

  using StorageType =
      std::unordered_map<std::string, Cell, StringHash, std::equal_to<>>;
  StorageType _data_base;

  template <typename Case>
  struct Handle {
    Case* case_ptr;
    Cell* cell;
  };

  // HELPERS

  template <typename It>
  It Helper_EraseIterator(It it) {
    _current_memory -= it->second.data_size;
    return _data_base.erase(it);
  }

  template <typename It>
  bool Helper_IsAlive(It it) {
    const auto& expire = it->second.expire;
    if (expire.has_value() and *expire <= SteadyClock::now()) {
      Helper_EraseIterator(it);
      return false;
    }
    return true;
  }

  void Helper_ClearExpired() {
    auto now = SteadyClock::now();
    for (auto it = _data_base.begin(); it != _data_base.end();) {
      const auto& expire = it->second.expire;
      if (expire.has_value() and *expire <= now)
        it = Helper_EraseIterator(it);
      else
        ++it;
    }
  }

  bool Helper_Fits(size_t projected) const {
    return !_max_memory.has_value() or projected <= *_max_memory;
  }

  bool Helper_TryReserveDelta(size_t delta) {
    size_t projected = _current_memory + delta;
    if (Helper_Fits(projected))
      return true;
    Helper_ClearExpired();
    projected = _current_memory + delta;
    return Helper_Fits(projected);
  }

  void Helper_Apply(Cell& cell, size_t cost) {
    cell.data_size += cost;
    _current_memory += cost;
  }

  void Helper_Reduce(Cell& cell, size_t cost) {
    cell.data_size -= cost;
    _current_memory -= cost;
  }

  void Helper_ApplyDelta(Cell& cell, std::ptrdiff_t delta) {
    if (delta >= 0)
      Helper_Apply(cell, static_cast<size_t>(delta));
    else
      Helper_Reduce(cell, static_cast<size_t>(-delta));
  }

  bool Helper_Insert(std::string_view key, Cell new_cell) {
    size_t new_size = new_cell.data_size;
    auto it = _data_base.find(key);
    size_t old_size = (it != _data_base.end()) ? it->second.data_size : 0;

    auto projected = [&](size_t old) {
      size_t base = (old > _current_memory) ? 0 : (_current_memory - old);
      return base + new_size;
    };

    size_t projected_memory = projected(old_size);
    if (!Helper_Fits(projected_memory)) {
      Helper_ClearExpired();
      it = _data_base.find(key);
      old_size = (it != _data_base.end()) ? it->second.data_size : 0;
      projected_memory = projected(old_size);
      if (!Helper_Fits(projected_memory))
        return false;
    }

    if (it != _data_base.end())
      it->second = std::move(new_cell);
    else
      _data_base.emplace(std::string{key}, std::move(new_cell));
    _current_memory = projected_memory;
    return true;
  }

  template <typename Case>
  std::expected<Handle<Case>, DBErrors> Helper_FetchAs(std::string_view key) {
    auto it = _data_base.find(key);
    if (it == _data_base.end())
      return std::unexpected(KEY_NOTFOUND);
    if (!Helper_IsAlive(it))
      return std::unexpected(KEY_NOTFOUND);
    if (auto* case_ptr = std::get_if<Case>(&it->second.body))
      return Handle<Case>{case_ptr, &it->second};
    return std::unexpected(WRONG_TYPE);
  }

  template <typename Case>
  std::expected<std::pair<Handle<Case>, bool>, DBErrors>
  Helper_OpenOrCreate(std::string_view key) {
    auto it = _data_base.find(key);
    if (it != _data_base.end() and Helper_IsAlive(it)) {
      auto* case_ptr = std::get_if<Case>(&it->second.body);
      if (!case_ptr)
        return std::unexpected(WRONG_TYPE);
      return std::pair{Handle<Case>{case_ptr, &it->second}, false};
    }
    if (!Helper_TryReserveDelta(sizeof(Cell)))
      return std::unexpected(BASE_OVER_FLOW);
    Cell new_cell;
    new_cell.data_size = sizeof(Cell);
    new_cell.body = Case{};
    auto [new_it, _] =
        _data_base.emplace(std::string{key}, std::move(new_cell));
    _current_memory += sizeof(Cell);
    return std::pair{
        Handle<Case>{std::get_if<Case>(&new_it->second.body), &new_it->second},
        true};
  }

  void Helper_RollbackEmpty(std::string_view key) {
    auto it = _data_base.find(key);
    if (it == _data_base.end())
      return;
    if (it->second.data_size == sizeof(Cell))
      Helper_EraseIterator(it);
  }

  std::expected<std::vector<const TransparentStringSet*>, DBErrors>
  Helper_GatherSetsImpl(std::span<const std::string> keys) {
    std::vector<const TransparentStringSet*> sets;
    sets.reserve(keys.size());
    for (const auto& key : keys) {
      auto it = _data_base.find(key);
      if (it == _data_base.end() or !Helper_IsAlive(it)) {
        sets.push_back(nullptr);
        continue;
      }
      if (auto* set_ptr = std::get_if<SetCase>(&it->second.body))
        sets.push_back(&set_ptr->value);
      else
        return std::unexpected(WRONG_TYPE);
    }
    return sets;
  }

  // SMOVE HELPERS

  template <typename NodeT>
  void Helper_SMoveDeposit(SetCase& dest, Cell& dest_cell, NodeT node) {
    auto inserted = dest.value.insert(std::move(node));
    if (inserted.inserted) {
      size_t add_cost = sizeof(std::string) + inserted.position->capacity();
      Helper_Apply(dest_cell, add_cost);
    }
  }

  template <typename NodeT>
  std::optional<DBErrors> Helper_SMoveCreateDest(std::string_view dest,
                                                 SetCase& src, Cell& src_cell,
                                                 NodeT node, size_t cost) {
    if (!Helper_TryReserveDelta(sizeof(Cell) + cost)) {
      src.value.insert(std::move(node));
      Helper_Apply(src_cell, cost);
      return BASE_OVER_FLOW;
    }
    Cell fresh_cell;
    fresh_cell.data_size = sizeof(Cell);
    fresh_cell.body = SetCase{};
    auto [new_it, _] =
        _data_base.emplace(std::string{dest}, std::move(fresh_cell));
    _current_memory += sizeof(Cell);

    auto* new_set_ptr = std::get_if<SetCase>(&new_it->second.body);
    auto inserted = new_set_ptr->value.insert(std::move(node));
    size_t add_cost = sizeof(std::string) + inserted.position->capacity();
    Helper_Apply(new_it->second, add_cost);
    return std::nullopt;
  }

  // LIST HELPERS

  template <bool FromFront>
  std::expected<std::vector<std::string>, DBErrors>
  Helper_ListPopN(std::string_view key, size_t given_count) {
    if (given_count == 0)
      return std::unexpected(INDEX_OUT_OF_RANGE);
    auto fetched = Helper_FetchAs<ListCase>(key);
    if (!fetched)
      return std::unexpected(fetched.error());
    ListCase* list_ptr = fetched->case_ptr;
    Cell* cell = fetched->cell;
    if (list_ptr->value.empty()) {
      Helper_EraseIterator(_data_base.find(key));
      return std::unexpected(KEY_NOTFOUND);
    }
    size_t count = std::min(given_count, list_ptr->value.size());
    std::vector<std::string> popped;
    popped.reserve(count);
    for (size_t i = 0; i < count; ++i) {
      size_t cost;
      if constexpr (FromFront) {
        cost = sizeof(std::string) + list_ptr->value.front().capacity();
        popped.push_back(std::move(list_ptr->value.front()));
        list_ptr->value.pop_front();
      } else {
        cost = sizeof(std::string) + list_ptr->value.back().capacity();
        popped.push_back(std::move(list_ptr->value.back()));
        list_ptr->value.pop_back();
      }
      Helper_Reduce(*cell, cost);
    }
    if (list_ptr->value.empty())
      Helper_EraseIterator(_data_base.find(key));
    return popped;
  }

  template <bool ToFront>
  std::optional<DBErrors> Helper_ListPushMany(std::string_view key,
                                              std::span<std::string> values) {
    if (values.empty())
      return std::nullopt;
    auto opened = Helper_OpenOrCreate<ListCase>(key);
    if (!opened)
      return opened.error();
    auto [handle, created] = *opened;
    size_t est = 0;
    for (const auto& v : values)
      est += sizeof(std::string) + v.capacity();
    if (!Helper_TryReserveDelta(est)) {
      if (created)
        Helper_RollbackEmpty(key);
      return BASE_OVER_FLOW;
    }
    for (auto& v : values) {
      size_t cost = ToFront ? handle.case_ptr->push_front_cost(std::move(v))
                            : handle.case_ptr->push_back_cost(std::move(v));
      Helper_Apply(*handle.cell, cost);
    }
    return std::nullopt;
  }

  // SET HELPERS

  struct OptionalSet {
    SetCase* set_ptr = nullptr;
    Cell* cell = nullptr;
  };

  std::expected<OptionalSet, DBErrors>
  Helper_FindOptionalSet(std::string_view key) {
    auto it = _data_base.find(key);
    if (it == _data_base.end() or !Helper_IsAlive(it))
      return OptionalSet{};
    auto* set_ptr = std::get_if<SetCase>(&it->second.body);
    if (!set_ptr)
      return std::unexpected(WRONG_TYPE);
    return OptionalSet{set_ptr, &it->second};
  }

  // GEO HELPERS

  std::optional<DBErrors>
  Helper_ValidateGeoCoords(std::span<const GeoEntry> entries) {
    for (const auto& e : entries) {
      if (e.lon < -180.0 or e.lon > 180.0 or e.lat < -85.05112878
          or e.lat > 85.05112878)
        return SYNTAX_ERROR;
    }
    return std::nullopt;
  }

  size_t Helper_GeoEstimateCost(std::span<const GeoEntry> entries) {
    size_t est = 0;
    for (const auto& e : entries)
      est += sizeof(std::string) + e.member.capacity()
             + sizeof(std::pair<double, double>);
    return est;
  }

  size_t Helper_GeoInsertEntries(Handle<GeoCase> handle,
                                 std::span<GeoEntry> entries) {
    size_t added = 0;
    for (auto& e : entries) {
      auto [cost, inserted] =
          handle.case_ptr->add_cost(std::move(e.member), e.lon, e.lat);
      if (cost)
        Helper_Apply(*handle.cell, cost);
      if (inserted)
        ++added;
    }
    return added;
  }

  std::expected<std::vector<GeoFound>, DBErrors>
  Helper_GeoSearchFromMaybeSource(std::string_view source,
                                  const GeoSearchOptions& opt) {
    auto fetched = Helper_FetchAs<GeoCase>(source);
    if (!fetched) {
      if (fetched.error() == KEY_NOTFOUND)
        return std::vector<GeoFound>{};
      return std::unexpected(fetched.error());
    }
    return Helper_GeoSearch(*fetched->case_ptr, opt);
  }

  Cell Helper_BuildGeoCellFromFound(std::vector<GeoFound>&& found) {
    GeoCase node;
    node.value.reserve(found.size());
    size_t payload = 0;
    for (auto& f : found) {
      auto [cost, _] = node.add_cost(std::move(f.member), f.lon, f.lat);
      payload += cost;
    }
    Cell cell;
    cell.data_size = sizeof(Cell) + payload;
    cell.body = std::move(node);
    return cell;
  }

  // GEO SEARCH HELPERS

  struct GeoSearchBox {
    int32_t center_lon_bin;
    int32_t center_lat_bin;
    int reach;
  };

  GeoSearchBox Helper_GeoMakeBox(double lon, double lat, double radius_km) {
    GeoSearchBox box;
    box.center_lon_bin =
        static_cast<int32_t>(std::floor(lon / GeoCase::CELL_DEG));
    box.center_lat_bin =
        static_cast<int32_t>(std::floor(lat / GeoCase::CELL_DEG));
    box.reach = static_cast<int>(std::ceil(radius_km / 60.0)) + 1;
    return box;
  }

  std::vector<GeoFound> Helper_GeoCollectInBox(const GeoCase& geo,
                                               const GeoSearchBox& box,
                                               const GeoSearchOptions& opt,
                                               double km_per_unit) {
    double radius_km = opt.radius * km_per_unit;
    std::vector<GeoFound> found;
    std::unordered_set<std::string_view> seen;

    for (int delta_lat = -box.reach; delta_lat <= box.reach; ++delta_lat) {
      for (int delta_lon = -box.reach; delta_lon <= box.reach; ++delta_lon) {
        int64_t cell_key =
            (static_cast<int64_t>(box.center_lat_bin + delta_lat) << 32)
            | static_cast<uint32_t>(box.center_lon_bin + delta_lon);
        auto cell_it = geo.grid.find(cell_key);
        if (cell_it == geo.grid.end())
          continue;

        for (auto member : cell_it->second) {
          if (!seen.insert(member).second)
            continue;
          auto value_iter = geo.value.find(member);
          if (value_iter == geo.value.end())
            continue;
          double dist_km =
              GeoHaversineKm(opt.lon, opt.lat, value_iter->second.first,
                             value_iter->second.second);
          if (dist_km <= radius_km)
            found.push_back({std::string{member}, value_iter->second.first,
                             value_iter->second.second, dist_km / km_per_unit});
        }
      }
    }
    return found;
  }

  void Helper_GeoSortAndTrim(std::vector<GeoFound>& found, bool asc,
                             std::optional<size_t> count) {
    std::sort(found.begin(), found.end(),
              [asc](const GeoFound& a, const GeoFound& b) {
                return asc ? a.dist < b.dist : a.dist > b.dist;
              });
    if (count and *count < found.size())
      found.resize(*count);
  }

  std::expected<std::vector<GeoFound>, DBErrors>
  Helper_GeoSearch(const GeoCase& geo, const GeoSearchOptions& opt) {
    double km_per_unit = GeoUnitToKmFactor(opt.unit);
    if (std::isnan(km_per_unit))
      return std::unexpected(SYNTAX_ERROR);

    double radius_km = opt.radius * km_per_unit;
    GeoSearchBox box = Helper_GeoMakeBox(opt.lon, opt.lat, radius_km);
    std::vector<GeoFound> found =
        Helper_GeoCollectInBox(geo, box, opt, km_per_unit);
    Helper_GeoSortAndTrim(found, opt.asc, opt.count);
    return found;
  }

 public:
  DataBase() = default;

  // GLOBAL

  std::string_view type(std::string_view key);

  std::vector<bool> Global_Del_Many(std::span<const std::string> keys);
  template <typename... Args>
  std::vector<bool> Global_Del(Args&&... keys) {
    std::vector<std::string> v;
    v.reserve(sizeof...(keys));
    (v.emplace_back(std::forward<Args>(keys)), ...);
    return Global_Del_Many(v);
  }

  std::vector<bool> Global_Exists_Many(std::span<const std::string> keys);
  template <typename... Args>
  std::vector<bool> Global_Exists(Args&&... keys) {
    std::vector<std::string> v;
    v.reserve(sizeof...(keys));
    (v.emplace_back(std::forward<Args>(keys)), ...);
    return Global_Exists_Many(v);
  }

  std::vector<std::string> Global_Keys(std::string_view pattern);
  void Global_Flush();
  bool Global_ConfigSet(size_t bytes);

  size_t Global_ConfigGet() const {
    return _max_memory.value_or(0);
  }

  size_t Global_DBSize() const {
    return _data_base.size();
  }

  size_t Global_MemoryUsage(std::string_view key);

  // STRING

  std::optional<DBErrors> Set_String(std::string_view key, std::string value);
  std::expected<std::string, DBErrors> Get_String(std::string_view key);
  std::expected<size_t, DBErrors> StrLen_String(std::string_view key);
  std::expected<bool, DBErrors> Append_String(std::string_view key,
                                              std::string_view value);
  std::expected<bool, DBErrors> Expire_String(std::string_view key,
                                              long long seconds);
  std::expected<std::optional<SteadyClock::time_point>, DBErrors>
  TTL_String(std::string_view key);

  // LIST

  std::optional<DBErrors> List_LPush_Many(std::string_view key,
                                          std::span<std::string> values);
  std::optional<DBErrors> List_RPush_Many(std::string_view key,
                                          std::span<std::string> values);

  template <typename... Args>
  std::optional<DBErrors> List_LPush(std::string_view key, Args&&... values) {
    std::vector<std::string> v;
    v.reserve(sizeof...(values));
    (v.emplace_back(std::forward<Args>(values)), ...);
    return List_LPush_Many(key, v);
  }
  template <typename... Args>
  std::optional<DBErrors> List_RPush(std::string_view key, Args&&... values) {
    std::vector<std::string> v;
    v.reserve(sizeof...(values));
    (v.emplace_back(std::forward<Args>(values)), ...);
    return List_RPush_Many(key, v);
  }

  std::expected<std::vector<std::string>, DBErrors>
  List_LPOP(std::string_view key, size_t given_count);
  std::expected<std::string, DBErrors> List_LPOP(std::string_view key);

  std::expected<std::vector<std::string>, DBErrors>
  List_RPOP(std::string_view key, size_t given_count);
  std::expected<std::string, DBErrors> List_RPOP(std::string_view key);

  std::expected<size_t, DBErrors> List_Len(std::string_view key);
  std::expected<std::vector<std::string>, DBErrors>
  List_LRange(std::string_view key, int start, int end);
  std::expected<std::string, DBErrors> List_LIndex(std::string_view key,
                                                   int index);

  std::optional<DBErrors> List_LSet(std::string_view key, int index,
                                    std::string value);
  std::optional<DBErrors> List_LInsert(std::string_view key, bool before,
                                       std::string_view pivot,
                                       std::string value);

  // SET

  std::expected<size_t, DBErrors> Set_SAdd_Many(std::string_view key,
                                                std::span<std::string> members);
  std::expected<size_t, DBErrors>
  Set_SRem_Many(std::string_view key, std::span<const std::string> members);

  template <typename... Args>
  std::expected<size_t, DBErrors> Set_SAdd(std::string_view key,
                                           Args&&... members) {
    std::vector<std::string> v;
    v.reserve(sizeof...(members));
    (v.emplace_back(std::forward<Args>(members)), ...);
    return Set_SAdd_Many(key, v);
  }
  template <typename... Args>
  std::expected<size_t, DBErrors> Set_SRem(std::string_view key,
                                           Args&&... members) {
    std::vector<std::string> v;
    v.reserve(sizeof...(members));
    (v.emplace_back(std::forward<Args>(members)), ...);
    return Set_SRem_Many(key, v);
  }

  std::expected<bool, DBErrors> Set_SIsMember(std::string_view key,
                                              std::string_view value);
  std::expected<std::vector<std::string>, DBErrors>
  Set_SMembers(std::string_view key);
  std::expected<size_t, DBErrors> Set_SCard(std::string_view key);

  std::expected<TransparentStringSet, DBErrors>
  Set_SUnion_Many(std::span<const std::string> keys);
  std::expected<TransparentStringSet, DBErrors>
  Set_SIntern_Many(std::span<const std::string> keys);
  std::expected<TransparentStringSet, DBErrors>
  Set_SDiff_Many(std::span<const std::string> keys);

  template <typename... Args>
  auto Set_SUnion(Args&&... keys) {
    std::vector<std::string> v;
    v.reserve(sizeof...(keys));
    (v.emplace_back(std::forward<Args>(keys)), ...);
    return Set_SUnion_Many(v);
  }
  template <typename... Args>
  auto Set_SIntern(Args&&... keys) {
    std::vector<std::string> v;
    v.reserve(sizeof...(keys));
    (v.emplace_back(std::forward<Args>(keys)), ...);
    return Set_SIntern_Many(v);
  }
  template <typename... Args>
  auto Set_SDiff(std::string_view key, Args&&... rest) {
    std::vector<std::string> v;
    v.reserve(1 + sizeof...(rest));
    v.emplace_back(key);
    (v.emplace_back(std::forward<Args>(rest)), ...);
    return Set_SDiff_Many(v);
  }

  std::expected<bool, DBErrors> Set_SMove(std::string_view source,
                                          std::string_view dest,
                                          std::string_view member);

  // GEO

  std::expected<size_t, DBErrors> Geo_Add(std::string_view key,
                                          std::span<GeoEntry> entries);

  std::expected<std::vector<std::optional<std::pair<double, double>>>, DBErrors>
  Geo_Pos(std::string_view key, std::span<const std::string> members);

  std::expected<double, DBErrors> Geo_Dist(std::string_view key,
                                           std::string_view m1,
                                           std::string_view m2,
                                           std::string_view unit);

  std::expected<std::vector<GeoFound>, DBErrors>
  Geo_Search(std::string_view key, const GeoSearchOptions& opt);

  std::expected<size_t, DBErrors> Geo_SearchStore(std::string_view dest,
                                                  std::string_view source,
                                                  const GeoSearchOptions& opt);
};

#include "DataBase_Geo.h"
#include "DataBase_Global.h"
#include "DataBase_List.h"
#include "DataBase_Set.h"
#include "DataBase_String.h"
