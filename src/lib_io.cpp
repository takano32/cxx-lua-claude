// lib_io.cpp — the io library with file handles.
//
// File handles are tables whose metatable carries the methods (read/write/...)
// as C closures that capture a shared_ptr<FILE>.  Tying the FILE's lifetime to
// the closures means a handle is closed when it (and its methods) are released,
// without needing __gc support.
#include <cstdio>
#include <memory>
#include <string>

#include "lua/lib.hpp"

namespace lua {

using lib::arg;

namespace {

using FilePtr = std::shared_ptr<std::FILE>;

// Per-handle shared state.
struct FileState {
    FilePtr fp;
    std::shared_ptr<bool> closed;
};

// Read one format from a stream; returns nil at end of input.
Value read_one(std::FILE* f, const std::string& fmt) {
    std::string spec = fmt;
    if (!spec.empty() && spec[0] == '*') spec = spec.substr(1);  // 5.1 compat
    if (spec == "n") {
        double d;
        if (std::fscanf(f, "%lf", &d) == 1) {
            if (d == static_cast<double>(static_cast<std::int64_t>(d)))
                return Value::integer(static_cast<std::int64_t>(d));
            return Value::number(d);
        }
        return Value::nil();
    }
    if (spec == "a") {
        std::string all;
        char buf[4096];
        std::size_t n;
        while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) all.append(buf, n);
        return Value::str(std::move(all));
    }
    bool keep_eol = (spec == "L");
    // "l"/"L": read a line.
    std::string line;
    int c;
    bool any = false;
    while ((c = std::fgetc(f)) != EOF) {
        any = true;
        if (c == '\n') {
            if (keep_eol) line.push_back('\n');
            break;
        }
        line.push_back(static_cast<char>(c));
    }
    if (!any) return Value::nil();
    return Value::str(std::move(line));
}

Value make_file(Interpreter& I, std::FILE* raw, bool closeable);

// file:read(...)
std::vector<Value> file_read(Interpreter& I, FileState st,
                             std::vector<Value>& a) {
    if (*st.closed) I.raise_lib("attempt to use a closed file");
    std::FILE* f = st.fp.get();
    std::vector<Value> out;
    if (a.size() <= 1) {
        out.push_back(read_one(f, "l"));
        return out;
    }
    for (std::size_t i = 1; i < a.size(); ++i) {
        Value fmtv = a[i];
        if (fmtv.is_number()) {
            std::int64_t n = fmtv.as_integer();
            if (fmtv.is_float()) n = static_cast<std::int64_t>(fmtv.as_float());
            std::string buf;
            buf.resize(static_cast<std::size_t>(n));
            std::size_t got = std::fread(buf.data(), 1, (std::size_t)n, f);
            if (got == 0 && n > 0) {
                out.push_back(Value::nil());
            } else {
                buf.resize(got);
                out.push_back(Value::str(std::move(buf)));
            }
        } else {
            out.push_back(read_one(f, fmtv.is_string() ? fmtv.as_string() : "l"));
        }
    }
    return out;
}

// file:write(...)
std::vector<Value> file_write(Interpreter& I, FileState st, const Value& handle,
                              std::vector<Value>& a) {
    if (*st.closed) I.raise_lib("attempt to use a closed file");
    std::FILE* f = st.fp.get();
    for (std::size_t i = 1; i < a.size(); ++i) {
        const Value& v = a[i];
        if (v.is_string())
            std::fwrite(v.as_string().data(), 1, v.as_string().size(), f);
        else if (v.is_number())
            std::fputs(I.tostring(v).c_str(), f);
        else
            lib::arg_error(I, static_cast<int>(i), "write",
                           "string expected, got " +
                               std::string(v.type_name()));
    }
    return {handle};
}

std::vector<Value> file_close(Interpreter& I, FileState st) {
    (void)I;
    if (!*st.closed) {
        *st.closed = true;
        std::fclose(st.fp.get());
    }
    return {Value::boolean(true)};
}

std::vector<Value> file_seek(Interpreter& I, FileState st,
                             std::vector<Value>& a) {
    if (*st.closed) I.raise_lib("attempt to use a closed file");
    std::FILE* f = st.fp.get();
    std::string whence = arg(a, 2).is_nil() ? "cur"
                                            : lib::check_string(I, a, 2, "seek");
    std::int64_t off = lib::opt_integer(I, a, 3, "seek", 0);
    int w = whence == "set" ? SEEK_SET : whence == "end" ? SEEK_END : SEEK_CUR;
    if (std::fseek(f, static_cast<long>(off), w) != 0)
        return {Value::nil(), Value::str("seek failed")};
    return {Value::integer(static_cast<std::int64_t>(std::ftell(f)))};
}

std::vector<Value> file_flush(Interpreter& I, FileState st,
                              const Value& handle) {
    (void)I;
    std::fflush(st.fp.get());
    return {handle};
}

// Build the lines() iterator for a handle (optionally closing at EOF).
Value make_lines_iter(Interpreter& I, FileState st, std::vector<std::string> fmts,
                      bool close_at_eof) {
    if (fmts.empty()) fmts.push_back("l");
    return I.make_function(
        "lines_iter",
        [st, fmts, close_at_eof](Interpreter& I2,
                                 std::vector<Value>&) -> std::vector<Value> {
            if (*st.closed) return {Value::nil()};
            std::vector<Value> out;
            bool all_nil = true;
            for (const auto& fmt : fmts) {
                Value v = read_one(st.fp.get(), fmt);
                if (!v.is_nil()) all_nil = false;
                out.push_back(v);
            }
            if (all_nil) {
                if (close_at_eof && !*st.closed) {
                    *st.closed = true;
                    std::fclose(st.fp.get());
                }
                return {Value::nil()};
            }
            return out;
            (void)I2;
        });
}

std::vector<Value> file_lines(Interpreter& I, FileState st,
                              std::vector<Value>& a) {
    std::vector<std::string> fmts;
    for (std::size_t i = 1; i < a.size(); ++i)
        fmts.push_back(a[i].is_string() ? a[i].as_string() : "l");
    return {make_lines_iter(I, st, std::move(fmts), false)};
}

Value make_file(Interpreter& I, std::FILE* raw, bool closeable) {
    auto closed = std::make_shared<bool>(false);
    FilePtr fp(raw, [closed, closeable](std::FILE* f) {
        if (f && closeable && !*closed) std::fclose(f);
    });
    FileState st{fp, closed};

    TableRef methods = I.new_table();
    auto handle = I.new_table();
    Value handle_val = Value::table(handle);

    methods->set(Value::str("read"),
                 I.make_function("read", [st](Interpreter& I2,
                                              std::vector<Value>& a) {
                     return file_read(I2, st, a);
                 }));
    methods->set(Value::str("write"),
                 I.make_function("write", [st, handle_val](Interpreter& I2,
                                                           std::vector<Value>& a) {
                     return file_write(I2, st, handle_val, a);
                 }));
    methods->set(Value::str("close"),
                 I.make_function("close", [st](Interpreter& I2,
                                               std::vector<Value>&) {
                     return file_close(I2, st);
                 }));
    methods->set(Value::str("seek"),
                 I.make_function("seek", [st](Interpreter& I2,
                                              std::vector<Value>& a) {
                     return file_seek(I2, st, a);
                 }));
    methods->set(Value::str("flush"),
                 I.make_function("flush", [st, handle_val](Interpreter& I2,
                                                           std::vector<Value>&) {
                     return file_flush(I2, st, handle_val);
                 }));
    methods->set(Value::str("lines"),
                 I.make_function("lines", [st](Interpreter& I2,
                                               std::vector<Value>& a) {
                     return file_lines(I2, st, a);
                 }));

    TableRef mt = I.new_table();
    mt->set(Value::str("__index"), Value::table(methods));
    mt->set(Value::str("__name"), Value::str("FILE*"));
    mt->set(Value::str("__close"),
            I.make_function("close", [st](Interpreter& I2, std::vector<Value>&) {
                return file_close(I2, st);
            }));
    mt->set(Value::str("__tostring"),
            I.make_function("__tostring",
                            [closed](Interpreter& I2,
                                     std::vector<Value>& a) -> std::vector<Value> {
                                (void)I2;
                                (void)a;
                                char buf[40];
                                std::snprintf(buf, sizeof(buf), "file (%s)",
                                              *closed ? "closed" : "open");
                                return {Value::str(buf)};
                            }));
    handle->metatable = mt;
    return handle_val;
}

bool is_file_handle(Interpreter& I, const Value& v, bool* is_closed) {
    if (!v.is_table()) return false;
    TableRef mt = v.as_table()->metatable;
    if (!mt) return false;
    Value name = mt->get(Value::str("__name"));
    if (!name.is_string() || name.as_string() != "FILE*") return false;
    if (is_closed) {
        Value ts = mt->get(Value::str("__tostring"));
        std::vector<Value> r = I.call(ts, {v});
        *is_closed = !r.empty() && r[0].is_string() &&
                     r[0].as_string().find("closed") != std::string::npos;
    }
    return true;
}

// ---- io.* table functions --------------------------------------------------
Value g_default_output;
Value g_default_input;

std::vector<Value> io_open(Interpreter& I, std::vector<Value>& a) {
    const std::string& path = lib::check_string(I, a, 1, "open");
    std::string mode = arg(a, 2).is_nil() ? "r"
                                          : lib::check_string(I, a, 2, "open");
    std::FILE* f = std::fopen(path.c_str(), mode.c_str());
    if (!f)
        return {Value::nil(), Value::str(path + ": cannot open file"),
                Value::integer(2)};
    return {make_file(I, f, true)};
}

std::vector<Value> io_lines(Interpreter& I, std::vector<Value>& a) {
    const std::string& path = lib::check_string(I, a, 1, "lines");
    std::FILE* f = std::fopen(path.c_str(), "r");
    if (!f) I.raise_lib(path + ": cannot open file");
    auto closed = std::make_shared<bool>(false);
    FilePtr fp(f, [closed](std::FILE* h) {
        if (h && !*closed) std::fclose(h);
    });
    std::vector<std::string> fmts;
    for (std::size_t i = 1; i < a.size(); ++i)
        fmts.push_back(a[i].is_string() ? a[i].as_string() : "l");
    return {make_lines_iter(I, FileState{fp, closed}, std::move(fmts), true)};
}

std::vector<Value> io_type(Interpreter& I, std::vector<Value>& a) {
    Value v = arg(a, 1);
    bool closed = false;
    if (!is_file_handle(I, v, &closed)) return {Value::nil()};
    return {Value::str(closed ? "closed file" : "file")};
}

std::vector<Value> io_write(Interpreter& I, std::vector<Value>& a) {
    // Delegate to the default output handle's write method.
    std::vector<Value> args;
    args.push_back(g_default_output);
    for (auto& v : a) args.push_back(v);
    Value writer = I.index(g_default_output, Value::str("write"));
    return I.call(writer, std::move(args));
}

std::vector<Value> io_read(Interpreter& I, std::vector<Value>& a) {
    std::vector<Value> args;
    args.push_back(g_default_input);
    for (auto& v : a) args.push_back(v);
    Value reader = I.index(g_default_input, Value::str("read"));
    return I.call(reader, std::move(args));
}

std::vector<Value> io_close(Interpreter& I, std::vector<Value>& a) {
    Value h = arg(a, 1).is_nil() ? g_default_output : arg(a, 1);
    Value closer = I.index(h, Value::str("close"));
    return I.call(closer, {h});
}

}  // namespace

void open_io(Interpreter& I) {
    TableRef m = I.new_table();
    auto reg = [&](const char* name, CFunctionFn fn) {
        m->set(Value::str(name),
               I.make_function(std::string("io.") + name, std::move(fn)));
    };

    Value stdout_h = make_file(I, stdout, false);
    Value stdin_h = make_file(I, stdin, false);
    Value stderr_h = make_file(I, stderr, false);
    g_default_output = stdout_h;
    g_default_input = stdin_h;
    m->set(Value::str("stdout"), stdout_h);
    m->set(Value::str("stdin"), stdin_h);
    m->set(Value::str("stderr"), stderr_h);

    reg("open", io_open);
    reg("lines", io_lines);
    reg("type", io_type);
    reg("write", io_write);
    reg("read", io_read);
    reg("close", io_close);
    I.set_global("io", Value::table(m));
}

}  // namespace lua
