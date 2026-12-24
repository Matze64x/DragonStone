#include <catch2/catch_test_macros.hpp>

#include "formats/byte_writer.hpp"
#include "formats/character_catalog.hpp"
#include "formats/damage.hpp"
#include "formats/gamebryo_writer.hpp"

namespace
{
void append_numbers(std::vector<std::byte>& data, const std::vector<uint32_t>& numbers)
{
	for (const uint32_t number : numbers) append_u32(data, number);
}

// these strings end with a zero that counts
void append_text_with_end(std::vector<std::byte>& data, const std::string& text)
{
	append_string(data, text + '\0');
}

std::vector<std::byte> make_catalog()
{
	constexpr uint32_t none = 0xffffffff;
	const std::vector<std::string> strings{"HumanMale", "torso", "handR", "Bone_Weapon_01", "M_Bandit", "Human_M_Base.kfm", "Archer.kfm", "hero.nif", "M_Torso_Bandit", "M_Torso_Archer"};
	std::vector<std::byte> prototype;
	append_numbers(prototype, {0, none, 0, 4});
	// one level of detail, two hashes of slots, one with its name, two files with animations, two slots
	append_numbers(prototype, {1, 0, 0, 0});
	append_numbers(prototype, {2, 111, 222});
	append_numbers(prototype, {1, 111, 1});
	append_numbers(prototype, {2, 5, 6});
	append_numbers(prototype, {2, 111, 1, 222, 2});
	std::vector<std::byte> torso;
	append_numbers(torso, {1, none, 111, 1, 333, 2, 7, 8});
	std::vector<std::byte> hand;
	append_numbers(hand, {2, 3, 222, 0, 0});
	std::vector<std::byte> character;
	append_numbers(character, {4, 0, 0, 7, 2});
	append_text_with_end(character, "torso");
	append_text_with_end(character, "M_Torso_Bandit");
	append_text_with_end(character, "handR");
	append_text_with_end(character, "");
	append_numbers(character, {5, 6});
	const auto make_block = [](const std::vector<uint32_t>& numbers)
	{
		std::vector<std::byte> data;
		append_numbers(data, numbers);
		return data;
	};
	// a property of another name comes first
	constexpr uint32_t sub_class = 0xb148a560;
	const std::vector<std::byte> for_all = make_block({2, 55, 8, 0, sub_class, 1, 0});
	const std::vector<std::byte> for_archers = make_block({1, sub_class, 0, 2});
	// the shape of one mesh with the textures of another one
	std::vector<std::byte> mesh;
	append_numbers(mesh, {7, 8});
	mesh.push_back(std::byte(1));
	append_numbers(mesh, {111, 1, 444, 9});
	std::vector<std::byte> entry;
	append_numbers(entry, {9, 4, 3});
	entry.push_back(std::byte(0));
	append_numbers(entry, {444, 4});
	return make_gamebryo_file({{"CModelPrototype", prototype}, {"CSlot", torso}, {"CSlot", hand}, {"CModelTemplate", character}, {"CPropertyGroup", for_all}, {"CKFMDescriptor", make_block({5, 4})}, {"CKFMDescriptor", make_block({6, 7})}, {"CPropertyGroup", for_archers}, {"CMesh", mesh}, {"CMeshEntry", entry}}, strings);
}
} // namespace

TEST_CASE("the catalog has characters, their parts and what carries them")
{
	const formats::CharacterCatalog catalog = formats::read_character_catalog(make_catalog());
	REQUIRE(catalog.meshes.contains("m_torso_archer"));
	CHECK(catalog.meshes.at("m_torso_archer").shape == "M_Torso_Bandit");
	CHECK(catalog.meshes.at("m_torso_archer").texture == "M_Bandit");
	REQUIRE(catalog.prototypes.size() == 1);
	CHECK(catalog.prototypes[0].name == "HumanMale");
	REQUIRE(catalog.prototypes[0].slots.size() == 2);
	CHECK(catalog.prototypes[0].slots[0].name == "torso");
	CHECK(catalog.prototypes[0].slots[0].bone.empty());
	CHECK(catalog.prototypes[0].slots[1].bone == "Bone_Weapon_01");
	const formats::CharacterCatalog::Template* const character = catalog.find_template("m_bandit");
	REQUIRE(character);
	CHECK(character->prototype == 0);
	REQUIRE(character->parts.size() == 2);
	CHECK(character->parts[0].mesh == "M_Torso_Bandit");
	CHECK(character->parts[1].slot == "handR");
	CHECK(character->parts[1].mesh.empty());
	CHECK_FALSE(catalog.find_template("nobody"));
	const std::vector<formats::CharacterCatalog::AnimationFile>& animation_files = catalog.prototypes[0].animation_files;
	REQUIRE(animation_files.size() == 2);
	CHECK(animation_files[0].name == "Human_M_Base.kfm");
	CHECK(animation_files[0].sub_classes == 1);
	CHECK(animation_files[1].sub_classes == character->sub_classes);
	CHECK(character->sub_classes == uint64_t(2) << 32u);
}

TEST_CASE("a damaged catalog is read or rejected, but nothing else happens")
{
	check_damaged(make_catalog(), [](std::span<const std::byte> data) { formats::read_character_catalog(data); });
}
