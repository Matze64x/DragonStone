#include "model/model.hpp"

#include <algorithm>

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
