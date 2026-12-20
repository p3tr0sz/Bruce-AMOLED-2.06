// libFuzzer target: whole DuckyScript payloads through DEFINE substitution and the block parser
// (src/modules/badusb_ble/ducky_program.cpp). Checks that parsing never crashes and that a jump
// table it accepts is consistent, since the runner follows those indices blindly.
#include "modules/badusb_ble/ducky_program.cpp"

#include <stdlib.h>

namespace {

constexpr size_t MAX_LINES = 4000;  // DUCKY_MAX_LINES in ducky_typer.cpp

std::vector<String> splitLines(const std::string &text) {
    std::vector<String> lines;
    size_t start = 0;
    while (start <= text.size() && lines.size() < MAX_LINES) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(String(line.c_str()));
        start = end + 1;
    }
    return lines;
}

void checkProgram(const std::vector<String> &lines, const DuckyProgram &prog) {
    const int n = (int)lines.size();
    if ((int)prog.jump.size() != n || (int)prog.blockEnd.size() != n) abort();
    for (int i = 0; i < n; i++) {
        const int j = prog.jump[i], e = prog.blockEnd[i];
        if (j < -1 || j >= n || e < -1 || e >= n) abort();
        if (j == i) abort(); // a line never jumps to itself
        String t = lines[i];
        t.trim();
        const DuckyBlockKind kind = duckyBlockKind(t);
        // Every block opener the parser accepted has a target past it...
        if ((kind == DuckyBlock_If || kind == DuckyBlock_While || kind == DuckyBlock_Function) && j != -1 && j < i)
            abort();
        // ...and WHILE / END_WHILE point at each other.
        if (kind == DuckyBlock_While && j != -1 && prog.jump[j] != i) abort();
        if (kind == DuckyBlock_EndWhile && j != -1 && (j > i || prog.jump[j] != i)) abort();
        // ELSE / ELSE IF end at an END_IF after them.
        if (e != -1) {
            String et = lines[e];
            et.trim();
            if (e <= i || duckyBlockKind(et) != DuckyBlock_EndIf) abort();
        }
    }
    for (const auto &f : prog.functions) {
        if (f.second >= lines.size()) abort();
        String t = lines[f.second];
        t.trim();
        if (duckyBlockKind(t) != DuckyBlock_Function || duckyFunctionName(t) != f.first) abort();
        if (prog.jump[f.second] <= (int)f.second) abort(); // FUNCTION jumps to its END_FUNCTION
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    std::string text(reinterpret_cast<const char *>(data), size);
    if (text.find('\0') != std::string::npos) return 0;
    std::vector<String> lines = splitLines(text);

    // DEFINE pass, as the runner does it: a DEFINE line is stored, other lines are expanded.
    std::map<String, String> defines;
    for (String &line : lines) {
        if (duckyParseDefine(line, defines)) continue;
        if (!defines.empty() && !duckyApplyDefines(line, defines)) return 0; // runner stops here too
        if (line.length() > DUCKY_DEFINE_MAX_LINE && line.length() > size) abort(); // cap not honoured
    }

    DuckyProgram prog;
    String err;
    if (duckyBuildProgram(lines, prog, err)) {
        if (err.length() != 0) abort();
        checkProgram(lines, prog);
    } else if (!err.startsWith("Line ")) {
        abort(); // every parse error names its line
    }
    return 0;
}
