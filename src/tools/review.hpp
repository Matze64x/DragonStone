#pragma once

#include <string_view>

#include "formats/game_files.hpp"

// Enters each level whose name contains the text as a new game would, and tells what looks wrong: doors that don't lead back, people to talk to who are enemies or
// have nothing to say, and fights without the player. Some of it is meant to be so, which only somebody who knows the story can tell.
void review(const formats::GameFiles& files, std::string_view text);
