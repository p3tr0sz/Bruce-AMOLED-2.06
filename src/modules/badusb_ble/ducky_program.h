#if !defined(LITE_VERSION)
#pragma once
// DuckyScript 3.0 program structure: DEFINE substitution and the block (IF / WHILE / FUNCTION)
// jump table built before a payload runs. Needs only Arduino's String, so the host unit tests
// (tests/unit/test/test_ducky) can build it without the HID stack.
#include <Arduino.h>
#include <map>
#include <vector>

enum DuckyBlockKind {
    DuckyBlock_None,
    DuckyBlock_If,
    DuckyBlock_ElseIf,
    DuckyBlock_Else,
    DuckyBlock_EndIf,
    DuckyBlock_While,
    DuckyBlock_EndWhile,
    DuckyBlock_Function,
    DuckyBlock_EndFunction
};

// Jump table built once by duckyBuildProgram(). Indexed by line; -1 means "no target".
struct DuckyProgram {
    // IF / ELSE IF: next branch line (ELSE IF or ELSE) or END_IF, taken when the condition is false.
    // WHILE: END_WHILE. END_WHILE: WHILE. FUNCTION: END_FUNCTION.
    std::vector<int> jump;
    // ELSE / ELSE IF: its END_IF, taken when the line is reached by falling out of a true branch.
    std::vector<int> blockEnd;
    // Function name -> line index of its FUNCTION line.
    std::map<String, size_t> functions;
};

// Handles a "DEFINE NAME value" line: stores it in `defines` and returns true; false for other lines.
bool duckyParseDefine(const String &line, std::map<String, String> &defines);
// Longest line DEFINE expansion may produce. Chained DEFINEs can double a line per step, so
// without a cap a short payload could exhaust the heap.
constexpr unsigned int DUCKY_DEFINE_MAX_LINE = 4096;
// Replaces DEFINE names in `line` ('#'-prefixed names anywhere, others as whole tokens only).
// Returns false, leaving `line` partly expanded, if a replacement would grow it past
// DUCKY_DEFINE_MAX_LINE (a line already longer is fine as long as no replacement grows it).
bool duckyApplyDefines(String &line, const std::map<String, String> &defines);

// True when a line at or after `from` is exactly `token` once trimmed.
bool duckyLineExistsAfter(const std::vector<String> &lines, size_t from, const char *token);

// "Line N: " prefix used by parse and runtime messages (N is 1-based).
String duckyLineTag(size_t lineIndex);
// True when trimmed text `t` is `word`, or starts with `word` followed by a space or '('.
bool duckyStartsWithWord(const String &t, const char *word);
// Classifies a trimmed line as a block keyword (IF, ELSE IF, WHILE, FUNCTION, ...).
DuckyBlockKind duckyBlockKind(const String &t);
// Condition text after a keyword (keywordLen chars), with a trailing " THEN" removed.
String duckyConditionText(const String &t, size_t keywordLen);
// Function name from "FUNCTION NAME" or "FUNCTION NAME()". Empty when there is no name.
String duckyFunctionName(const String &t);
bool duckyIsIdentifier(const String &s);
// Recognises a function call statement "NAME()". On success `name` holds NAME.
bool duckyCallName(const String &t, String &name);
// Builds the jump table. On error `err` gets "Line N: ..." and false is returned.
bool duckyBuildProgram(const std::vector<String> &lines, DuckyProgram &prog, String &err);
#endif
