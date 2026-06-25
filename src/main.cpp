// main.cpp — the `lua` command-line front-end.
#include <pthread.h>

#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#include "lua/interpreter.hpp"
#include "lua/lexer.hpp"
#include "lua/lib.hpp"
#include "lua/parser.hpp"

namespace {

std::string read_file(const std::string& path, bool& ok) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        ok = false;
        return {};
    }
    std::ostringstream ss;
    ss << f.rdbuf();
    ok = true;
    return ss.str();
}

int run_file(lua::Interpreter& I, const std::string& path,
             std::vector<lua::Value> script_args) {
    bool ok;
    std::string source = read_file(path, ok);
    if (!ok) {
        std::fprintf(stderr, "lua: cannot open %s\n", path.c_str());
        return 1;
    }
    // Lua identifies file chunks as "@path" and truncates long names.
    std::string id = lua::short_source("@" + path);
    try {
        lua::Lexer lexer(source, id);
        auto tokens = lexer.tokenize();
        lua::Parser parser(std::move(tokens), id);
        auto chunk = parser.parse_chunk();
        I.run(chunk, id, std::move(script_args));
        return 0;
    } catch (const lua::LexError& e) {
        std::fprintf(stderr, "lua: %s\n", e.what());
    } catch (const lua::ParseError& e) {
        std::fprintf(stderr, "lua: %s\n", e.what());
    } catch (lua::LuaError& e) {
        std::fprintf(stderr, "lua: %s\n", I.tostring(e.value).c_str());
    }
    return 1;
}

void repl(lua::Interpreter& I) {
    std::string line;
    std::fputs("C++23 Lua (Lua 5.4 subset). Ctrl-D to exit.\n", stdout);
    while (true) {
        std::fputs("> ", stdout);
        std::fflush(stdout);
        if (!std::getline(std::cin, line)) {
            std::fputs("\n", stdout);
            break;
        }
        if (line.empty()) continue;

        // Try as an expression first (so bare expressions print their value).
        std::string as_return = "return " + line;
        lua::Value fn;
        bool compiled = false;
        try {
            fn = I.compile(as_return, "=stdin");
            compiled = true;
        } catch (...) {
            // fall back to statement form
        }
        if (!compiled) {
            try {
                fn = I.compile(line, "=stdin");
                compiled = true;
            } catch (const std::exception& e) {
                std::fprintf(stderr, "%s\n", e.what());
                continue;
            }
        }
        try {
            I.chunk_name = "stdin";  // display name for runtime errors
            std::vector<lua::Value> results = I.call(fn, {});
            if (!results.empty()) {
                std::string out;
                for (std::size_t i = 0; i < results.size(); ++i) {
                    if (i) out += "\t";
                    out += I.tostring(results[i]);
                }
                out += "\n";
                std::fputs(out.c_str(), stdout);
            }
        } catch (lua::LuaError& e) {
            std::fprintf(stderr, "%s\n", I.tostring(e.value).c_str());
        }
    }
}

}  // namespace

static int real_main(int argc, char** argv) {
    lua::Interpreter I;
    lua::open_libs(I);

    // Build the `arg` table.
    auto arg_table = I.new_table();
    if (argc >= 2) {
        arg_table->set(lua::Value::integer(0), lua::Value::str(argv[1]));
        for (int i = 2; i < argc; ++i)
            arg_table->set(lua::Value::integer(i - 1),
                           lua::Value::str(argv[i]));
    }
    I.set_global("arg", lua::Value::table(arg_table));

    if (argc < 2) {
        repl(I);
        return 0;
    }

    std::vector<lua::Value> script_args;
    for (int i = 2; i < argc; ++i)
        script_args.push_back(lua::Value::str(argv[i]));

    return run_file(I, argv[1], std::move(script_args));
}

namespace {
struct MainArgs {
    int argc;
    char** argv;
    int ret;
};
void* main_thread(void* p) {
    auto* m = static_cast<MainArgs*>(p);
    m->ret = real_main(m->argc, m->argv);
    return nullptr;
}
}  // namespace

int main(int argc, char** argv) {
    // The tree-walking interpreter recurses on the C++ stack (one frame chain
    // per Lua call), so run on a thread with a large stack to support deep
    // (non-tail) recursion comparable to reference Lua.
    pthread_attr_t attr;
    if (pthread_attr_init(&attr) == 0) {
        const std::size_t kStack = std::size_t(2) << 30;  // 2 GiB
        if (pthread_attr_setstacksize(&attr, kStack) == 0) {
            MainArgs m{argc, argv, 0};
            pthread_t th;
            if (pthread_create(&th, &attr, main_thread, &m) == 0) {
                pthread_join(th, nullptr);
                pthread_attr_destroy(&attr);
                return m.ret;
            }
        }
        pthread_attr_destroy(&attr);
    }
    return real_main(argc, argv);  // fallback: run on the main stack
}
