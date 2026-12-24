#include "model/model.hpp"

#include <algorithm>
#include <cmath>

#include <glm/gtc/matrix_transform.hpp>

namespace model
{
glm::mat4 to_matrix(const Pose& pose)
{
	glm::mat4 matrix = glm::mat4_cast(pose.rotation);
	for (int i = 0; i < 3; i++) matrix[i] *= pose.scale;
	matrix[3] = glm::vec4(pose.translation, 1.0f);
	return matrix;
}

bool Material::is_constant() const
{
	const auto is_usual = [](const PicturePlace& place) { return place.offset == glm::vec2(0.0f) && place.scale == glm::vec2(1.0f) && place.angle == 0.0f; };
	const auto changes_picture = [](const MaterialChanges::Picture& picture) { return picture.offset_u || picture.offset_v || picture.angle || picture.scale_u || picture.scale_v; };
	return !changes.opacity && !changes.emission && std::ranges::all_of(places, is_usual) && std::ranges::none_of(changes.pictures, changes_picture);
}

MaterialState get_state(const Material& material, float seconds)
{
	const auto get = [&](const std::optional<Curve>& curve, float usual) { return curve ? curve->get(seconds) : usual; };
	const MaterialChanges& changes = material.changes;
	MaterialState state{.emission = material.emission, .opacity = get(changes.opacity, material.opacity)};
	if (changes.emission)
	{
		for (int i = 0; i < 3; i++) state.emission[i] = (*changes.emission)[std::size_t(i)].get(seconds);
	}
	for (std::size_t i = 0; i < state.pictures.size(); i++)
	{
		const PicturePlace& place = material.places[i];
		const MaterialChanges::Picture& change = changes.pictures[i];
		const glm::vec2 offset(get(change.offset_u, place.offset.x), get(change.offset_v, place.offset.y));
		const glm::vec2 scale(get(change.scale_u, place.scale.x), get(change.scale_v, place.scale.y));
		const float angle = get(change.angle, place.angle);
		const float cosine = std::cos(angle);
		const float sine = std::sin(angle);
		const glm::vec2 start = offset - place.center;
		glm::vec3& u = state.pictures[i].u;
		glm::vec3& v = state.pictures[i].v;
		u = glm::vec3(cosine, -sine, cosine * start.x - sine * start.y) * scale.x;
		v = glm::vec3(sine, cosine, sine * start.x + cosine * start.y) * scale.y;
		u.z += place.center.x;
		v.z += place.center.y;
	}
	return state;
}

std::optional<uint32_t> Model::find_node(std::string_view name) const
{
	const auto node = std::ranges::find(nodes, name, &Node::name);
	if (node == nodes.end()) return std::nullopt;
	return uint32_t(node - nodes.begin());
}

std::vector<Pose> Model::get_poses() const
{
	std::vector<Pose> poses;
	poses.reserve(nodes.size());
	for (const Node& node : nodes) poses.push_back(node.pose);
	return poses;
}

std::vector<glm::mat4> Model::place_nodes(std::span<const Pose> poses) const
{
	std::vector<glm::mat4> places(nodes.size());
	for (std::size_t i = 0; i < nodes.size(); i++)
	{
		const glm::mat4 local = to_matrix(poses[i]);
		places[i] = nodes[i].parent ? places[*nodes[i].parent] * local : local;
	}
	return places;
}

void Bounds::add(glm::vec3 point)
{
	min = glm::min(min, point);
	max = glm::max(max, point);
}

Bounds find_bounds(const Model& model, std::span<const glm::mat4> node_places)
{
	Bounds bounds;
	for (const Mesh& mesh : model.meshes)
	{
		std::vector<glm::mat4> bones;
		for (const Bone& bone : mesh.bones) bones.push_back(node_places[bone.node] * bone.from_mesh);
		for (std::size_t i = 0; i < mesh.vertices.size(); i++)
		{
			const glm::vec4 position(mesh.vertices[i].position, 1.0f);
			if (mesh.skinning.empty())
			{
				bounds.add(glm::vec3(node_places[mesh.node] * position));
				continue;
			}
			glm::vec4 sum(0.0f);
			for (std::size_t j = 0; j < weights_per_vertex; j++) sum += mesh.skinning[i].weights[j] * (bones[mesh.skinning[i].bones[j]] * position);
			bounds.add(glm::vec3(sum));
		}
	}
	return bounds;
}
} // namespace model
