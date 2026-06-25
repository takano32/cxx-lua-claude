// lib_os.cpp — a subset of the os library.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <unistd.h>

#include "lua/lib.hpp"

namespace lua {

using lib::arg;

static std::vector<Value> o_time(Interpreter& I, std::vector<Value>& a) {
    if (arg(a, 1).is_table()) {
        TableRef t = a[0].as_table();
        auto field = [&](const char* k, int def, bool required) -> int {
            Value v = t->get(Value::str(k));
            if (v.is_nil()) {
                if (required) I.raise_lib(std::string("field '") + k + "' missing in date table");
                return def;
            }
            std::int64_t out;
            if (!I.to_integer(v, out))
                I.raise_lib(std::string("field '") + k + "' is not an integer");
            return (int)out;
        };
        std::tm tm{};
        tm.tm_year = field("year", 1970, true) - 1900;
        tm.tm_mon = field("month", 1, true) - 1;
        tm.tm_mday = field("day", 1, true);
        tm.tm_hour = field("hour", 12, false);
        tm.tm_min = field("min", 0, false);
        tm.tm_sec = field("sec", 0, false);
        tm.tm_isdst = -1;
        std::time_t tt = std::mktime(&tm);
        return {Value::integer((std::int64_t)tt)};
    }
    return {Value::integer((std::int64_t)std::time(nullptr))};
}

static std::vector<Value> o_clock(Interpreter& I, std::vector<Value>& a) {
    (void)I;
    (void)a;
    return {Value::number((double)std::clock() / CLOCKS_PER_SEC)};
}

static std::vector<Value> o_difftime(Interpreter& I, std::vector<Value>& a) {
    double t2 = lib::check_number(I, a, 1, "difftime");
    double t1 = lib::opt_number(I, a, 2, "difftime", 0);
    return {Value::number(t2 - t1)};
}

static std::vector<Value> o_date(Interpreter& I, std::vector<Value>& a) {
    std::string fmt = arg(a, 1).is_nil()
                          ? "%c"
                          : lib::check_string(I, a, 1, "date");
    std::time_t t = arg(a, 2).is_nil()
                        ? std::time(nullptr)
                        : (std::time_t)lib::check_integer(I, a, 2, "date");
    bool utc = false;
    std::size_t pos = 0;
    if (!fmt.empty() && fmt[0] == '!') {
        utc = true;
        pos = 1;
    }
    std::tm tm{};
    if (utc)
        gmtime_r(&t, &tm);
    else
        localtime_r(&t, &tm);

    if (fmt.compare(pos, std::string::npos, "*t") == 0) {
        TableRef r = I.new_table();
        r->set(Value::str("year"), Value::integer(tm.tm_year + 1900));
        r->set(Value::str("month"), Value::integer(tm.tm_mon + 1));
        r->set(Value::str("day"), Value::integer(tm.tm_mday));
        r->set(Value::str("hour"), Value::integer(tm.tm_hour));
        r->set(Value::str("min"), Value::integer(tm.tm_min));
        r->set(Value::str("sec"), Value::integer(tm.tm_sec));
        r->set(Value::str("wday"), Value::integer(tm.tm_wday + 1));
        r->set(Value::str("yday"), Value::integer(tm.tm_yday + 1));
        r->set(Value::str("isdst"), Value::boolean(tm.tm_isdst > 0));
        return {Value::table(r)};
    }
    char buf[256];
    std::string realfmt = fmt.substr(pos);
    std::size_t n = std::strftime(buf, sizeof(buf), realfmt.c_str(), &tm);
    return {Value::str(std::string(buf, n))};
}

static std::vector<Value> o_getenv(Interpreter& I, std::vector<Value>& a) {
    const std::string& name = lib::check_string(I, a, 1, "getenv");
    const char* v = std::getenv(name.c_str());
    if (!v) return {Value::nil()};
    return {Value::str(std::string(v))};
}

static std::vector<Value> o_exit(Interpreter& I, std::vector<Value>& a) {
    (void)I;
    int code = 0;
    if (!a.empty()) {
        if (a[0].is_boolean())
            code = a[0].as_boolean() ? 0 : 1;
        else if (a[0].is_number())
            code = (int)a[0].to_number_double();
    }
    std::exit(code);
}

static std::vector<Value> o_remove(Interpreter& I, std::vector<Value>& a) {
    const std::string& name = lib::check_string(I, a, 1, "remove");
    if (std::remove(name.c_str()) == 0) return {Value::boolean(true)};
    return {Value::nil(), Value::str(name + ": cannot remove")};
}

static std::vector<Value> o_rename(Interpreter& I, std::vector<Value>& a) {
    const std::string& from = lib::check_string(I, a, 1, "rename");
    const std::string& to = lib::check_string(I, a, 2, "rename");
    if (std::rename(from.c_str(), to.c_str()) == 0)
        return {Value::boolean(true)};
    return {Value::nil(), Value::str("cannot rename")};
}

static std::vector<Value> o_tmpname(Interpreter& I, std::vector<Value>& a) {
    (void)I;
    (void)a;
    char buf[] = "/tmp/lua_XXXXXX";
    int fd = mkstemp(buf);
    if (fd >= 0) close(fd);
    return {Value::str(std::string(buf))};
}

void open_os(Interpreter& I) {
    TableRef m = I.new_table();
    auto reg = [&](const char* name, CFunctionFn fn) {
        m->set(Value::str(name),
               I.make_function(std::string("os.") + name, std::move(fn)));
    };
    reg("time", o_time);
    reg("clock", o_clock);
    reg("difftime", o_difftime);
    reg("date", o_date);
    reg("getenv", o_getenv);
    reg("exit", o_exit);
    reg("remove", o_remove);
    reg("rename", o_rename);
    reg("tmpname", o_tmpname);
    I.set_global("os", Value::table(m));
}

}  // namespace lua
