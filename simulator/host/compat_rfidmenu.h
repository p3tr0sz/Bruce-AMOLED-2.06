// Force-included for src/core/menu_items/RFIDMenu.cpp only.
//
// The menu starts the tag tool with the statement `TagOMatic(TagOMatic::SCAN_MODE);`.
// GCC (the firmware compiler) reads that as a temporary object; clang reads it as the
// declaration of a variable called `TagOMatic::SCAN_MODE` and rejects it. Routing the
// call through a function gives clang the meaning GCC already uses, without touching
// the firmware source.
#pragma once
#include "modules/rfid/tag_o_matic.h"
static inline void sim_run_tag_o_matic() { TagOMatic tool; }
static inline void sim_run_tag_o_matic(TagOMatic::RFID_State state) { TagOMatic tool(state); }
#define TagOMatic(...) sim_run_tag_o_matic(__VA_ARGS__)
