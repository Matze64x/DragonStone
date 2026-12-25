#pragma once

#include <string>

#include "model/model.hpp"

namespace app
{
// Makes some of the original's effects better: replaces or adds particles, by the name of the effect's file. Returns whether it has changed anything.
bool improve_effect(const std::string& file, model::Model& model);
} // namespace app
