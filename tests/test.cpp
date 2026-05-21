#include "../lib/DataBase.h"

#include <cassert>
#include <chrono>
#include <cmath>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

static void TestString() {
  DataBase db;

  assert(!db.Set_String("k", "hello").has_value());
  assert(db.Get_String("k").value() == "hello");
  assert(db.StrLen_String("k").value() == 5);

  auto missing = db.Get_String("nope");
  assert(!missing and missing.error() == KEY_NOTFOUND);

  assert(db.Append_String("k", " world").value());
  assert(db.Get_String("k").value() == "hello world");
  assert(db.StrLen_String("k").value() == 11);

  auto bad = db.Append_String("ghost", "x");
  assert(!bad and bad.error() == KEY_NOTFOUND);

  db.Set_String("k", "short");
  assert(db.Get_String("k").value() == "short");
}

static void TestList() {
  DataBase db;

  assert(
      !db.List_RPush("L", std::string{"a"}, std::string{"b"}, std::string{"c"})
           .has_value());
  assert(db.List_Len("L").value() == 3);
  assert(db.List_LIndex("L", 0).value() == "a");
  assert(db.List_LIndex("L", -1).value() == "c");

  auto range = db.List_LRange("L", 0, -1);
  assert(range and range->size() == 3 and (*range)[1] == "b");

  assert(db.List_LRange("L", -100, 100).value().size() == 3);
  assert(db.List_LRange("L", 5, 10).value().empty());
  assert(db.List_LRange("L", 2, 0).value().empty());

  db.List_LPush("L", std::string{"zero"});
  assert(db.List_LIndex("L", 0).value() == "zero");

  assert(db.List_LPOP("L").value() == "zero");
  assert(db.List_RPOP("L").value() == "c");
  assert(db.List_Len("L").value() == 2);

  assert(!db.List_LSet("L", 0, "AA").has_value());
  assert(db.List_LIndex("L", 0).value() == "AA");

  auto bad = db.List_LSet("L", 100, "X");
  assert(bad and *bad == INDEX_OUT_OF_RANGE);

  assert(!db.List_LInsert("L", true, "b", "BEFORE_B").has_value());
  assert(db.List_LIndex("L", 1).value() == "BEFORE_B");

  auto nope = db.List_LInsert("L", true, "ghost", "X");
  assert(nope and *nope == ELEMENT_NOT_FOUND);

  db.Global_Flush();
  std::vector<std::string> batch = {"a", "b", "c", "d", "e"};
  db.List_RPush_Many("L", batch);
  auto popped = db.List_LPOP("L", 3);
  assert(popped and popped->size() == 3 and (*popped)[0] == "a");

  db.List_LPOP("L", 100);
  assert(db.type("L") == "none");
}

static void TestSet() {
  DataBase db;

  auto added =
      db.Set_SAdd("S", std::string{"x"}, std::string{"y"}, std::string{"x"});
  assert(added and *added == 2);
  assert(db.Set_SCard("S").value() == 2);

  assert(db.Set_SIsMember("S", "x").value());
  assert(!db.Set_SIsMember("S", "z").value());
  assert(!db.Set_SIsMember("missing", "x").value());

  auto mem = db.Set_SMembers("S");
  assert(mem and mem->size() == 2);

  auto rem = db.Set_SRem("S", std::string{"x"});
  assert(rem and *rem == 1);
  assert(db.Set_SCard("S").value() == 1);

  db.Set_SRem("S", std::string{"y"});
  assert(db.type("S") == "none");

  db.Set_SAdd("A", std::string{"1"}, std::string{"2"}, std::string{"3"});
  db.Set_SAdd("B", std::string{"2"}, std::string{"3"}, std::string{"4"});

  auto u = db.Set_SUnion(std::string{"A"}, std::string{"B"});
  assert(u and u->size() == 4);

  auto i = db.Set_SIntern(std::string{"A"}, std::string{"B"});
  assert(i and i->size() == 2 and i->contains("2") and i->contains("3"));

  auto d = db.Set_SDiff(std::string{"A"}, std::string{"B"});
  assert(d and d->size() == 1 and d->contains("1"));

  assert(db.Set_SMove("A", "B", "1").value());
  assert(db.Set_SIsMember("B", "1").value());
  assert(!db.Set_SIsMember("A", "1").value());

  assert(!db.Set_SMove("A", "B", "ghost").value());
  assert(!db.Set_SMove("ghost", "B", "x").value());
  assert(db.Set_SRem("ghost", std::string{"x"}).value() == 0);
}

static void TestGeo() {
  DataBase db;

  std::vector<GeoEntry> places = {
      {13.361389, 38.115556, "Palermo"},
      {15.087269, 37.502669, "Catania"},
      {2.349014, 48.864716, "Paris"},
  };
  assert(db.Geo_Add("geo", places).value() == 3);
  assert(db.type("geo") == "zset");

  auto d_km = db.Geo_Dist("geo", "Palermo", "Catania", "km");
  assert(d_km and std::abs(*d_km - 166.2742) < 0.5);

  auto d_m = db.Geo_Dist("geo", "Palermo", "Catania", "m");
  assert(d_m and std::abs(*d_m - 166274.2) < 500.0);

  auto bad_unit = db.Geo_Dist("geo", "Palermo", "Catania", "lightyears");
  assert(!bad_unit and bad_unit.error() == SYNTAX_ERROR);

  auto bad_mem = db.Geo_Dist("geo", "Palermo", "Atlantis", "km");
  assert(!bad_mem and bad_mem.error() == ELEMENT_NOT_FOUND);

  auto pos = db.Geo_Pos("geo", std::vector<std::string>{"Palermo", "ghost"});
  assert(pos and pos->size() == 2);
  assert((*pos)[0].has_value() and !(*pos)[1].has_value());

  GeoSearchOptions small{.lon = 15.0, .lat = 37.5, .radius = 50, .unit = "km"};
  auto near = db.Geo_Search("geo", small);
  assert(near and near->size() == 1 and (*near)[0].member == "Catania");

  GeoSearchOptions huge{.lon = 10.0, .lat = 45.0, .radius = 5000, .unit = "km"};
  auto wide = db.Geo_Search("geo", huge);
  assert(wide and wide->size() == 3);

  GeoSearchOptions opt_asc{.lon = 15.0,
                           .lat = 37.5,
                           .radius = 5000,
                           .unit = "km",
                           .asc = true};
  GeoSearchOptions opt_desc{.lon = 15.0,
                            .lat = 37.5,
                            .radius = 5000,
                            .unit = "km",
                            .asc = false};
  auto asc = db.Geo_Search("geo", opt_asc);
  auto desc = db.Geo_Search("geo", opt_desc);
  assert(asc and asc->front().member == "Catania");
  assert(desc and desc->front().member == "Paris");

  GeoSearchOptions opt_count{
      .lon = 15.0,
      .lat = 37.5,
      .radius = 5000,
      .unit = "km",
      .count = 2,
  };
  auto limited = db.Geo_Search("geo", opt_count);
  assert(limited and limited->size() == 2);

  assert(db.Geo_SearchStore("near_set", "geo", opt_asc).value() == 3);
  assert(db.type("near_set") == "zset");

  std::vector<GeoEntry> bad_geo = {{200, 0, "BadLon"}};
  auto invalid = db.Geo_Add("g2", bad_geo);
  assert(!invalid and invalid.error() == SYNTAX_ERROR);

  auto empty = db.Geo_Search("ghost", opt_asc);
  assert(empty and empty->empty());
}

static void TestGlobal() {
  DataBase db;

  db.Set_String("user:1", "alice");
  db.Set_String("user:2", "bob");
  db.Set_String("post:1", "hello");
  db.List_RPush("L", std::string{"x"});
  db.Set_SAdd("S", std::string{"y"});

  assert(db.type("user:1") == "string");
  assert(db.type("L") == "list");
  assert(db.type("S") == "set");
  assert(db.type("missing") == "none");

  assert(db.Global_DBSize() == 5);

  auto ex = db.Global_Exists(std::string{"user:1"}, std::string{"user:2"},
                             std::string{"ghost"});
  assert(ex.size() == 3 and ex[0] and ex[1] and !ex[2]);

  assert(db.Global_Keys("*").size() == 5);
  assert(db.Global_Keys("user:*").size() == 2);
  assert(db.Global_Keys("user:?").size() == 2);
  assert(db.Global_Keys("[Lu]*").size() == 3);
  assert(db.Global_Keys("ghost").empty());

  auto keys_lit = db.Global_Keys("user:1");
  assert(keys_lit.size() == 1 and keys_lit[0] == "user:1");

  auto del = db.Global_Del(std::string{"user:1"}, std::string{"ghost"});
  assert(del.size() == 2 and del[0] and !del[1]);
  assert(db.type("user:1") == "none");

  db.Global_Flush();
  assert(db.Global_DBSize() == 0);
}

static void TestExpire() {
  DataBase db;

  db.Set_String("k", "v");
  assert(db.Expire_String("k", 100).value());
  auto ttl = db.TTL_String("k");
  assert(ttl and ttl->has_value());

  auto bad = db.Expire_String("ghost", 10);
  assert(!bad and bad.error() == KEY_NOTFOUND);

  db.Set_String("tmp", "v");
  db.Expire_String("tmp", 0);
  std::this_thread::sleep_for(std::chrono::milliseconds{5});
  auto fetched = db.Get_String("tmp");
  assert(!fetched and fetched.error() == KEY_NOTFOUND);

  db.List_RPush("L", std::string{"a"});
  assert(db.Expire_String("L", 100).value());
  db.Set_SAdd("S", std::string{"x"});
  assert(db.Expire_String("S", 100).value());
}

static void TestMemoryLimit() {
  DataBase db;

  assert(!db.Set_String("k1", std::string(1000, 'a')).has_value());

  size_t cur = db.Global_MemoryUsage("k1");
  assert(cur > 0);

  assert(!db.Global_ConfigSet(1));

  assert(db.Global_ConfigSet(cur + 10000));
  assert(db.Global_ConfigGet() == cur + 10000);

  auto bad = db.Set_String("k2", std::string(100000, 'a'));
  assert(bad and *bad == BASE_OVER_FLOW);

  assert(db.Global_ConfigSet(0));
  assert(db.Global_ConfigGet() == 0);
  assert(!db.Set_String("k2", std::string(100000, 'a')).has_value());
}

static void TestWrongType() {
  DataBase db;

  db.Set_String("s", "str");
  db.List_RPush("l", std::string{"a"});
  db.Set_SAdd("st", std::string{"x"});

  auto bad_get = db.Get_String("l");
  assert(!bad_get and bad_get.error() == WRONG_TYPE);

  auto bad_llen = db.List_Len("s");
  assert(!bad_llen and bad_llen.error() == WRONG_TYPE);

  auto bad_sismember = db.Set_SIsMember("s", "x");
  assert(!bad_sismember and bad_sismember.error() == WRONG_TYPE);

  auto bad_append = db.Append_String("l", "x");
  assert(!bad_append and bad_append.error() == WRONG_TYPE);

  auto bad_push = db.List_RPush("s", std::string{"x"});
  assert(bad_push and *bad_push == WRONG_TYPE);

  auto bad_sadd = db.Set_SAdd("l", std::string{"x"});
  assert(!bad_sadd and bad_sadd.error() == WRONG_TYPE);
}

static void TestPatternMatch() {
  assert(MatchPattern("", ""));
  assert(!MatchPattern("a", ""));
  assert(!MatchPattern("", "a"));

  assert(MatchPattern("*", ""));
  assert(MatchPattern("*", "anything"));
  assert(MatchPattern("a*", "abc"));
  assert(MatchPattern("*c", "abc"));
  assert(MatchPattern("a*c", "abc"));
  assert(MatchPattern("a*c", "axxxxc"));
  assert(!MatchPattern("a*c", "ab"));

  assert(MatchPattern("a?c", "abc"));
  assert(MatchPattern("a?c", "axc"));
  assert(!MatchPattern("a?c", "ac"));

  assert(MatchPattern("[abc]", "a"));
  assert(MatchPattern("[abc]", "b"));
  assert(!MatchPattern("[abc]", "d"));
  assert(MatchPattern("[a-z]", "m"));
  assert(!MatchPattern("[a-z]", "5"));
  assert(MatchPattern("[^x]", "a"));
  assert(!MatchPattern("[^x]", "x"));

  assert(MatchPattern("\\*", "*"));
  assert(!MatchPattern("\\*", "a"));

  assert(IsLiteralPattern("plain"));
  assert(IsLiteralPattern("user:42"));
  assert(!IsLiteralPattern("a*"));
  assert(!IsLiteralPattern("a?"));
  assert(!IsLiteralPattern("[a]"));
  assert(!IsLiteralPattern("a\\b"));
}

static void TestHaversine() {
  assert(std::abs(GeoHaversineKm(10, 50, 10, 50)) < 0.001);

  double d = GeoHaversineKm(13.361389, 38.115556, 15.087269, 37.502669);
  assert(std::abs(d - 166.27) < 0.5);

  assert(GeoUnitToKmFactor("km") == 1.0);
  assert(std::abs(GeoUnitToKmFactor("m") - 0.001) < 1e-9);
  assert(std::isnan(GeoUnitToKmFactor("bogus")));
}

int main(int argc, char** argv) {
  std::string which = argc > 1 ? argv[1] : "";

  if (which.empty() or which == "string")
    TestString();
  if (which.empty() or which == "list")
    TestList();
  if (which.empty() or which == "set")
    TestSet();
  if (which.empty() or which == "geo")
    TestGeo();
  if (which.empty() or which == "global")
    TestGlobal();
  if (which.empty() or which == "expire")
    TestExpire();
  if (which.empty() or which == "memory")
    TestMemoryLimit();
  if (which.empty() or which == "wrongtype")
    TestWrongType();
  if (which.empty() or which == "pattern")
    TestPatternMatch();
  if (which.empty() or which == "haversine")
    TestHaversine();

  std::cout << "OK\n";
  return 0;
}
