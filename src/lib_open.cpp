// lib_open.cpp — open all standard libraries.
#include "lua/lib.hpp"

namespace lua {

void open_libs(Interpreter& I) {
    open_base(I);
    open_string(I);
    open_table(I);
    open_math(I);
    open_os(I);
    open_io(I);
    open_coroutine(I);
    open_package(I);  // last: pre-registers the libraries above in package.loaded
}

}  // namespace lua
