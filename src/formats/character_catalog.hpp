#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace formats
{
// Which characters there are and what they are made of, from MdlManBinary.nif (see docs/formats/character_catalog.md).
struct CharacterCatalog
{
	// a place for a mesh, such as the head or the right hand
	struct Slot
	{
		std::string name;
		// that carries the mesh; empty if the mesh has its own bones
		std::string bone;
	};
	// a kind of character with the same skeleton
	struct Prototype
	{
		std::string name;
		std::vector<Slot> slots;
	};
	// a certain character
	struct Template
	{
		struct Part
		{
			std::string slot;
			// empty if nothing is there
			std::string mesh;
		};

		std::string name;
		// among the prototypes
		std::size_t prototype = 0;
		std::vector<Part> parts;
	};

	std::vector<Prototype> prototypes;
	std::vector<Template> templates;

	// ignores the case of ASCII letters; nullptr if there is none
	const Template* find_template(std::string_view name) const;
};

// throws a FormatError if the data isn't valid
CharacterCatalog read_character_catalog(std::span<const std::byte> data);
} // namespace formats
