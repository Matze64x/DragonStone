#include <cmath>
#include <numbers>
#include <optional>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "formats/archive_writer.hpp"
#include "formats/byte_writer.hpp"
#include "formats/error.hpp"
#include "formats/game_files.hpp"
#include "formats/nif_writer.hpp"
#include "model/animation.hpp"
#include "model/loader.hpp"
#include "model/model.hpp"
#include "model/texture_cache.hpp"

namespace
{
using Catch::Approx;

const formats::GameFiles no_files({});

model::Model build(const NifWriter& writer)
{
	model::TextureCache textures(no_files);
	return model::build_model(formats::read_nif(writer.finish()), "test", textures);
}

// The mesh is moved by "Upper", which is 20 above "Lower". Each vertex belongs to both by a half.
NifWriter make_skinned_model()
{
	NifWriter writer;
	writer.add_node("Scene Root", {1, 3});
	writer.add_node("Lower", {2});
	writer.add_node("Upper", {}, {0.0f, 0.0f, 20.0f});
	const uint32_t data = 4;
	writer.add_mesh("Skin", data, 5, {});
	writer.add_square_data();
	std::vector<std::byte> skin;
	append_u32(skin, 6);
	append_u32(skin, nothing);
	append_u32(skin, 0);
	append_u32(skin, 2);
	append_u32(skin, 1);
	append_u32(skin, 2);
	writer.add("NiSkinInstance", skin);
	std::vector<std::byte> skin_data;
	append_identity(skin_data);
	append_u32(skin_data, 2);
	append_u8(skin_data, 1);
	for (const float height : {0.0f, -20.0f})
	{
		append_floats(skin_data, {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, height, 1.0f});
		append_floats(skin_data, {0.0f, 0.0f, 0.0f, 0.0f});
		append_u16(skin_data, 0);
		append_floats(skin_data, {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f});
		append_u16(skin_data, 4);
		for (std::size_t i = 0; i < 4; i++)
		{
			append_u16(skin_data, i);
			// they don't have to add up to 1 in the file
			append_floats(skin_data, {0.25f});
		}
	}
	writer.add("NiSkinData", skin_data);
	return writer;
}
} // namespace

TEST_CASE("nodes are placed relative to their parents")
{
	model::Model model;
	model.nodes = {{.name = "a", .parent = std::nullopt, .pose = {.translation = {1.0f, 2.0f, 3.0f}, .rotation = glm::angleAxis(std::numbers::pi_v<float> / 2.0f, glm::vec3(0.0f, 0.0f, 1.0f)), .scale = 2.0f}}, {.name = "b", .parent = 0, .pose = {.translation = {5.0f, 0.0f, 0.0f}}}};
	const std::vector<glm::mat4> places = model.place_nodes(model.get_poses());
	// a quarter turn takes the first axis to the second one
	CHECK(places[1][3].x == Approx(1.0f).margin(1e-4));
	CHECK(places[1][3].y == Approx(12.0f));
	CHECK(places[1][3].z == Approx(3.0f));
	CHECK(model.find_node("b") == 1);
	CHECK_FALSE(model.find_node("c"));
}

TEST_CASE("a model is built from a file without what is hidden")
{
	NifWriter writer;
	writer.add_node("Scene Root", {1, 2});
	writer.add_node("Place", {3}, {0.0f, 0.0f, 100.0f});
	writer.add_node("Hidden", {5}, {0.0f, 0.0f, 0.0f}, 1);
	writer.add_mesh("Square", 4, nothing, {});
	writer.add_square_data();
	writer.add_mesh("Unseen", 4, nothing, {});
	const model::Model model = build(writer);
	REQUIRE(model.meshes.size() == 1);
	const model::Mesh& mesh = model.meshes[0];
	CHECK(mesh.name == "Square");
	CHECK(mesh.indices == std::vector<uint32_t>{0, 1, 2, 0, 2, 3});
	// the bitangent is the other way round than the cross product of normal and tangent
	CHECK(mesh.vertices[0].tangent == glm::vec4(1.0f, 0.0f, 0.0f, -1.0f));
	const model::Bounds bounds = model::find_bounds(model, model.place_nodes(model.get_poses()));
	CHECK(bounds.min == glm::vec3(0.0f, 0.0f, 100.0f));
	CHECK(bounds.max == glm::vec3(10.0f, 10.0f, 100.0f));
}

TEST_CASE("the colors of vertices only count if a property tells so")
{
	const auto get_color = [](std::optional<std::size_t> flags)
	{
		NifWriter writer;
		writer.add_node("Scene Root", {1});
		writer.add_mesh("Square", 2, nothing, flags ? std::vector<uint32_t>{3} : std::vector<uint32_t>{});
		writer.add_square_data(true);
		std::vector<std::byte> property;
		append_u32(property, nothing);
		append_u32(property, 0);
		append_u32(property, nothing);
		append_u16(property, flags.value_or(0));
		writer.add("NiVertexColorProperty", property);
		return build(writer).meshes.at(0).vertices.at(0).color;
	};
	CHECK(get_color(std::nullopt) == glm::vec4(1.0f));
	CHECK(get_color(8) == glm::vec4(1.0f));
	CHECK(get_color(40) == glm::vec4(0.0f));
}

TEST_CASE("the finest level of detail is the one for the closest distance")
{
	NifWriter writer;
	const auto add_lod_node = [&](const std::vector<uint32_t>& children)
	{
		std::vector<std::byte> data;
		append_u32(data, nothing);
		append_u32(data, 0);
		append_u32(data, nothing);
		append_u16(data, 0);
		append_floats(data, {0.0f, 0.0f, 0.0f});
		append_floats(data, {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f});
		append_u32(data, 0);
		append_u32(data, nothing);
		append_u32(data, children.size());
		for (const uint32_t child : children) append_u32(data, child);
		append_u32(data, 0);
		append_u16(data, 0);
		append_u32(data, 0);
		append_u32(data, 1);
		writer.add("NiLODNode", data);
	};
	add_lod_node({2, 3, 4});
	std::vector<std::byte> ranges;
	append_floats(ranges, {0.0f, 0.0f, 0.0f});
	append_u32(ranges, 3);
	append_floats(ranges, {100.0f, 1000.0f, 10.0f, 100.0f, 0.0f, 10.0f});
	writer.add("NiRangeLODData", ranges);
	writer.add_mesh("Low", 5, nothing, {});
	writer.add_mesh("Medium", 5, nothing, {});
	// this one is in a file of its own
	writer.add_node("High", {});
	writer.add_square_data();
	const model::Model model = build(writer);
	REQUIRE(model.meshes.size() == 1);
	CHECK(model.meshes[0].name == "Medium");
}

TEST_CASE("bones move the vertices of a mesh together")
{
	const model::Model model = build(make_skinned_model());
	REQUIRE(model.meshes.size() == 1);
	REQUIRE(model.meshes[0].skinning.size() == 4);
	CHECK(model.meshes[0].skinning[0].weights[0] == Approx(0.5f));
	std::vector<model::Pose> poses = model.get_poses();
	// as it was made
	CHECK(model::find_bounds(model, model.place_nodes(poses)).max.z == Approx(0.0f).margin(1e-4));
	poses[*model.find_node("Upper")].translation.z = 30.0f;
	CHECK(model::find_bounds(model, model.place_nodes(poses)).max.z == Approx(5.0f));
	poses[*model.find_node("Lower")].translation.z = 10.0f;
	CHECK(model::find_bounds(model, model.place_nodes(poses)).max.z == Approx(15.0f));
}

TEST_CASE("a part of a character gets the skeleton next to it")
{
	const auto to_text = [](const std::vector<std::byte>& data) { return std::string(reinterpret_cast<const char*>(data.data()), data.size()); };
	// the part only has the names of the bones, all of them at the same place
	NifWriter skeleton;
	skeleton.add_node("Scene Root", {1});
	skeleton.add_node("Lower", {2}, {0.0f, 0.0f, 7.0f});
	skeleton.add_node("Upper", {}, {0.0f, 0.0f, 20.0f});
	const std::vector<TestEntry> entries{{"Win32\\Characters\\Human\\Skeleton.nif", to_text(skeleton.finish())}, {"Win32\\Characters\\Human\\Meshes\\Body.nif", to_text(make_skinned_model().finish())}};
	const TemporaryDirectory directory;
	const formats::GameFiles files({directory.write("a.dv2", make_archive(entries))});
	model::TextureCache textures(files);
	const model::Model model = model::load_model(files, {}, "Win32/Characters/Human/Meshes/Body.nif", textures).model;
	CHECK(model.nodes.size() == 3);
	CHECK(model::find_bounds(model, model.place_nodes(model.get_poses())).max.z == Approx(7.0f));
}

TEST_CASE("a node within itself is rejected or left out")
{
	NifWriter writer;
	writer.add_node("Scene Root", {1});
	writer.add_node("Loop", {0});
	CHECK(build(writer).nodes.size() == 2);
}

TEST_CASE("an animation follows its curve from the first to the last point")
{
	NifWriter writer;
	const uint32_t spline = writer.add_spline({-32767, -32767, 0, 32767, 32767}, 2.0f);
	writer.add_sequence("Walk", {{"Node", spline}, {"Missing", spline}}, 2.0f);
	const std::vector<model::Animation> animations = model::read_animations(formats::read_nif(writer.finish()));
	REQUIRE(animations.size() == 1);
	const model::Animation& animation = animations[0];
	CHECK(animation.get_name() == "Walk");
	CHECK(animation.get_duration() == 2.0f);
	CHECK_FALSE(animation.is_repeated());

	model::Model model;
	model.nodes = {{.name = "Other", .parent = std::nullopt, .pose = {}}, {.name = "Node", .parent = 0, .pose = {}}};
	const std::vector<std::optional<uint32_t>> nodes = animation.find_nodes(model);
	CHECK(nodes == std::vector<std::optional<uint32_t>>{1, std::nullopt});
	const auto get_place = [&](float seconds)
	{
		std::vector<model::Pose> poses = model.get_poses();
		animation.apply(seconds, nodes, poses);
		CHECK(poses[0].translation == glm::vec3(0.0f));
		return poses[1].translation.x;
	};
	CHECK(get_place(0.0f) == Approx(0.0f).margin(1e-3));
	CHECK(get_place(1.0f) == Approx(50.0f));
	CHECK(get_place(2.0f) == Approx(100.0f));
	// it stays at its end
	CHECK(get_place(5.0f) == Approx(100.0f));
	float last = -1.0f;
	for (int i = 0; i <= 20; i++)
	{
		const float place = get_place(float(i) * 0.1f);
		CHECK(place > last);
		last = place;
	}
}

TEST_CASE("nodes move on their own, each group with the same length together")
{
	NifWriter writer;
	const uint32_t spline = writer.add_spline({-32767, -32767, 0, 32767, 32767}, 2.0f);
	const uint32_t first = writer.add_transform_controller(spline, 2.0f);
	const uint32_t second = writer.add_transform_controller(spline, 1.0f);
	const uint32_t still = writer.add_transform_controller(nothing, 2.0f);
	writer.add_node("Fish", {}, {0.0f, 0.0f, 0.0f}, 0, first);
	writer.add_node("Shoal", {}, {0.0f, 0.0f, 0.0f}, 0, first);
	writer.add_node("Bird", {}, {0.0f, 0.0f, 0.0f}, 0, second);
	writer.add_node("Stone", {}, {0.0f, 0.0f, 0.0f}, 0, still);
	writer.add_node("Tree", {});
	const std::vector<model::Animation> movements = model::read_own_movements(formats::read_nif(writer.finish()));
	REQUIRE(movements.size() == 2);
	CHECK(movements[0].get_duration() == 2.0f);
	CHECK(movements[1].get_duration() == 1.0f);

	model::Model model;
	model.nodes = {{.name = "Fish", .parent = std::nullopt, .pose = {}}, {.name = "Shoal", .parent = std::nullopt, .pose = {}}, {.name = "Bird", .parent = std::nullopt, .pose = {}}, {.name = "Stone", .parent = std::nullopt, .pose = {}}};
	const std::vector<std::optional<uint32_t>> nodes = movements[0].find_nodes(model);
	CHECK(nodes == std::vector<std::optional<uint32_t>>{0, 1});
	std::vector<model::Pose> poses = model.get_poses();
	movements[0].apply(1.0f, nodes, poses);
	CHECK(poses[0].translation.x == Approx(50.0f));
	CHECK(poses[3].translation.x == 0.0f);
	// the file may refer to itself
	NifWriter damaged;
	const uint32_t loop = damaged.add_transform_controller(0, 1.0f);
	damaged.add_node("Loop", {}, {0.0f, 0.0f, 0.0f}, 0, loop);
	CHECK(model::read_own_movements(formats::read_nif(damaged.finish())).empty());
}

TEST_CASE("an animation whose curve has too few points is rejected")
{
	NifWriter writer;
	const uint32_t spline = writer.add_spline({0, 0, 0}, 1.0f);
	writer.add_sequence("Walk", {{"Node", spline}}, 1.0f);
	const formats::NifFile file = formats::read_nif(writer.finish());
	CHECK_THROWS_AS(model::read_animations(file), formats::FormatError);
}

TEST_CASE("textures have the name of the game's file")
{
	CHECK(model::TextureCache::to_file_name("C:\\Art\\Prp_Anvil_A_DM.tga") == "win32/textures/prp_anvil_a_dm.nif");
	CHECK(model::TextureCache::to_file_name("plain") == "win32/textures/plain.nif");
}

TEST_CASE("materials change over time")
{
	model::Material material{.emission = glm::vec3(0.5f), .opacity = 0.75f};
	CHECK(material.is_constant());
	const model::MaterialState usual = model::get_state(material, 3.0f);
	CHECK(usual.emission == glm::vec3(0.5f));
	CHECK(usual.opacity == 0.75f);
	CHECK(glm::dot(usual.pictures[0].u, glm::vec3(0.25f, 0.5f, 1.0f)) == Catch::Approx(0.25f));
	CHECK(glm::dot(usual.pictures[0].v, glm::vec3(0.25f, 0.5f, 1.0f)) == Catch::Approx(0.5f));

	const auto make_curve = [](float end) { return model::Curve{.keys = {{.time = 0.0f, .value = 0.0f}, {.time = 2.0f, .value = end}}, .start_time = 0.0f, .stop_time = 2.0f}; };
	material.changes.opacity = make_curve(1.0f);
	material.changes.emission = std::array{make_curve(2.0f), make_curve(4.0f), make_curve(0.0f)};
	material.changes.pictures[1].offset_u = make_curve(1.0f);
	material.places[2] = {.scale = glm::vec2(2.0f), .center = glm::vec2(0.5f)};
	CHECK_FALSE(material.is_constant());
	// it begins again after two seconds
	const model::MaterialState state = model::get_state(material, 3.0f);
	CHECK(state.opacity == Catch::Approx(0.5f));
	CHECK(state.emission.x == Catch::Approx(1.0f));
	CHECK(state.emission.y == Catch::Approx(2.0f));
	CHECK(state.emission.z == Catch::Approx(0.0f));
	CHECK(state.pictures[1].u.z == Catch::Approx(0.5f));
	// the center stays where it is, and the corner moves away
	CHECK(glm::dot(state.pictures[2].u, glm::vec3(0.5f, 0.5f, 1.0f)) == Catch::Approx(0.5f));
	CHECK(glm::dot(state.pictures[2].u, glm::vec3(1.0f, 0.0f, 1.0f)) == Catch::Approx(1.5f));
}
