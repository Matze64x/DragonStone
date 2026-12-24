#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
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
	// a KFM file
	struct AnimationFile
	{
		// without the directory
		std::string name;
		// For which characters it is: those that have one of these bits as well. The lowest one means all.
		uint64_t sub_classes = 0;
	};
	// a kind of character with the same skeleton
	struct Prototype
	{
		std::string name;
		std::vector<Slot> slots;
		std::vector<AnimationFile> animation_files;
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
		// one bit for each that it belongs to, such as archers or shamans
		uint64_t sub_classes = 0;
	};

	// what can be put into a slot; some look different although they have the same shape
	struct Mesh
	{
		// the name of the file with it, without directory and ending
		std::string shape;
		// what the names of its textures begin with
		std::string texture;
	};

	std::vector<Prototype> prototypes;
	std::vector<Template> templates;
	// by their names in lower case
	std::unordered_map<std::string, Mesh> meshes;

	// ignores the case of ASCII letters; nullptr if there is none
	const Template* find_template(std::string_view name) const;
};

// throws a FormatError if the data isn't valid
CharacterCatalog read_character_catalog(std::span<const std::byte> data);
} // namespace formats
