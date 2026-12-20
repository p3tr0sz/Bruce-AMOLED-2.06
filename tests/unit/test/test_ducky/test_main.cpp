// Unit tests for the DuckyScript 3.0 parser: the expression evaluator and assignments
// (src/modules/badusb_ble/ducky_expr.*), DEFINE substitution and the block jump table
// (src/modules/badusb_ble/ducky_program.*).
// Run: ~/.platformio/penv/bin/pio test -d tests/unit -f test_ducky
#include "modules/badusb_ble/ducky_expr.cpp"
#include "modules/badusb_ble/ducky_program.cpp"
#include <unity.h>

#include <initializer_list>

namespace {

std::map<String, uint16_t> vars;
DuckyExprContext ctx;

// Hooks standing in for the interpreter's built-ins and user functions.
uint16_t jitterMax = 20;
bool getBuiltin(void *, const String &name, uint16_t &out) {
    if (name == "$_JITTER_MAX") {
        out = jitterMax;
        return true;
    }
    return false;
}
bool setBuiltin(void *, const String &name, uint16_t value) {
    if (name == "$_JITTER_MAX") {
        jitterMax = value;
        return true;
    }
    return false;
}
bool callFunction(void *, const String &name, uint16_t &out) {
    if (name == "ANSWER") {
        out = 42;
        return true;
    }
    return false;
}

// Evaluates `expr`, failing the test if it does not parse.
uint16_t eval(const char *expr) {
    uint16_t out = 0xBEEF;
    String err;
    if (!duckyEvalExpr(expr, ctx, out, err)) {
        String msg = String("'") + expr + "' failed: " + err;
        TEST_FAIL_MESSAGE(msg.c_str());
    }
    return out;
}

// Evaluates `expr`, expecting it to fail with `wantErr`.
void evalFails(const char *expr, const char *wantErr) {
    uint16_t out = 0;
    String err;
    const bool ok = duckyEvalExpr(expr, ctx, out, err);
    TEST_ASSERT_FALSE_MESSAGE(ok, expr);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(wantErr, err.c_str(), expr);
}

int assign(const char *line, String *errOut = nullptr) {
    String err;
    const int r = duckyTryAssign(line, ctx, err);
    if (errOut) *errOut = err;
    return r;
}

std::vector<String> lines(std::initializer_list<const char *> l) {
    std::vector<String> v;
    for (const char *s : l) v.push_back(s);
    return v;
}

// Builds a program, failing the test on a parse error.
DuckyProgram build(const std::vector<String> &src) {
    DuckyProgram prog;
    String err;
    if (!duckyBuildProgram(src, prog, err)) TEST_FAIL_MESSAGE(err.c_str());
    return prog;
}

void buildFails(const std::vector<String> &src, const char *wantErr) {
    DuckyProgram prog;
    String err;
    TEST_ASSERT_FALSE(duckyBuildProgram(src, prog, err));
    TEST_ASSERT_EQUAL_STRING(wantErr, err.c_str());
}

String nested(int depth) {
    String s;
    for (int i = 0; i < depth; i++) s += "(";
    s += "1";
    for (int i = 0; i < depth; i++) s += ")";
    return s;
}

} // namespace

void setUp() {
    vars.clear();
    jitterMax = 20;
    ctx = DuckyExprContext();
    ctx.vars = &vars;
    ctx.getBuiltin = getBuiltin;
    ctx.setBuiltin = setBuiltin;
    ctx.callFunction = callFunction;
}
void tearDown() {}

// ---- expressions: arithmetic ----
void test_expr_numbers() {
    TEST_ASSERT_EQUAL_UINT16(0, eval("0"));
    TEST_ASSERT_EQUAL_UINT16(1234, eval("1234"));
    TEST_ASSERT_EQUAL_UINT16(65535, eval("65535"));
    TEST_ASSERT_EQUAL_UINT16(255, eval("0xFF"));
    TEST_ASSERT_EQUAL_UINT16(0xABCD, eval("0xabcd"));
    TEST_ASSERT_EQUAL_UINT16(7, eval("  7  "));
}

void test_expr_bad_numbers() {
    evalFails("65536", "bad number");
    evalFails("0x10000", "bad number");
    evalFails("0x", "bad number");
    evalFails("12abc", "bad number");
}

void test_expr_precedence() {
    TEST_ASSERT_EQUAL_UINT16(14, eval("2 + 3 * 4"));
    TEST_ASSERT_EQUAL_UINT16(20, eval("(2 + 3) * 4"));
    TEST_ASSERT_EQUAL_UINT16(7, eval("1 + 12 / 2"));
    TEST_ASSERT_EQUAL_UINT16(1, eval("1 + 2 == 3"));       // + binds tighter than ==
    TEST_ASSERT_EQUAL_UINT16(1, eval("1 < 2 && 3 > 2"));   // comparisons tighter than &&
    TEST_ASSERT_EQUAL_UINT16(1, eval("0 && 0 || 1"));      // && tighter than ||
    TEST_ASSERT_EQUAL_UINT16(6, eval("2 | 4 & 4"));        // & tighter than |
    TEST_ASSERT_EQUAL_UINT16(16, eval("1 << 2 + 2"));      // + tighter than <<
    TEST_ASSERT_EQUAL_UINT16(18, eval("2 * 3 ^ 2"));       // ^ tighter than *
}

void test_expr_associativity() {
    TEST_ASSERT_EQUAL_UINT16(5, eval("10 - 3 - 2"));       // left
    TEST_ASSERT_EQUAL_UINT16(2, eval("16 / 4 / 2"));       // left
    TEST_ASSERT_EQUAL_UINT16(512, eval("2 ^ 3 ^ 2"));      // right: 2^(3^2)
}

void test_expr_16bit_wrap() {
    TEST_ASSERT_EQUAL_UINT16(0, eval("65535 + 1"));
    TEST_ASSERT_EQUAL_UINT16(65535, eval("0 - 1"));
    TEST_ASSERT_EQUAL_UINT16((uint16_t)(300 * 300), eval("300 * 300"));
    TEST_ASSERT_EQUAL_UINT16(0, eval("2 ^ 16"));
    TEST_ASSERT_EQUAL_UINT16(1, eval("5 ^ 0"));
}

void test_expr_division() {
    TEST_ASSERT_EQUAL_UINT16(3, eval("7 / 2"));
    TEST_ASSERT_EQUAL_UINT16(1, eval("7 % 2"));
    evalFails("1 / 0", "division by zero");
    evalFails("1 % 0", "division by zero");
    evalFails("1 / (2 - 2)", "division by zero");
}

void test_expr_shifts() {
    TEST_ASSERT_EQUAL_UINT16(0x8000, eval("1 << 15"));
    TEST_ASSERT_EQUAL_UINT16(0, eval("1 << 16"));
    TEST_ASSERT_EQUAL_UINT16(0, eval("0xFFFF >> 16"));
    TEST_ASSERT_EQUAL_UINT16(0x0F, eval("0xF0 >> 4"));
}

void test_expr_comparisons_and_logic() {
    TEST_ASSERT_EQUAL_UINT16(1, eval("3 == 3"));
    TEST_ASSERT_EQUAL_UINT16(0, eval("3 != 3"));
    TEST_ASSERT_EQUAL_UINT16(1, eval("2 <= 2"));
    TEST_ASSERT_EQUAL_UINT16(0, eval("2 < 2"));
    TEST_ASSERT_EQUAL_UINT16(1, eval("3 >= 2"));
    TEST_ASSERT_EQUAL_UINT16(1, eval("5 && 7"));          // logical results are 0 / 1
    TEST_ASSERT_EQUAL_UINT16(0, eval("5 && 0"));
    TEST_ASSERT_EQUAL_UINT16(1, eval("0 || 9"));
    TEST_ASSERT_EQUAL_UINT16(1, eval("TRUE"));
    TEST_ASSERT_EQUAL_UINT16(0, eval("FALSE"));
    TEST_ASSERT_EQUAL_UINT16(1, eval("TRUE == (1 == 1)"));
}

void test_expr_syntax_errors() {
    evalFails("", "syntax error");
    evalFails("-1", "syntax error");     // no unary operators in DuckyScript
    evalFails("!1", "syntax error");
    evalFails("(1 + 2", "syntax error");
    evalFails("1 + 2)", "syntax error");
    evalFails("1 +", "syntax error");
    evalFails("1 2", "syntax error");
    evalFails("BANANA", "syntax error"); // bare word that is not TRUE / FALSE / a call
    evalFails("$", "syntax error");
}

void test_expr_depth_limit() {
    TEST_ASSERT_EQUAL_UINT16(1, eval(nested(15).c_str()));
    evalFails(nested(16).c_str(), "expression too deep");
}

// ---- expressions: variables, built-ins, functions ----
void test_expr_variables() {
    vars["$COUNT"] = 5;
    vars["$X_2"] = 3;
    TEST_ASSERT_EQUAL_UINT16(15, eval("$COUNT * $X_2"));
    evalFails("$MISSING + 1", "undefined variable $MISSING");
}

void test_expr_builtins_go_through_hook() {
    TEST_ASSERT_EQUAL_UINT16(20, eval("$_JITTER_MAX"));
    evalFails("$_NOPE", "undefined variable $_NOPE");
    vars["$_SHADOW"] = 1; // a "$_" name never reads user storage
    evalFails("$_SHADOW", "undefined variable $_SHADOW");
}

void test_expr_function_calls() {
    TEST_ASSERT_EQUAL_UINT16(43, eval("ANSWER() + 1"));
    TEST_ASSERT_EQUAL_UINT16(42, eval("ANSWER ( )"));
    evalFails("NOPE()", "unknown function NOPE");
    evalFails("ANSWER(1)", "syntax error"); // no arguments in DuckyScript calls
}

// ---- assignments ----
void test_assign_var_with_value() {
    TEST_ASSERT_EQUAL_INT(1, assign("VAR $X = 2 + 3"));
    TEST_ASSERT_EQUAL_UINT16(5, vars["$X"]);
}

void test_assign_reassign_uses_old_value() {
    vars["$I"] = 9;
    TEST_ASSERT_EQUAL_INT(1, assign("$I = $I + 1"));
    TEST_ASSERT_EQUAL_UINT16(10, vars["$I"]);
}

void test_assign_bare_declaration() {
    TEST_ASSERT_EQUAL_INT(1, assign("VAR $NEW"));
    TEST_ASSERT_EQUAL_UINT16(0, vars["$NEW"]);
    vars["$KEEP"] = 7;
    TEST_ASSERT_EQUAL_INT(1, assign("VAR $KEEP")); // does not reset an existing variable
    TEST_ASSERT_EQUAL_UINT16(7, vars["$KEEP"]);
}

void test_assign_trims_line() {
    TEST_ASSERT_EQUAL_INT(1, assign("   VAR   $T   =   4   "));
    TEST_ASSERT_EQUAL_UINT16(4, vars["$T"]);
}

void test_assign_not_an_assignment() {
    TEST_ASSERT_EQUAL_INT(0, assign("STRING hello"));
    TEST_ASSERT_EQUAL_INT(0, assign("$X == 1"));     // comparison, not assignment
    TEST_ASSERT_EQUAL_INT(0, assign("$X"));          // bare variable without VAR
    TEST_ASSERT_EQUAL_INT(0, assign("VARIABLE $X = 1"));
    TEST_ASSERT_TRUE(vars.empty());
}

void test_assign_errors() {
    String err;
    TEST_ASSERT_EQUAL_INT(-1, assign("VAR $ = 1", &err));
    TEST_ASSERT_EQUAL_STRING("bad variable name", err.c_str());
    TEST_ASSERT_EQUAL_INT(-1, assign("VAR $X = 1 / 0", &err));
    TEST_ASSERT_EQUAL_STRING("division by zero", err.c_str());
    TEST_ASSERT_TRUE(vars.find("$X") == vars.end()); // failed assignment stores nothing
}

void test_assign_builtins() {
    String err;
    TEST_ASSERT_EQUAL_INT(1, assign("$_JITTER_MAX = 50"));
    TEST_ASSERT_EQUAL_UINT16(50, jitterMax);
    TEST_ASSERT_EQUAL_INT(-1, assign("$_RANDOM_SEED = 1", &err));
    TEST_ASSERT_EQUAL_STRING("read-only variable $_RANDOM_SEED", err.c_str());
    TEST_ASSERT_EQUAL_INT(-1, assign("VAR $_JITTER_MAX", &err));
    TEST_ASSERT_EQUAL_STRING("read-only variable $_JITTER_MAX", err.c_str());
}

void test_assign_without_storage() {
    ctx.vars = nullptr;
    String err;
    TEST_ASSERT_EQUAL_INT(-1, assign("VAR $X = 1", &err));
    TEST_ASSERT_EQUAL_STRING("no variable storage", err.c_str());
}

// ---- DEFINE ----
void test_define_parse() {
    std::map<String, String> d;
    TEST_ASSERT_TRUE(duckyParseDefine("DEFINE #URL https://example.com/a b", d));
    TEST_ASSERT_EQUAL_STRING("https://example.com/a b", d["#URL"].c_str());
    TEST_ASSERT_TRUE(duckyParseDefine("DEFINE   #EMPTY", d));
    TEST_ASSERT_EQUAL_STRING("", d["#EMPTY"].c_str());
    TEST_ASSERT_TRUE(duckyParseDefine("DEFINE #URL other", d)); // redefinition wins
    TEST_ASSERT_EQUAL_STRING("other", d["#URL"].c_str());
    TEST_ASSERT_FALSE(duckyParseDefine("STRING DEFINE #X 1", d));
    TEST_ASSERT_FALSE(duckyParseDefine("DEFINED", d));
}

void test_define_hash_names_replace_anywhere() {
    std::map<String, String> d = {{"#N", "42"}};
    String line = "STRING abc#N and #N!";
    duckyApplyDefines(line, d);
    TEST_ASSERT_EQUAL_STRING("STRING abc42 and 42!", line.c_str());
}

void test_define_plain_names_whole_token_only() {
    std::map<String, String> d = {{"HOST", "box"}};
    String line = "STRING HOST HOSTNAME MYHOST HOST_1 HOST.";
    duckyApplyDefines(line, d);
    TEST_ASSERT_EQUAL_STRING("STRING box HOSTNAME MYHOST HOST_1 box.", line.c_str());
}

void test_define_longest_name_first() {
    std::map<String, String> d = {{"#A", "x"}, {"#AB", "y"}};
    String line = "#AB #A";
    duckyApplyDefines(line, d);
    TEST_ASSERT_EQUAL_STRING("y x", line.c_str());
}

void test_define_value_containing_name_does_not_loop() {
    std::map<String, String> d = {{"#X", "#X#X"}};
    String line = "#X";
    duckyApplyDefines(line, d);
    TEST_ASSERT_EQUAL_STRING("#X#X", line.c_str());
}

void test_define_chain_expansion_is_capped() {
    // Each DEFINE doubles the line: 26 of them would make 2^25 copies. Must stop at the cap.
    std::map<String, String> d;
    String name = "#A";
    for (int n = 2; n <= 26; n++) {
        String longer = name + "A";
        d[longer] = name + name;
        name = longer;
    }
    d["#A"] = "x";
    String line = "STRING " + name;
    TEST_ASSERT_FALSE(duckyApplyDefines(line, d));
    TEST_ASSERT_TRUE(line.length() <= DUCKY_DEFINE_MAX_LINE);
}

void test_define_long_line_that_does_not_grow_is_fine() {
    String line;
    for (int i = 0; i < 5000; i++) line += "a";
    line += " #N";
    std::map<String, String> d = {{"#N", "1"}};
    TEST_ASSERT_TRUE(duckyApplyDefines(line, d));
    TEST_ASSERT_EQUAL_UINT32(5002, line.length());
}

void test_define_growth_up_to_cap_is_fine() {
    std::map<String, String> d = {{"#N", "0123456789"}};
    String line;
    for (int i = 0; i < 400; i++) line += "#N"; // 800 chars -> 4000
    TEST_ASSERT_TRUE(duckyApplyDefines(line, d));
    TEST_ASSERT_EQUAL_UINT32(4000, line.length());
}

// ---- line helpers ----
void test_block_kind() {
    TEST_ASSERT_EQUAL_INT(DuckyBlock_If, duckyBlockKind("IF ($X == 1) THEN"));
    TEST_ASSERT_EQUAL_INT(DuckyBlock_If, duckyBlockKind("IF($X)"));
    TEST_ASSERT_EQUAL_INT(DuckyBlock_ElseIf, duckyBlockKind("ELSE IF ($X == 2) THEN"));
    TEST_ASSERT_EQUAL_INT(DuckyBlock_Else, duckyBlockKind("ELSE"));
    TEST_ASSERT_EQUAL_INT(DuckyBlock_EndIf, duckyBlockKind("END_IF"));
    TEST_ASSERT_EQUAL_INT(DuckyBlock_While, duckyBlockKind("WHILE TRUE"));
    TEST_ASSERT_EQUAL_INT(DuckyBlock_EndWhile, duckyBlockKind("END_WHILE"));
    TEST_ASSERT_EQUAL_INT(DuckyBlock_Function, duckyBlockKind("FUNCTION GO()"));
    TEST_ASSERT_EQUAL_INT(DuckyBlock_EndFunction, duckyBlockKind("END_FUNCTION"));
    TEST_ASSERT_EQUAL_INT(DuckyBlock_None, duckyBlockKind("IFFY"));
    TEST_ASSERT_EQUAL_INT(DuckyBlock_None, duckyBlockKind("STRING IF x"));
    TEST_ASSERT_EQUAL_INT(DuckyBlock_None, duckyBlockKind("ELSEWHERE"));
}

void test_condition_text() {
    TEST_ASSERT_EQUAL_STRING("($X == 1)", duckyConditionText("IF ($X == 1) THEN", 2).c_str());
    TEST_ASSERT_EQUAL_STRING("($X == 1)", duckyConditionText("IF ($X == 1)THEN", 2).c_str());
    TEST_ASSERT_EQUAL_STRING("TRUE", duckyConditionText("WHILE TRUE", 5).c_str());
    TEST_ASSERT_EQUAL_STRING("$ATHEN", duckyConditionText("IF $ATHEN", 2).c_str()); // part of a name
    TEST_ASSERT_EQUAL_STRING("", duckyConditionText("IF THEN", 2).c_str());
}

void test_function_names_and_calls() {
    TEST_ASSERT_EQUAL_STRING("GO", duckyFunctionName("FUNCTION GO()").c_str());
    TEST_ASSERT_EQUAL_STRING("GO", duckyFunctionName("FUNCTION   GO").c_str());
    TEST_ASSERT_EQUAL_STRING("", duckyFunctionName("FUNCTION").c_str());

    TEST_ASSERT_TRUE(duckyIsIdentifier("_a1"));
    TEST_ASSERT_FALSE(duckyIsIdentifier("1a"));
    TEST_ASSERT_FALSE(duckyIsIdentifier("a-b"));
    TEST_ASSERT_FALSE(duckyIsIdentifier(""));

    String name;
    TEST_ASSERT_TRUE(duckyCallName("CHECK()", name));
    TEST_ASSERT_EQUAL_STRING("CHECK", name.c_str());
    TEST_ASSERT_FALSE(duckyCallName("CHECK", name));
    TEST_ASSERT_FALSE(duckyCallName("()", name));
    TEST_ASSERT_FALSE(duckyCallName("A B()", name));
}

void test_line_tag_is_one_based() { TEST_ASSERT_EQUAL_STRING("Line 1: ", duckyLineTag(0).c_str()); }

// ---- block jump table ----
void test_program_if_else_chain() {
    // 0 IF, 1 body, 2 ELSE IF, 3 body, 4 ELSE, 5 body, 6 END_IF
    DuckyProgram p = build(lines({"IF $A THEN", "STRING a", "ELSE IF $B THEN", "STRING b", "ELSE", "STRING c",
                                  "END_IF"}));
    TEST_ASSERT_EQUAL_INT(2, p.jump[0]); // IF false -> ELSE IF
    TEST_ASSERT_EQUAL_INT(4, p.jump[2]); // ELSE IF false -> ELSE
    TEST_ASSERT_EQUAL_INT(6, p.jump[4]); // ELSE (last branch) -> END_IF
    TEST_ASSERT_EQUAL_INT(6, p.blockEnd[2]); // falling into ELSE IF from a true branch -> END_IF
    TEST_ASSERT_EQUAL_INT(6, p.blockEnd[4]);
    TEST_ASSERT_EQUAL_INT(-1, p.blockEnd[0]);
    TEST_ASSERT_EQUAL_INT(-1, p.jump[1]);
}

void test_program_if_without_else() {
    DuckyProgram p = build(lines({"IF $A THEN", "STRING a", "END_IF"}));
    TEST_ASSERT_EQUAL_INT(2, p.jump[0]);
}

void test_program_while_jumps_both_ways() {
    DuckyProgram p = build(lines({"WHILE $I < 3", "$I = $I + 1", "END_WHILE"}));
    TEST_ASSERT_EQUAL_INT(2, p.jump[0]);
    TEST_ASSERT_EQUAL_INT(0, p.jump[2]);
}

void test_program_nesting() {
    // 0 WHILE, 1 IF, 2 ELSE, 3 END_IF, 4 END_WHILE
    DuckyProgram p = build(lines({"WHILE TRUE", "  IF $A THEN", "  ELSE", "  END_IF", "END_WHILE"}));
    TEST_ASSERT_EQUAL_INT(4, p.jump[0]);
    TEST_ASSERT_EQUAL_INT(0, p.jump[4]);
    TEST_ASSERT_EQUAL_INT(2, p.jump[1]);
    TEST_ASSERT_EQUAL_INT(3, p.jump[2]);
    TEST_ASSERT_EQUAL_INT(3, p.blockEnd[2]);
}

void test_program_functions_registered() {
    DuckyProgram p = build(lines({"FUNCTION A()", "STRING a", "END_FUNCTION", "FUNCTION B", "END_FUNCTION", "A()"}));
    TEST_ASSERT_EQUAL_UINT32(2, p.functions.size());
    TEST_ASSERT_EQUAL_UINT32(0, p.functions["A"]);
    TEST_ASSERT_EQUAL_UINT32(3, p.functions["B"]);
    TEST_ASSERT_EQUAL_INT(2, p.jump[0]);
    TEST_ASSERT_EQUAL_INT(4, p.jump[3]);
}

void test_program_skips_rem_and_string_blocks() {
    DuckyProgram p = build(lines({"REM_BLOCK", "IF this is a comment", "END_REM", "STRING", "WHILE typed text",
                                  "END_STRING", "STRINGLN", "END_IF typed too", "END_STRINGLN"}));
    for (int j : p.jump) TEST_ASSERT_EQUAL_INT(-1, j);
}

void test_program_stringln_without_end_is_not_a_block() {
    // A bare STRINGLN with no END_STRINGLN later is an ordinary line, so the IF below it counts.
    buildFails(lines({"STRINGLN", "IF $A THEN"}), "Line 2: missing END_IF");
}

void test_program_errors() {
    buildFails(lines({"STRING x", "END_IF"}), "Line 2: END_IF without IF");
    buildFails(lines({"ELSE"}), "Line 1: ELSE without IF");
    buildFails(lines({"ELSE IF $A"}), "Line 1: ELSE IF without IF");
    buildFails(lines({"IF $A", "ELSE", "ELSE", "END_IF"}), "Line 3: ELSE after ELSE");
    buildFails(lines({"IF $A", "ELSE", "ELSE IF $B", "END_IF"}), "Line 3: ELSE after ELSE");
    buildFails(lines({"END_WHILE"}), "Line 1: END_WHILE without WHILE");
    buildFails(lines({"WHILE TRUE", "END_IF"}), "Line 2: END_IF without IF");
    buildFails(lines({"END_FUNCTION"}), "Line 1: END_FUNCTION without FUNCTION");
    buildFails(lines({"WHILE TRUE"}), "Line 1: missing END_WHILE");
    buildFails(lines({"FUNCTION F()"}), "Line 1: missing END_FUNCTION");
    buildFails(lines({"IF $A", "WHILE TRUE", "END_WHILE"}), "Line 1: missing END_IF");
    buildFails(lines({"IF $A", "FUNCTION F()", "END_FUNCTION", "END_IF"}), "Line 2: FUNCTION inside block");
    buildFails(lines({"FUNCTION 9X()", "END_FUNCTION"}), "Line 1: bad FUNCTION name");
    buildFails(lines({"FUNCTION F", "END_FUNCTION", "FUNCTION F()", "END_FUNCTION"}), "Line 3: duplicate FUNCTION");
}

void test_program_unclosed_rem_hides_rest() {
    // Everything after an unterminated REM_BLOCK is a comment, so no block errors are reported.
    build(lines({"REM_BLOCK", "IF $A", "WHILE TRUE"}));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_expr_numbers);
    RUN_TEST(test_expr_bad_numbers);
    RUN_TEST(test_expr_precedence);
    RUN_TEST(test_expr_associativity);
    RUN_TEST(test_expr_16bit_wrap);
    RUN_TEST(test_expr_division);
    RUN_TEST(test_expr_shifts);
    RUN_TEST(test_expr_comparisons_and_logic);
    RUN_TEST(test_expr_syntax_errors);
    RUN_TEST(test_expr_depth_limit);
    RUN_TEST(test_expr_variables);
    RUN_TEST(test_expr_builtins_go_through_hook);
    RUN_TEST(test_expr_function_calls);
    RUN_TEST(test_assign_var_with_value);
    RUN_TEST(test_assign_reassign_uses_old_value);
    RUN_TEST(test_assign_bare_declaration);
    RUN_TEST(test_assign_trims_line);
    RUN_TEST(test_assign_not_an_assignment);
    RUN_TEST(test_assign_errors);
    RUN_TEST(test_assign_builtins);
    RUN_TEST(test_assign_without_storage);
    RUN_TEST(test_define_parse);
    RUN_TEST(test_define_hash_names_replace_anywhere);
    RUN_TEST(test_define_plain_names_whole_token_only);
    RUN_TEST(test_define_longest_name_first);
    RUN_TEST(test_define_value_containing_name_does_not_loop);
    RUN_TEST(test_define_chain_expansion_is_capped);
    RUN_TEST(test_define_long_line_that_does_not_grow_is_fine);
    RUN_TEST(test_define_growth_up_to_cap_is_fine);
    RUN_TEST(test_block_kind);
    RUN_TEST(test_condition_text);
    RUN_TEST(test_function_names_and_calls);
    RUN_TEST(test_line_tag_is_one_based);
    RUN_TEST(test_program_if_else_chain);
    RUN_TEST(test_program_if_without_else);
    RUN_TEST(test_program_while_jumps_both_ways);
    RUN_TEST(test_program_nesting);
    RUN_TEST(test_program_functions_registered);
    RUN_TEST(test_program_skips_rem_and_string_blocks);
    RUN_TEST(test_program_stringln_without_end_is_not_a_block);
    RUN_TEST(test_program_errors);
    RUN_TEST(test_program_unclosed_rem_hides_rest);
    return UNITY_END();
}
