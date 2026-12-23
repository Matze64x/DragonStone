#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <vector>

#include <glm/glm.hpp>

#include "sim/geometry.hpp"

class dtNavMesh;
class dtNavMeshQuery;

namespace sim
{
// Where characters can walk in a level, and how they get from one place to another. It is made for those of the size of humans; larger ones use it as well.
class Navigation
{
public:
	explicit Navigation(const Geometry& geometry);
	~Navigation();
	Navigation(const Navigation&) = delete;
	Navigation& operator=(const Navigation&) = delete;

	// The corners of the way, without the start. If there is none, it ends as close to the destination as possible. Empty if one can't walk at the start at all.
	std::vector<glm::vec3> find_path(glm::vec3 start, glm::vec3 destination);
	// The next place where one can walk, at most that far away horizontally; none if there is none.
	std::optional<glm::vec3> find_ground(glm::vec3 position, float max_distance) const;
	std::size_t get_polygon_count() const { return polygon_count; }

private:
	struct Deleter
	{
		void operator()(dtNavMesh* mesh) const;
		void operator()(dtNavMeshQuery* query) const;
	};

	// neither exists if there is no ground
	std::unique_ptr<dtNavMesh, Deleter> mesh;
	std::unique_ptr<dtNavMeshQuery, Deleter> query;
	std::size_t polygon_count = 0;
};
} // namespace sim
