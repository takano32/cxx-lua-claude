// lib_coroutine.cpp — the coroutine library, implemented as stackful
// coroutines via ucontext.
//
// The tree-walking interpreter recurses on the C++ stack, so a coroutine needs
// a real, independent stack that can be suspended mid-execution.  Each
// coroutine gets its own ucontext + stack; switching is cooperative (single
// threaded).  The interpreter's per-activation execution state (call frames,
// vararg stack, depth, line) is swapped around every context switch so that a
// suspended coroutine keeps its own call stack.
#include <ucontext.h>

#include <memory>
#include <vector>

#include "lua/lib.hpp"

namespace lua {

struct Coroutine {
    enum class Status { Suspended, Running, Normal, Dead };
    Status status = Status::Suspended;
    bool started = false;
    bool errored = false;

    Value fn;                       // the coroutine body
    std::vector<Value> transfer;    // values handed across resume/yield
    Value error_val;                // error object if errored

    ucontext_t ctx;                 // the coroutine's own context
    ucontext_t* return_ctx = nullptr;  // where to switch back to (resumer)
    std::vector<char> stack;        // the coroutine's C++ stack
    Interpreter::ExecState saved;   // interpreter exec state while suspended
    Interpreter* I = nullptr;
};

namespace {

using lib::arg;

constexpr std::size_t kCoroStackSize = 16 * 1024 * 1024;  // 16 MiB

// Set immediately before the first swap into a coroutine so the trampoline can
// recover which coroutine it belongs to (makecontext can't pass pointers).
Coroutine* g_entry = nullptr;

void coro_trampoline() {
    Coroutine* co = g_entry;
    Interpreter& I = *co->I;
    try {
        std::vector<Value> args = std::move(co->transfer);
        co->transfer = I.call(co->fn, std::move(args));
        co->errored = false;
    } catch (LuaError& e) {
        co->errored = true;
        co->error_val = e.value;
        co->transfer.clear();
    } catch (...) {
        co->errored = true;
        co->error_val = Value::str("error in coroutine");
        co->transfer.clear();
    }
    co->status = Coroutine::Status::Dead;
    // Return control to whoever resumed us; never falls through.
    swapcontext(&co->ctx, co->return_ctx);
}

// Resume `co` with `args`.  Returns the (yielded or returned) transfer values
// on success; sets `ok=false` and returns the error object on failure.
std::vector<Value> do_resume(Interpreter& I, const CoroutineRef& co,
                             std::vector<Value> args, bool& ok) {
    if (co->status == Coroutine::Status::Dead) {
        ok = false;
        return {Value::str("cannot resume dead coroutine")};
    }
    if (co->status != Coroutine::Status::Suspended) {
        ok = false;
        return {Value::str("cannot resume non-suspended coroutine")};
    }

    Coroutine* prev = I.current_coro;
    if (prev) prev->status = Coroutine::Status::Normal;
    co->status = Coroutine::Status::Running;
    I.current_coro = co.get();
    co->transfer = std::move(args);

    ucontext_t here;
    co->return_ctx = &here;

    // Swap the interpreter's execution state: save the resumer's, install the
    // coroutine's (empty on first entry).
    Interpreter::ExecState resumer_exec = I.save_exec();
    I.restore_exec(std::move(co->saved));

    if (!co->started) {
        co->started = true;
        co->stack.resize(kCoroStackSize);
        getcontext(&co->ctx);
        co->ctx.uc_stack.ss_sp = co->stack.data();
        co->ctx.uc_stack.ss_size = co->stack.size();
        co->ctx.uc_link = nullptr;
        g_entry = co.get();
        makecontext(&co->ctx, coro_trampoline, 0);
    }

    swapcontext(&here, &co->ctx);  // run until the coroutine yields or dies

    // Back in the resumer: capture the coroutine's exec state, restore ours.
    co->saved = I.save_exec();
    I.restore_exec(std::move(resumer_exec));
    I.current_coro = prev;
    if (prev) prev->status = Coroutine::Status::Running;

    if (co->errored) {
        ok = false;
        return {co->error_val};
    }
    ok = true;
    return std::move(co->transfer);
}

std::vector<Value> co_create(Interpreter& I, std::vector<Value>& a) {
    Value f = arg(a, 1);
    if (!f.is_function())
        lib::type_arg_error(I, 1, "create", "function", f);
    auto co = std::make_shared<Coroutine>();
    co->fn = f;
    co->I = &I;
    return {Value::thread(co)};
}

std::vector<Value> co_resume(Interpreter& I, std::vector<Value>& a) {
    Value cv = arg(a, 1);
    if (!cv.is_thread()) lib::type_arg_error(I, 1, "resume", "coroutine", cv);
    std::vector<Value> args(a.begin() + 1, a.end());
    bool ok = false;
    std::vector<Value> res = do_resume(I, cv.as_coroutine(), std::move(args), ok);
    std::vector<Value> out;
    out.push_back(Value::boolean(ok));
    for (auto& v : res) out.push_back(std::move(v));
    return out;
}

std::vector<Value> coro_yield(Interpreter& I, std::vector<Value>& a) {
    Coroutine* co = I.current_coro;
    if (!co) I.raise_lib("attempt to yield from outside a coroutine");
    co->transfer.assign(a.begin(), a.end());
    co->status = Coroutine::Status::Suspended;
    // Switch back to the resumer; execution resumes here on the next resume.
    swapcontext(&co->ctx, co->return_ctx);
    co->status = Coroutine::Status::Running;
    return std::move(co->transfer);
}

std::vector<Value> co_status(Interpreter& I, std::vector<Value>& a) {
    Value cv = arg(a, 1);
    if (!cv.is_thread()) lib::type_arg_error(I, 1, "status", "coroutine", cv);
    Coroutine* co = cv.as_coroutine().get();
    const char* s = "suspended";
    switch (co->status) {
        case Coroutine::Status::Suspended: s = "suspended"; break;
        case Coroutine::Status::Dead: s = "dead"; break;
        case Coroutine::Status::Normal: s = "normal"; break;
        case Coroutine::Status::Running:
            s = (co == I.current_coro) ? "running" : "normal";
            break;
    }
    return {Value::str(s)};
}

std::vector<Value> co_isyieldable(Interpreter& I, std::vector<Value>& a) {
    (void)a;
    return {Value::boolean(I.current_coro != nullptr)};
}

std::vector<Value> co_running(Interpreter& I, std::vector<Value>& a) {
    (void)a;
    if (I.current_coro) {
        // We don't keep a Value handle to the running coroutine here; report it
        // as a non-main thread.  (Returning the handle would need a registry.)
        return {Value::nil(), Value::boolean(false)};
    }
    return {Value::nil(), Value::boolean(true)};
}

std::vector<Value> co_wrap(Interpreter& I, std::vector<Value>& a) {
    Value f = arg(a, 1);
    if (!f.is_function()) lib::type_arg_error(I, 1, "wrap", "function", f);
    auto co = std::make_shared<Coroutine>();
    co->fn = f;
    co->I = &I;
    CoroutineRef cref = co;
    // The wrapper resumes the coroutine and re-raises any error.
    Value wrapper = I.make_function(
        "wrap", [cref](Interpreter& I2,
                       std::vector<Value>& args) -> std::vector<Value> {
            bool ok = false;
            std::vector<Value> res =
                do_resume(I2, cref, std::vector<Value>(args), ok);
            if (!ok) {
                I2.raise_value(res.empty() ? Value::nil() : res[0]);
            }
            return res;
        });
    return {wrapper};
}

std::vector<Value> co_close(Interpreter& I, std::vector<Value>& a) {
    Value cv = arg(a, 1);
    if (!cv.is_thread()) lib::type_arg_error(I, 1, "close", "coroutine", cv);
    Coroutine* co = cv.as_coroutine().get();
    if (co->status == Coroutine::Status::Suspended ||
        co->status == Coroutine::Status::Dead) {
        co->status = Coroutine::Status::Dead;
        return {Value::boolean(true)};
    }
    I.raise_lib("cannot close a running coroutine");
}

}  // namespace

void open_coroutine(Interpreter& I) {
    TableRef m = I.new_table();
    auto reg = [&](const char* name, CFunctionFn fn) {
        m->set(Value::str(name),
               I.make_function(std::string("coroutine.") + name, std::move(fn)));
    };
    reg("create", co_create);
    reg("resume", co_resume);
    reg("yield", coro_yield);
    reg("status", co_status);
    reg("isyieldable", co_isyieldable);
    reg("running", co_running);
    reg("wrap", co_wrap);
    reg("close", co_close);
    I.set_global("coroutine", Value::table(m));
}

}  // namespace lua
