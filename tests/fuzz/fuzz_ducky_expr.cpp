// libFuzzer target: DuckyScript expressions and assignments (src/modules/badusb_ble/ducky_expr.cpp).
// Checks that evaluation never crashes or hangs, is deterministic, and reports an error on failure.
#include "modules/badusb_ble/ducky_expr.cpp"

#include <stdlib.h>

namespace {

uint16_t g_builtin = 7;

bool getBuiltin(void *, const String &name, uint16_t &out) {
    if (name == "$_JITTER_MAX" || name == "$_RANDOM_INT") {
        out = g_builtin;
        return true;
    }
    return false;
}
bool setBuiltin(void *, const String &name, uint16_t v) {
    if (name != "$_JITTER_MAX") return false;
    g_builtin = v;
    return true;
}
bool callFunction(void *, const String &name, uint16_t &out) {
    if (name != "F") return false;
    out = 3;
    return true;
}

DuckyExprContext makeContext(std::map<String, uint16_t> &vars) {
    DuckyExprContext ctx;
    ctx.vars = &vars;
    ctx.getBuiltin = getBuiltin;
    ctx.setBuiltin = setBuiltin;
    ctx.callFunction = callFunction;
    return ctx;
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    // Payload lines are text without NULs; String stops at the first one anyway.
    std::string text(reinterpret_cast<const char *>(data), size);
    if (text.find('\0') != std::string::npos) return 0;
    const String input(text.c_str());

    std::map<String, uint16_t> vars = {{"$A", 1}, {"$B", 65535}};
    g_builtin = 7;
    DuckyExprContext ctx = makeContext(vars);

    uint16_t v1 = 0, v2 = 0;
    String e1, e2;
    const bool ok1 = duckyEvalExpr(input, ctx, v1, e1);
    const bool ok2 = duckyEvalExpr(input, ctx, v2, e2);
    if (ok1 != ok2 || (ok1 && v1 != v2) || e1 != e2) abort(); // must be deterministic
    if (!ok1 && e1.length() == 0) abort();                     // a failure always says why

    String err;
    const size_t before = vars.size();
    const int r = duckyTryAssign(input, ctx, err);
    if (r < -1 || r > 1) abort();
    if (r == -1 && err.length() == 0) abort();
    if (r != 1 && vars.size() != before) abort(); // only a successful assignment adds a variable
    return 0;
}
