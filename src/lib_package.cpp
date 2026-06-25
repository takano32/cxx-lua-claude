// lib_package.cpp — module system: require, package, loadfile, dofile.
#include <cstdio>
#include <string>

#include "lua/lib.hpp"

namespace lua {

using lib::arg;

namespace {

std::string read_whole_file(const std::string& path, bool& ok) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) {
        ok = false;
        return {};
    }
    std::string out;
    char buf[4096];
    std::size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
    std::fclose(f);
    ok = true;
    return out;
}

// Replace '?' in each ';'-separated template with `name` (dots -> '/') and
// return the first template naming an existing file.
std::string search_path(const std::string& name, const std::string& path,
                        std::string& tried) {
    std::string fname = name;
    for (char& c : fname)
        if (c == '.') c = '/';
    std::size_t start = 0;
    while (start <= path.size()) {
        std::size_t semi = path.find(';', start);
        std::string tmpl = path.substr(
            start, semi == std::string::npos ? std::string::npos : semi - start);
        start = (semi == std::string::npos) ? path.size() + 1 : semi + 1;
        if (tmpl.empty()) continue;
        std::string candidate;
        for (char c : tmpl) {
            if (c == '?')
                candidate += fname;
            else
                candidate.push_back(c);
        }
        std::FILE* f = std::fopen(candidate.c_str(), "r");
        if (f) {
            std::fclose(f);
            return candidate;
        }
        tried += "\n\tno file '" + candidate + "'";
    }
    return "";
}

std::vector<Value> l_loadfile(Interpreter& I, std::vector<Value>& a) {
    const std::string& path = lib::check_string(I, a, 1, "loadfile");
    bool ok;
    std::string src = read_whole_file(path, ok);
    if (!ok)
        return {Value::nil(), Value::str("cannot open " + path)};
    try {
        return {I.compile(src, "@" + path)};
    } catch (const std::exception& e) {
        return {Value::nil(), Value::str(std::string(e.what()))};
    }
}

std::vector<Value> l_dofile(Interpreter& I, std::vector<Value>& a) {
    const std::string& path = lib::check_string(I, a, 1, "dofile");
    bool ok;
    std::string src = read_whole_file(path, ok);
    if (!ok) I.raise_lib("cannot open " + path);
    Value fn = I.compile(src, "@" + path);  // may throw on parse error
    return I.call(fn, {});
}

std::vector<Value> l_require(Interpreter& I, std::vector<Value>& a,
                             TableRef package) {
    const std::string& name = lib::check_string(I, a, 1, "require");
    TableRef loaded = package->get(Value::str("loaded")).as_table();
    Value cached = loaded->get(Value::str(name));
    if (!cached.is_nil()) return {cached};

    // Find a loader: package.preload first, then package.path.
    Value loader;
    std::string filename;
    TableRef preload = package->get(Value::str("preload")).as_table();
    Value pre = preload->get(Value::str(name));
    if (!pre.is_nil()) {
        loader = pre;
    } else {
        std::string path = package->get(Value::str("path")).is_string()
                               ? package->get(Value::str("path")).as_string()
                               : "./?.lua";
        std::string tried = "\n\tno field package.preload['" + name + "']";
        filename = search_path(name, path, tried);
        if (filename.empty())
            I.raise_lib("module '" + name + "' not found:" + tried);
        bool ok;
        std::string src = read_whole_file(filename, ok);
        loader = I.compile(src, "@" + filename);
    }

    // Run the loader with (modname, filename); nil result becomes true.
    std::vector<Value> r = I.call(loader, {Value::str(name),
                                           Value::str(filename)});
    Value result = r.empty() || r[0].is_nil() ? Value::boolean(true) : r[0];
    loaded->set(Value::str(name), result);
    return {result, Value::str(filename)};
}

}  // namespace

void open_package(Interpreter& I) {
    TableRef package = I.new_table();
    TableRef loaded = I.new_table();
    TableRef preload = I.new_table();
    package->set(Value::str("loaded"), Value::table(loaded));
    package->set(Value::str("preload"), Value::table(preload));
    package->set(Value::str("path"), Value::str("./?.lua;./?/init.lua"));
    package->set(Value::str("cpath"), Value::str(""));

    // Pre-register the standard libraries so require("string") etc. work.
    for (const char* lib : {"string", "table", "math", "os", "io",
                            "coroutine"}) {
        Value v = I.globals->get(Value::str(lib));
        if (!v.is_nil()) loaded->set(Value::str(lib), v);
    }
    loaded->set(Value::str("_G"), Value::table(I.globals));
    loaded->set(Value::str("package"), Value::table(package));

    I.set_global("package", Value::table(package));
    I.set_global("require",
                 I.make_function("require",
                                 [package](Interpreter& I2,
                                           std::vector<Value>& a) {
                                     return l_require(I2, a, package);
                                 }));
    I.set_global("loadfile", I.make_function("loadfile", l_loadfile));
    I.set_global("dofile", I.make_function("dofile", l_dofile));
}

}  // namespace lua
