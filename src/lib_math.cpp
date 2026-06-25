// lib_math.cpp — the math library.
#include <cmath>
#include <limits>
#include <random>

#include "lua/lib.hpp"

namespace lua {

using lib::arg;

namespace {
std::mt19937_64& rng() {
    static std::mt19937_64 engine{std::random_device{}()};
    return engine;
}

Value num_result(double d) { return Value::number(d); }

std::vector<Value> unary_double(Interpreter& I, std::vector<Value>& a,
                                const char* name, double (*fn)(double)) {
    return {num_result(fn(lib::check_number(I, a, 1, name)))};
}
}  // namespace

static std::vector<Value> m_abs(Interpreter& I, std::vector<Value>& a) {
    Value v = arg(a, 1);
    if (v.is_integer()) {
        std::int64_t x = v.as_integer();
        return {Value::integer(x < 0 ? (std::int64_t)(0ULL - (std::uint64_t)x)
                                     : x)};
    }
    return {num_result(std::fabs(lib::check_number(I, a, 1, "abs")))};
}

static std::vector<Value> m_ceil(Interpreter& I, std::vector<Value>& a) {
    Value v = arg(a, 1);
    if (v.is_integer()) return {v};
    double d = std::ceil(lib::check_number(I, a, 1, "ceil"));
    if (d >= -9.2233720368547758e18 && d < 9.2233720368547758e18)
        return {Value::integer((std::int64_t)d)};
    return {Value::number(d)};
}

static std::vector<Value> m_floor(Interpreter& I, std::vector<Value>& a) {
    Value v = arg(a, 1);
    if (v.is_integer()) return {v};
    double d = std::floor(lib::check_number(I, a, 1, "floor"));
    if (d >= -9.2233720368547758e18 && d < 9.2233720368547758e18)
        return {Value::integer((std::int64_t)d)};
    return {Value::number(d)};
}

static std::vector<Value> m_sqrt(Interpreter& I, std::vector<Value>& a) {
    return unary_double(I, a, "sqrt", std::sqrt);
}
static std::vector<Value> m_sin(Interpreter& I, std::vector<Value>& a) {
    return unary_double(I, a, "sin", std::sin);
}
static std::vector<Value> m_cos(Interpreter& I, std::vector<Value>& a) {
    return unary_double(I, a, "cos", std::cos);
}
static std::vector<Value> m_tan(Interpreter& I, std::vector<Value>& a) {
    return unary_double(I, a, "tan", std::tan);
}
static std::vector<Value> m_asin(Interpreter& I, std::vector<Value>& a) {
    return unary_double(I, a, "asin", std::asin);
}
static std::vector<Value> m_acos(Interpreter& I, std::vector<Value>& a) {
    return unary_double(I, a, "acos", std::acos);
}
static std::vector<Value> m_exp(Interpreter& I, std::vector<Value>& a) {
    return unary_double(I, a, "exp", std::exp);
}

static std::vector<Value> m_atan(Interpreter& I, std::vector<Value>& a) {
    double y = lib::check_number(I, a, 1, "atan");
    double x = lib::opt_number(I, a, 2, "atan", 1.0);
    return {num_result(std::atan2(y, x))};
}

static std::vector<Value> m_log(Interpreter& I, std::vector<Value>& a) {
    double x = lib::check_number(I, a, 1, "log");
    if (arg(a, 2).is_nil()) return {num_result(std::log(x))};
    double base = lib::check_number(I, a, 2, "log");
    if (base == 2.0) return {num_result(std::log2(x))};
    if (base == 10.0) return {num_result(std::log10(x))};
    return {num_result(std::log(x) / std::log(base))};
}

static std::vector<Value> m_fmod(Interpreter& I, std::vector<Value>& a) {
    Value x = arg(a, 1), y = arg(a, 2);
    // Two integers => integer C-style remainder (truncated toward zero),
    // keeping the integer subtype (matches Lua's math.fmod).
    if (x.is_integer() && y.is_integer()) {
        std::int64_t d = y.as_integer();
        if (d == 0) lib::arg_error(I, 2, "fmod", "zero");
        if (d == -1) return {Value::integer(0)};  // avoid INT_MIN/-1 overflow
        return {Value::integer(x.as_integer() % d)};
    }
    double xf = lib::check_number(I, a, 1, "fmod");
    double yf = lib::check_number(I, a, 2, "fmod");
    return {Value::number(std::fmod(xf, yf))};
}

static std::vector<Value> m_modf(Interpreter& I, std::vector<Value>& a) {
    Value v = arg(a, 1);
    if (v.is_integer()) return {v, Value::number(0.0)};
    double x = lib::check_number(I, a, 1, "modf");
    double ip = (x < 0) ? std::ceil(x) : std::floor(x);  // truncate toward zero
    double fp = (x == ip) ? 0.0 : x - ip;                // 0 for +/-inf
    Value ipart = (ip >= -9.2233720368547758e18 && ip < 9.2233720368547758e18)
                      ? Value::integer(static_cast<std::int64_t>(ip))
                      : Value::number(ip);
    return {ipart, Value::number(fp)};
}

static std::vector<Value> m_max(Interpreter& I, std::vector<Value>& a) {
    if (a.empty()) lib::arg_error(I, 1, "max", "value expected");
    Value best = a[0];
    lib::check_number(I, a, 1, "max");
    for (std::size_t i = 1; i < a.size(); ++i) {
        lib::check_number(I, a, (int)i + 1, "max");
        if (best.to_number_double() < a[i].to_number_double()) best = a[i];
    }
    return {best};
}

static std::vector<Value> m_min(Interpreter& I, std::vector<Value>& a) {
    if (a.empty()) lib::arg_error(I, 1, "min", "value expected");
    Value best = a[0];
    lib::check_number(I, a, 1, "min");
    for (std::size_t i = 1; i < a.size(); ++i) {
        lib::check_number(I, a, (int)i + 1, "min");
        if (a[i].to_number_double() < best.to_number_double()) best = a[i];
    }
    return {best};
}

static std::vector<Value> m_tointeger(Interpreter& I, std::vector<Value>& a) {
    (void)I;
    Value v = arg(a, 1);
    if (v.is_integer()) return {v};
    if (v.is_float()) {
        double d = v.as_float();
        if (std::floor(d) == d && d >= -9.2233720368547758e18 &&
            d < 9.2233720368547758e18)
            return {Value::integer((std::int64_t)d)};
    }
    return {Value::nil()};
}

static std::vector<Value> m_type(Interpreter& I, std::vector<Value>& a) {
    (void)I;
    Value v = arg(a, 1);
    if (v.is_integer()) return {Value::str("integer")};
    if (v.is_float()) return {Value::str("float")};
    return {Value::nil()};
}

static std::vector<Value> m_random(Interpreter& I, std::vector<Value>& a) {
    if (a.empty()) {
        std::uniform_real_distribution<double> d(0.0, 1.0);
        return {Value::number(d(rng()))};
    }
    std::int64_t lo, hi;
    if (a.size() == 1) {
        lo = 1;
        hi = lib::check_integer(I, a, 1, "random");
    } else {
        lo = lib::check_integer(I, a, 1, "random");
        hi = lib::check_integer(I, a, 2, "random");
    }
    if (lo > hi) lib::arg_error(I, a.size() == 1 ? 1 : 2, "random",
                                "interval is empty");
    std::uniform_int_distribution<std::int64_t> d(lo, hi);
    return {Value::integer(d(rng()))};
}

static std::vector<Value> m_randomseed(Interpreter& I, std::vector<Value>& a) {
    if (!a.empty() && a[0].is_number())
        rng().seed((std::uint64_t)a[0].to_number_double());
    else
        rng().seed(std::random_device{}());
    (void)I;
    return {};
}

static std::vector<Value> m_ult(Interpreter& I, std::vector<Value>& a) {
    std::uint64_t x = (std::uint64_t)lib::check_integer(I, a, 1, "ult");
    std::uint64_t y = (std::uint64_t)lib::check_integer(I, a, 2, "ult");
    return {Value::boolean(x < y)};
}

void open_math(Interpreter& I) {
    TableRef m = I.new_table();
    auto reg = [&](const char* name, CFunctionFn fn) {
        m->set(Value::str(name),
               I.make_function(std::string("math.") + name, std::move(fn)));
    };
    reg("abs", m_abs);
    reg("ceil", m_ceil);
    reg("floor", m_floor);
    reg("sqrt", m_sqrt);
    reg("sin", m_sin);
    reg("cos", m_cos);
    reg("tan", m_tan);
    reg("asin", m_asin);
    reg("acos", m_acos);
    reg("atan", m_atan);
    reg("exp", m_exp);
    reg("log", m_log);
    reg("fmod", m_fmod);
    reg("modf", m_modf);
    reg("max", m_max);
    reg("min", m_min);
    reg("tointeger", m_tointeger);
    reg("type", m_type);
    reg("random", m_random);
    reg("randomseed", m_randomseed);
    reg("ult", m_ult);

    m->set(Value::str("pi"), Value::number(M_PI));
    m->set(Value::str("huge"), Value::number(HUGE_VAL));
    m->set(Value::str("maxinteger"),
           Value::integer(std::numeric_limits<std::int64_t>::max()));
    m->set(Value::str("mininteger"),
           Value::integer(std::numeric_limits<std::int64_t>::min()));

    I.set_global("math", Value::table(m));
}

}  // namespace lua
