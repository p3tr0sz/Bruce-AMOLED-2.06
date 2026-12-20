#if !defined(LITE_VERSION)
#include "ducky_program.h"
#include <algorithm>
#include <string.h>

// ============================================================================
// DUCKYSCRIPT 3.0 DEFINE - Constant substitution
// ============================================================================

// '#' is a token char because DEFINE names are conventionally '#'-prefixed.
static bool isDuckyDefineTokenChar(char c) { return isAlphaNumeric(c) || c == '_' || c == '#'; }

bool duckyParseDefine(const String &line, std::map<String, String> &defines) {
    if (!line.startsWith("DEFINE ")) return false;

    int nameStart = 7; // strlen("DEFINE ")
    while (nameStart < (int)line.length() && line.charAt(nameStart) == ' ') nameStart++;

    int nameEnd = line.indexOf(' ', nameStart);
    String name = (nameEnd < 0) ? line.substring(nameStart) : line.substring(nameStart, nameEnd);
    if (name.length() == 0) return true;

    defines[name] = (nameEnd < 0) ? String("") : line.substring(nameEnd + 1);
    return true;
}

// Replaces whole-token matches only, so a name never matches inside a larger token.
// '#'-prefixed names are replaced anywhere (even touching other characters, e.g. "abc#NAME");
// other names only as a whole token.
bool duckyApplyDefines(String &line, const std::map<String, String> &defines) {
    // Longest names first so "#AB" is preferred over a shorter "#A".
    std::vector<const std::pair<const String, String> *> ordered;
    ordered.reserve(defines.size());
    for (const auto &entry : defines) ordered.push_back(&entry);
    std::sort(ordered.begin(), ordered.end(), [](const auto *a, const auto *b) {
        return a->first.length() > b->first.length();
    });

    for (const auto *entry : ordered) {
        const String &name = entry->first;
        const String &value = entry->second;
        const bool anywhere = name.startsWith("#");
        int from = 0;
        while (true) {
            int pos = line.indexOf(name, from);
            if (pos < 0) break;
            int after = pos + name.length();
            bool leftOk = anywhere || (pos == 0) || !isDuckyDefineTokenChar(line.charAt(pos - 1));
            bool rightOk =
                anywhere || (after >= (int)line.length()) || !isDuckyDefineTokenChar(line.charAt(after));
            if (leftOk && rightOk) {
                if (value.length() > name.length() &&
                    line.length() - name.length() + value.length() > DUCKY_DEFINE_MAX_LINE)
                    return false;
                line = line.substring(0, pos) + value + line.substring(after);
                from = pos + value.length();
            } else {
                from = pos + 1;
            }
        }
    }
    return true;
}

// True when a line at or after index `from` is exactly `token` (trimmed). Used for the STRING /
// STRINGLN opener rule, so a bare STRINGLN only opens a block when its END_ marker exists later.
bool duckyLineExistsAfter(const std::vector<String> &lines, size_t from, const char *token) {
    for (size_t i = from; i < lines.size(); i++) {
        String t = lines[i];
        t.trim();
        if (t == token) return true;
    }
    return false;
}


// "Line N: " prefix used by parse and runtime messages (N is 1-based).
String duckyLineTag(size_t lineIndex) { return "Line " + String((unsigned long)(lineIndex + 1)) + ": "; }

// True when trimmed text `t` is `word`, or starts with `word` followed by a space or '('.
bool duckyStartsWithWord(const String &t, const char *word) {
    size_t n = strlen(word);
    if (!t.startsWith(word)) return false;
    if (t.length() == n) return true;
    char c = t.charAt(n);
    return c == ' ' || c == '(';
}

// Classifies a trimmed line as a block keyword (IF, ELSE IF, WHILE, FUNCTION, ...).
DuckyBlockKind duckyBlockKind(const String &t) {
    if (t == "END_IF") return DuckyBlock_EndIf;
    if (t == "END_WHILE") return DuckyBlock_EndWhile;
    if (t == "END_FUNCTION") return DuckyBlock_EndFunction;
    if (t == "ELSE") return DuckyBlock_Else;
    if (duckyStartsWithWord(t, "ELSE IF")) return DuckyBlock_ElseIf;
    if (duckyStartsWithWord(t, "IF")) return DuckyBlock_If;
    if (duckyStartsWithWord(t, "WHILE")) return DuckyBlock_While;
    if (duckyStartsWithWord(t, "FUNCTION")) return DuckyBlock_Function;
    return DuckyBlock_None;
}

// Condition text after a keyword (keywordLen chars), with a trailing " THEN" removed.
String duckyConditionText(const String &t, size_t keywordLen) {
    String rest = t.substring(keywordLen);
    rest.trim();
    if (rest.endsWith("THEN")) {
        int p = rest.length() - 4;
        if (p == 0 || rest.charAt(p - 1) == ' ' || rest.charAt(p - 1) == ')') {
            rest = rest.substring(0, p);
            rest.trim();
        }
    }
    return rest;
}

// Function name from "FUNCTION NAME" or "FUNCTION NAME()". Empty when there is no name.
String duckyFunctionName(const String &t) {
    String name = t.substring(strlen("FUNCTION"));
    name.trim();
    if (name.endsWith("()")) name = name.substring(0, name.length() - 2);
    name.trim();
    return name;
}

bool duckyIsIdentifier(const String &s) {
    if (s.length() == 0) return false;
    char first = s.charAt(0);
    if (first >= '0' && first <= '9') return false;
    for (unsigned int i = 0; i < s.length(); i++) {
        char c = s.charAt(i);
        if (!(isAlphaNumeric(c) || c == '_')) return false;
    }
    return true;
}

// Recognises a function call statement "NAME()". On success `name` holds NAME.
bool duckyCallName(const String &t, String &name) {
    if (!t.endsWith("()")) return false;
    name = t.substring(0, t.length() - 2);
    return duckyIsIdentifier(name);
}

// Matches block keywords once, before anything is typed. Lines inside REM_BLOCK and STRING blocks are
// skipped, using the same opener rules as the runner. On error `err` gets "Line N: ..." and false is
// returned.
bool duckyBuildProgram(const std::vector<String> &lines, DuckyProgram &prog, String &err) {
    struct Open {
        DuckyBlockKind kind;
        size_t line;
        size_t lastBranch; // the IF, or the latest ELSE / ELSE IF
        bool hasElse;
        std::vector<size_t> branches; // ELSE / ELSE IF lines of this IF
    };

    prog.jump.assign(lines.size(), -1);
    prog.blockEnd.assign(lines.size(), -1);
    prog.functions.clear();
    std::vector<Open> open;
    bool inRem = false;
    int strBlock = 0; // 1 = STRING, 2 = STRINGLN

    for (size_t i = 0; i < lines.size(); i++) {
        String t = lines[i];
        t.trim();
        if (inRem) {
            if (t == "END_REM") inRem = false;
            continue;
        }
        if (strBlock != 0) {
            if (t == (strBlock == 1 ? "END_STRING" : "END_STRINGLN")) strBlock = 0;
            continue;
        }
        if (t == "REM_BLOCK") {
            inRem = true;
            continue;
        }
        if (t == "STRING" && duckyLineExistsAfter(lines, i + 1, "END_STRING")) {
            strBlock = 1;
            continue;
        }
        if (t == "STRINGLN" && duckyLineExistsAfter(lines, i + 1, "END_STRINGLN")) {
            strBlock = 2;
            continue;
        }

        DuckyBlockKind kind = duckyBlockKind(t);
        if (kind == DuckyBlock_None) continue;

        if (kind == DuckyBlock_If || kind == DuckyBlock_While) {
            Open o = {kind, i, i, false, {}};
            open.push_back(o);
        } else if (kind == DuckyBlock_Function) {
            if (!open.empty()) {
                err = duckyLineTag(i) + "FUNCTION inside block";
                return false;
            }
            String name = duckyFunctionName(t);
            if (!duckyIsIdentifier(name)) {
                err = duckyLineTag(i) + "bad FUNCTION name";
                return false;
            }
            if (prog.functions.count(name) > 0) {
                err = duckyLineTag(i) + "duplicate FUNCTION";
                return false;
            }
            prog.functions[name] = i;
            Open o = {kind, i, i, false, {}};
            open.push_back(o);
        } else if (kind == DuckyBlock_Else || kind == DuckyBlock_ElseIf) {
            if (open.empty() || open.back().kind != DuckyBlock_If) {
                err = duckyLineTag(i) + (kind == DuckyBlock_Else ? "ELSE without IF" : "ELSE IF without IF");
                return false;
            }
            Open &b = open.back();
            if (b.hasElse) {
                err = duckyLineTag(i) + "ELSE after ELSE";
                return false;
            }
            prog.jump[b.lastBranch] = (int)i; // the previous branch, when false, continues here
            b.lastBranch = i;
            b.branches.push_back(i);
            if (kind == DuckyBlock_Else) b.hasElse = true;
        } else if (kind == DuckyBlock_EndIf) {
            if (open.empty() || open.back().kind != DuckyBlock_If) {
                err = duckyLineTag(i) + "END_IF without IF";
                return false;
            }
            Open b = open.back();
            open.pop_back();
            prog.jump[b.lastBranch] = (int)i; // last branch, when false, goes to END_IF
            for (size_t br : b.branches) prog.blockEnd[br] = (int)i;
        } else if (kind == DuckyBlock_EndWhile) {
            if (open.empty() || open.back().kind != DuckyBlock_While) {
                err = duckyLineTag(i) + "END_WHILE without WHILE";
                return false;
            }
            size_t w = open.back().line;
            open.pop_back();
            prog.jump[w] = (int)i;
            prog.jump[i] = (int)w;
        } else if (kind == DuckyBlock_EndFunction) {
            if (open.empty() || open.back().kind != DuckyBlock_Function) {
                err = duckyLineTag(i) + "END_FUNCTION without FUNCTION";
                return false;
            }
            size_t f = open.back().line;
            open.pop_back();
            prog.jump[f] = (int)i;
        }
    }

    if (!open.empty()) {
        const Open &b = open.back();
        const char *endName = "END_FUNCTION";
        if (b.kind == DuckyBlock_If) endName = "END_IF";
        else if (b.kind == DuckyBlock_While) endName = "END_WHILE";
        err = duckyLineTag(b.line) + "missing " + endName;
        return false;
    }
    return true;
}
#endif
