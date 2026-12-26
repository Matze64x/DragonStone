#pragma once

#include <string_view>

#include "formats/game_files.hpp"

// Enters each level whose name contains the text as a new game would, and tells what looks wrong: doors that don't lead back, people to talk to who are enemies or
// have nothing to say, and fights without the player. Some of it is meant to be so, which only somebody who knows the story can tell.
void review(const formats::GameFiles& files, std::string_view text);
// Begins a new game in a level, gives the story commands of the original's makers (separated by commas, a number waits for so many seconds, "kill" removes all enemies from
// then on, "spare" ends that, "destroy <part of a name>" kills whoever has it, "count" tells how many there are, "travel <level>" goes to another level, "talk <name>" speaks to somebody, "go <name>" goes to a point or an area, "who" tells who is near, and which doors, "follow <name>" stays next to somebody, "defend <name>" also
// shoots at the enemies there, "level <number>" makes the hero that strong, "at <x> <y> <z>" puts the hero there, "where" tells where and how the hero is,
// "join" lets somebody new play as well, "player <number>" lets that one follow the commands, "choose <text>|<text>" takes answers with them from then on, "heroes" tells what they are like) and tells what happens until the time is over.
void play_scene(const formats::GameFiles& files, const std::string& level_name, std::string_view commands, float seconds);
