#include "lib/DataBase.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace {

  std::string ToUpper(std::string_view s) {
    std::string r{s};
    for (auto& c : r)
      c = (char)std::toupper((unsigned char)c);
    return r;
  }

  std::vector<std::string> Tokenize(std::string_view line) {
    std::vector<std::string> out;
    std::string cur;
    bool in_q = false;
    bool has_cur = false;

    for (size_t i = 0; i < line.size(); ++i) {
      char c = line[i];

      if (in_q) {
        if (c == '"') {
          out.push_back(std::move(cur));
          cur.clear();
          has_cur = false;
          in_q = false;
        } else if (c == '\\' and i + 1 < line.size()) {
          cur += line[++i];
          has_cur = true;
        } else {
          cur += c;
          has_cur = true;
        }
      } else if (c == '"') {
        in_q = true;
        has_cur = true;
      } else if (std::isspace((unsigned char)c)) {
        if (has_cur) {
          out.push_back(std::move(cur));
          cur.clear();
          has_cur = false;
        }
      } else {
        cur += c;
        has_cur = true;
      }
    }

    if (has_cur)
      out.push_back(std::move(cur));
    return out;
  }

  size_t ParseMemoryArg(std::string_view s) {
    size_t i = 0;
    while (i < s.size() and std::isdigit((unsigned char)s[i]))
      ++i;
    if (i == 0)
      throw std::runtime_error("bad memory value");

    size_t value = std::stoull(std::string{s.substr(0, i)});
    std::string suf{s.substr(i)};
    for (auto& c : suf)
      c = (char)std::tolower((unsigned char)c);

    if (suf.empty() or suf == "b")
      return value;
    if (suf == "kb")
      return value * 1024ULL;
    if (suf == "mb")
      return value * 1024ULL * 1024;
    if (suf == "gb")
      return value * 1024ULL * 1024 * 1024;
    throw std::runtime_error("bad memory suffix");
  }

  void PrintOk() {
    std::cout << "OK\n";
  }

  void PrintNil() {
    std::cout << "(nil)\n";
  }

  void PrintInt(long long n) {
    std::cout << "(integer) " << n << '\n';
  }

  void PrintBulk(std::string_view s) {
    std::cout << '"' << s << "\"\n";
  }

  void PrintErr(std::string_view m) {
    std::cout << "(error) " << m << '\n';
  }

  template <typename Range>
  void PrintArray(const Range& a) {
    size_t n = std::size(a);
    if (n == 0) {
      std::cout << "(empty array)\n";
      return;
    }
    size_t i = 1;
    for (const auto& v : a) {
      std::cout << i++ << ") \"" << v << "\"\n";
    }
  }

  std::string ErrText(DBErrors e) {
    switch (e) {
    case WRONG_TYPE:
      return "WRONG_TYPE";
    case KEY_NOTFOUND:
      return "KEY_NOTFOUND";
    case KEY_EXPIRED:
      return "KEY_EXPIRED";
    case INDEX_OUT_OF_RANGE:
      return "INDEX_OUT_OF_RANGE";
    case ELEMENT_NOT_FOUND:
      return "ELEMENT_NOT_FOUND";
    case BASE_OVER_FLOW:
      return "BASE_OVER_FLOW";
    case SYNTAX_ERROR:
      return "SYNTAX_ERROR";
    }
    return "unknown error";
  }

  std::vector<std::string> Tail(const std::vector<std::string>& t,
                                size_t from) {
    return std::vector<std::string>(t.begin() + from, t.end());
  }

  void HandleLine(DataBase& db, const std::vector<std::string>& t) {
    const std::string cmd = ToUpper(t[0]);
    const size_t argc = t.size() - 1;

    auto need = [&](size_t lo, size_t hi = SIZE_MAX) {
      if (argc < lo or argc > hi) {
        PrintErr("wrong number of arguments for '" + cmd + "'");
        return false;
      }
      return true;
    };

    if (cmd == "SET") {
      if (!need(2, 2))
        return;
      auto r = db.Set_String(t[1], t[2]);
      if (r)
        PrintErr(ErrText(*r));
      else
        PrintOk();

    } else if (cmd == "GET") {
      if (!need(1, 1))
        return;
      auto r = db.Get_String(t[1]);
      if (r)
        PrintBulk(*r);
      else if (r.error() == KEY_NOTFOUND)
        PrintNil();
      else
        PrintErr(ErrText(r.error()));

    } else if (cmd == "STRLEN") {
      if (!need(1, 1))
        return;
      auto r = db.StrLen_String(t[1]);
      if (r)
        PrintInt((long long)*r);
      else if (r.error() == KEY_NOTFOUND)
        PrintInt(0);
      else
        PrintErr(ErrText(r.error()));

    } else if (cmd == "APPEND") {
      if (!need(2, 2))
        return;
      auto r = db.Append_String(t[1], t[2]);
      if (r) {
        auto len = db.StrLen_String(t[1]);
        PrintInt(len ? (long long)*len : 0);
      } else if (r.error() == KEY_NOTFOUND) {
        auto s = db.Set_String(t[1], t[2]);
        if (s)
          PrintErr(ErrText(*s));
        else
          PrintInt((long long)t[2].size());
      } else
        PrintErr(ErrText(r.error()));

    } else if (cmd == "EXPIRE") {
      if (!need(2, 2))
        return;
      long long sec;
      try {
        sec = std::stoll(t[2]);
      } catch (...) {
        PrintErr("value is not an integer or out of range");
        return;
      }
      auto r = db.Expire_String(t[1], sec);
      if (r)
        PrintInt(1);
      else if (r.error() == KEY_NOTFOUND)
        PrintInt(0);
      else
        PrintErr(ErrText(r.error()));

    } else if (cmd == "TTL") {
      if (!need(1, 1))
        return;
      auto r = db.TTL_String(t[1]);
      if (!r) {
        PrintInt(-2);
        return;
      }
      if (!*r) {
        PrintInt(-1);
        return;
      }
      auto diff = **r - SteadyClock::now();
      auto secs =
          std::chrono::duration_cast<std::chrono::seconds>(diff).count();
      PrintInt(secs < 0 ? 0 : secs);

    } else if (cmd == "TYPE") {
      if (!need(1, 1))
        return;
      std::cout << db.type(t[1]) << '\n';

    } else if (cmd == "DEL") {
      if (!need(1))
        return;
      auto r = db.Global_Del_Many(Tail(t, 1));
      PrintInt((long long)std::count(r.begin(), r.end(), true));

    } else if (cmd == "EXISTS") {
      if (!need(1))
        return;
      auto r = db.Global_Exists_Many(Tail(t, 1));
      PrintInt((long long)std::count(r.begin(), r.end(), true));

    } else if (cmd == "KEYS") {
      if (!need(1, 1))
        return;
      PrintArray(db.Global_Keys(t[1]));

    } else if (cmd == "FLUSHDB") {
      if (!need(0, 0))
        return;
      db.Global_Flush();
      PrintOk();

    } else if (cmd == "DBSIZE") {
      if (!need(0, 0))
        return;
      PrintInt((long long)db.Global_DBSize());

    } else if (cmd == "CONFIG") {
      if (argc < 2) {
        PrintErr("wrong number of arguments for 'CONFIG'");
        return;
      }
      const std::string sub = ToUpper(t[1]);

      if (sub == "SET" and argc == 3 and ToUpper(t[2]) == "MAXMEMORY") {
        size_t bytes;
        try {
          bytes = ParseMemoryArg(t[3]);
        } catch (...) {
          PrintErr("value is not an integer or out of range");
          return;
        }
        if (db.Global_ConfigSet(bytes))
          PrintOk();
        else
          PrintErr("current memory usage exceeds requested maxmemory");

      } else if (sub == "GET" and argc == 2 and ToUpper(t[2]) == "MAXMEMORY") {
        std::vector<std::string> resp = {"maxmemory",
                                         std::to_string(db.Global_ConfigGet())};
        PrintArray(resp);

      } else {
        PrintErr("CONFIG subcommand or parameter not supported");
      }

    } else if (cmd == "MEMORY") {
      if (argc < 2 or ToUpper(t[1]) != "USAGE") {
        PrintErr("MEMORY subcommand not supported");
        return;
      }
      if (argc != 2) {
        PrintErr("wrong number of arguments for 'MEMORY USAGE'");
        return;
      }
      size_t m = db.Global_MemoryUsage(t[2]);
      if (m == 0)
        PrintNil();
      else
        PrintInt((long long)m);

    } else if (cmd == "LPUSH" or cmd == "RPUSH") {
      if (!need(2))
        return;
      auto values = Tail(t, 2);
      auto err = (cmd == "LPUSH") ? db.List_LPush_Many(t[1], values)
                                  : db.List_RPush_Many(t[1], values);
      if (err) {
        PrintErr(ErrText(*err));
        return;
      }
      auto len = db.List_Len(t[1]);
      PrintInt(len ? (long long)*len : 0);

    } else if (cmd == "LPOP" or cmd == "RPOP") {
      if (!need(1, 2))
        return;

      if (argc == 1) {
        auto r = (cmd == "LPOP") ? db.List_LPOP(t[1]) : db.List_RPOP(t[1]);
        if (r)
          PrintBulk(*r);
        else if (r.error() == KEY_NOTFOUND)
          PrintNil();
        else
          PrintErr(ErrText(r.error()));
      } else {
        size_t cnt;
        try {
          cnt = std::stoull(t[2]);
        } catch (...) {
          PrintErr("value is not an integer or out of range");
          return;
        }
        auto r =
            (cmd == "LPOP") ? db.List_LPOP(t[1], cnt) : db.List_RPOP(t[1], cnt);
        if (r)
          PrintArray(*r);
        else if (r.error() == KEY_NOTFOUND)
          PrintArray(std::vector<std::string>{});
        else
          PrintErr(ErrText(r.error()));
      }

    } else if (cmd == "LLEN") {
      if (!need(1, 1))
        return;
      auto r = db.List_Len(t[1]);
      if (r)
        PrintInt((long long)*r);
      else if (r.error() == KEY_NOTFOUND)
        PrintInt(0);
      else
        PrintErr(ErrText(r.error()));

    } else if (cmd == "LRANGE") {
      if (!need(3, 3))
        return;
      int s, e;
      try {
        s = std::stoi(t[2]);
        e = std::stoi(t[3]);
      } catch (...) {
        PrintErr("value is not an integer or out of range");
        return;
      }
      auto r = db.List_LRange(t[1], s, e);
      if (r)
        PrintArray(*r);
      else if (r.error() == KEY_NOTFOUND)
        PrintArray(std::vector<std::string>{});
      else
        PrintErr(ErrText(r.error()));

    } else if (cmd == "LINDEX") {
      if (!need(2, 2))
        return;
      int i;
      try {
        i = std::stoi(t[2]);
      } catch (...) {
        PrintErr("value is not an integer or out of range");
        return;
      }
      auto r = db.List_LIndex(t[1], i);
      if (r)
        PrintBulk(*r);
      else if (r.error() == KEY_NOTFOUND or r.error() == INDEX_OUT_OF_RANGE)
        PrintNil();
      else
        PrintErr(ErrText(r.error()));

    } else if (cmd == "LSET") {
      if (!need(3, 3))
        return;
      int i;
      try {
        i = std::stoi(t[2]);
      } catch (...) {
        PrintErr("value is not an integer or out of range");
        return;
      }
      auto r = db.List_LSet(t[1], i, t[3]);
      if (!r)
        PrintOk();
      else
        PrintErr(ErrText(*r));

    } else if (cmd == "LINSERT") {
      if (!need(4, 4))
        return;
      std::string dir = ToUpper(t[2]);
      if (dir != "BEFORE" and dir != "AFTER") {
        PrintErr("syntax error");
        return;
      }
      auto r = db.List_LInsert(t[1], dir == "BEFORE", t[3], t[4]);
      if (!r) {
        auto len = db.List_Len(t[1]);
        PrintInt(len ? (long long)*len : 0);
      } else if (*r == ELEMENT_NOT_FOUND)
        PrintInt(-1);
      else if (*r == KEY_NOTFOUND)
        PrintInt(0);
      else
        PrintErr(ErrText(*r));

    } else if (cmd == "SADD") {
      if (!need(2))
        return;
      auto members = Tail(t, 2);
      auto r = db.Set_SAdd_Many(t[1], members);
      if (r)
        PrintInt((long long)*r);
      else
        PrintErr(ErrText(r.error()));

    } else if (cmd == "SREM") {
      if (!need(2))
        return;
      auto members = Tail(t, 2);
      auto r = db.Set_SRem_Many(t[1], members);
      if (r)
        PrintInt((long long)*r);
      else
        PrintErr(ErrText(r.error()));

    } else if (cmd == "SISMEMBER") {
      if (!need(2, 2))
        return;
      auto r = db.Set_SIsMember(t[1], t[2]);
      if (r)
        PrintInt(*r ? 1 : 0);
      else
        PrintErr(ErrText(r.error()));

    } else if (cmd == "SMEMBERS") {
      if (!need(1, 1))
        return;
      auto r = db.Set_SMembers(t[1]);
      if (r)
        PrintArray(*r);
      else
        PrintErr(ErrText(r.error()));

    } else if (cmd == "SCARD") {
      if (!need(1, 1))
        return;
      auto r = db.Set_SCard(t[1]);
      if (r)
        PrintInt((long long)*r);
      else
        PrintErr(ErrText(r.error()));

    } else if (cmd == "SUNION" or cmd == "SINTER" or cmd == "SDIFF") {
      if (!need(1))
        return;
      auto keys = Tail(t, 1);
      auto r = (cmd == "SUNION")   ? db.Set_SUnion_Many(keys)
               : (cmd == "SINTER") ? db.Set_SIntern_Many(keys)
                                   : db.Set_SDiff_Many(keys);
      if (r)
        PrintArray(*r);
      else
        PrintErr(ErrText(r.error()));

    } else if (cmd == "SMOVE") {
      if (!need(3, 3))
        return;
      auto r = db.Set_SMove(t[1], t[2], t[3]);
      if (r)
        PrintInt(*r ? 1 : 0);
      else
        PrintErr(ErrText(r.error()));

    } else if (cmd == "GEOADD") {
      if (argc < 4 or (argc - 1) % 3 != 0) {
        PrintErr("wrong number of arguments for 'GEOADD'");
        return;
      }
      std::vector<GeoEntry> entries;
      try {
        for (size_t i = 2; i + 2 < t.size(); i += 3) {
          entries.push_back({std::stod(t[i]), std::stod(t[i + 1]), t[i + 2]});
        }
      } catch (...) {
        PrintErr("value is not a valid float");
        return;
      }
      auto r = db.Geo_Add(t[1], entries);
      if (r)
        PrintInt((long long)*r);
      else
        PrintErr(ErrText(r.error()));

    } else if (cmd == "GEOPOS") {
      if (!need(2))
        return;
      auto mems = Tail(t, 2);
      auto r = db.Geo_Pos(t[1], mems);
      if (!r) {
        PrintErr(ErrText(r.error()));
        return;
      }
      if (r->empty()) {
        std::cout << "(empty array)\n";
        return;
      }
      size_t i = 1;
      for (const auto& p : *r) {
        if (p)
          std::cout << i << ") 1) \"" << std::fixed << std::setprecision(2)
                    << p->first << "\"\n   2) \"" << std::fixed
                    << std::setprecision(2) << p->second << "\"\n";
        else
          std::cout << i << ") (nil)\n";
        ++i;
      }

    } else if (cmd == "GEODIST") {
      if (!need(3, 4))
        return;
      std::string unit = (argc == 4) ? t[4] : std::string{"m"};
      auto r = db.Geo_Dist(t[1], t[2], t[3], unit);
      if (r) {
        std::ostringstream os;
        os << std::fixed << std::setprecision(2) << *r;
        PrintBulk(os.str());
      } else if (r.error() == ELEMENT_NOT_FOUND or r.error() == KEY_NOTFOUND) {
        PrintNil();
      } else
        PrintErr(ErrText(r.error()));

    } else if (cmd == "GEOSEARCH" or cmd == "GEOSEARCHSTORE") {
      size_t off = (cmd == "GEOSEARCHSTORE") ? 3 : 2;
      if (t.size() < off + 6) {
        PrintErr("syntax error");
        return;
      }
      if (ToUpper(t[off]) != "FROMLONLAT"
          or ToUpper(t[off + 3]) != "BYRADIUS") {
        PrintErr("syntax error");
        return;
      }

      GeoSearchOptions opt;
      try {
        opt.lon = std::stod(t[off + 1]);
        opt.lat = std::stod(t[off + 2]);
        opt.radius = std::stod(t[off + 4]);
      } catch (...) {
        PrintErr("value is not a valid float");
        return;
      }
      opt.unit = t[off + 5];

      bool bad = false;
      for (size_t p = off + 6; p < t.size() and !bad;) {
        std::string u = ToUpper(t[p]);
        if (u == "ASC") {
          opt.asc = true;
          ++p;
        } else if (u == "DESC") {
          opt.asc = false;
          ++p;
        } else if (u == "COUNT" and p + 1 < t.size()) {
          try {
            opt.count = std::stoull(t[p + 1]);
          } catch (...) {
            bad = true;
            break;
          }
          p += 2;
        } else {
          bad = true;
          break;
        }
      }
      if (bad) {
        PrintErr("syntax error");
        return;
      }

      if (cmd == "GEOSEARCH") {
        auto r = db.Geo_Search(t[1], opt);
        if (!r) {
          PrintErr(ErrText(r.error()));
          return;
        }
        std::vector<std::string> out;
        out.reserve(r->size());
        for (const auto& f : *r)
          out.push_back(f.member);
        PrintArray(out);
      } else {
        auto r = db.Geo_SearchStore(t[1], t[2], opt);
        if (r)
          PrintInt((long long)*r);
        else
          PrintErr(ErrText(r.error()));
      }

    } else {
      PrintErr("ERR unknown command '" + cmd + "'");
    }
  }

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
  _setmode(_fileno(stdin), _O_BINARY);
  _setmode(_fileno(stdout), _O_BINARY);
#endif
  std::ios::sync_with_stdio(false);
  std::cin.tie(nullptr);
  std::cout.tie(nullptr);

  DataBase db;

  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];

    if (a == "--maxmemory" and i + 1 < argc) {
      try {
        db.Global_ConfigSet(ParseMemoryArg(argv[++i]));
      } catch (const std::exception& ex) {
        std::cerr << "(error) --maxmemory: " << ex.what() << '\n';
        return 1;
      }
    } else {
      std::cerr << "(error) unknown argument: " << a << '\n';
      return 1;
    }
  }

  std::string line;
  while (std::getline(std::cin, line)) {
    auto t = Tokenize(line);
    if (t.empty())
      continue;

    std::string up = ToUpper(t[0]);
    if (up == "EXIT" or up == "QUIT")
      break;

    HandleLine(db, t);
    std::cout.flush();
  }

  return 0;
}
