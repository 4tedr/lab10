#pragma once

#include "DataBase.h"

// GEOADD

inline std::expected<size_t, DBErrors>
DataBase::Geo_Add(std::string_view key, std::span<GeoEntry> entries) {
  if (entries.empty())
    return 0;
  if (auto err = Helper_ValidateGeoCoords(entries))
    return std::unexpected(*err);

  auto opened = Helper_OpenOrCreate<GeoCase>(key);
  if (!opened)
    return std::unexpected(opened.error());
  auto [handle, created] = *opened;

  if (!Helper_TryReserveDelta(Helper_GeoEstimateCost(entries))) {
    if (created)
      Helper_RollbackEmpty(key);
    return std::unexpected(BASE_OVER_FLOW);
  }

  if (entries.size() >= 2)
    handle.case_ptr->value.reserve(handle.case_ptr->value.size()
                                   + entries.size());

  return Helper_GeoInsertEntries(handle, entries);
}

// GEOPOS

inline std::expected<std::vector<std::optional<std::pair<double, double>>>,
                     DBErrors>
DataBase::Geo_Pos(std::string_view key, std::span<const std::string> members) {
  std::vector<std::optional<std::pair<double, double>>> out;
  out.reserve(members.size());

  auto fetched = Helper_FetchAs<GeoCase>(key);
  if (!fetched) {
    if (fetched.error() == KEY_NOTFOUND) {
      out.assign(members.size(), std::nullopt);
      return out;
    }
    return std::unexpected(fetched.error());
  }

  GeoCase* geo_ptr = fetched->case_ptr;
  for (const auto& m : members) {
    auto pos_iter = geo_ptr->value.find(m);
    if (pos_iter != geo_ptr->value.end())
      out.push_back(pos_iter->second);
    else
      out.push_back(std::nullopt);
  }
  return out;
}

// GEODIST

inline std::expected<double, DBErrors>
DataBase::Geo_Dist(std::string_view key, std::string_view m1,
                   std::string_view m2, std::string_view unit) {
  double km_per_unit = GeoUnitToKmFactor(unit);
  if (std::isnan(km_per_unit))
    return std::unexpected(SYNTAX_ERROR);

  auto fetched = Helper_FetchAs<GeoCase>(key);
  if (!fetched)
    return std::unexpected(fetched.error());

  GeoCase* geo_ptr = fetched->case_ptr;
  auto iter1 = geo_ptr->value.find(m1);
  auto iter2 = geo_ptr->value.find(m2);
  if (iter1 == geo_ptr->value.end() or iter2 == geo_ptr->value.end())
    return std::unexpected(ELEMENT_NOT_FOUND);

  double dist_km =
      GeoHaversineKm(iter1->second.first, iter1->second.second,
                     iter2->second.first, iter2->second.second);
  return dist_km / km_per_unit;
}

// GEOSEARCH

inline std::expected<std::vector<GeoFound>, DBErrors>
DataBase::Geo_Search(std::string_view key, const GeoSearchOptions& opt) {
  auto fetched = Helper_FetchAs<GeoCase>(key);
  if (!fetched) {
    if (fetched.error() == KEY_NOTFOUND)
      return std::vector<GeoFound>{};
    return std::unexpected(fetched.error());
  }
  return Helper_GeoSearch(*fetched->case_ptr, opt);
}

// GEOSEARCHSTORE

inline std::expected<size_t, DBErrors>
DataBase::Geo_SearchStore(std::string_view dest, std::string_view source,
                          const GeoSearchOptions& opt) {
  auto found = Helper_GeoSearchFromMaybeSource(source, opt);
  if (!found)
    return std::unexpected(found.error());

  size_t count = found->size();
  Cell cell = Helper_BuildGeoCellFromFound(std::move(*found));
  if (!Helper_Insert(dest, std::move(cell)))
    return std::unexpected(BASE_OVER_FLOW);
  return count;
}
