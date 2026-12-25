#pragma once

#include <cstddef>
#include <filesystem>
#include <future>
#include <memory>
#include <optional>
#include <vector>

#include <glm/glm.hpp>

#include "sim/geometry.hpp"

class dtNavMesh;
class dtNavMeshQuery;
struct dtNavMeshParams;

namespace sim
{
// Where characters can walk in a level, and how they get from one place to another. It is made for those of the size of humans; larger ones use it as well.
class Navigation
{
public:
	// Takes a while in the background; whoever asks first waits for it, and gets the exception if it fails. With a directory, what it finds out is kept there for the next time.
	explicit Navigation(std::shared_ptr<const Geometry> geometry, std::filesystem::path cache_directory = {});
	explicit Navigation(const Geometry& geometry) : Navigation(std::make_shared<const Geometry>(geometry)) {}
	~Navigation();
	Navigation(const Navigation&) = delete;
	Navigation& operator=(const Navigation&) = delete;

	// The corners of the way, without the start. If there is none, it ends as close to the destination as possible. Empty if one can't walk at the start at all.
	std::vector<glm::vec3> find_path(glm::vec3 start, glm::vec3 destination);
	// The next place where one can walk, at most that far away horizontally; none if there is none.
	std::optional<glm::vec3> find_ground(glm::vec3 position, float max_distance) const;
	std::size_t get_polygon_count() const;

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
	// Everything else may only be used when this is there. The last one, so that it ends before the others are gone.
	std::shared_future<void> building;

	// also copies the tiles if somebody wants to keep them
	void build(const std::vector<glm::vec3>& vertices, const std::vector<int>& indices, const std::vector<glm::vec3>& places, std::vector<std::vector<std::byte>>* copies);
	void begin_mesh(const dtNavMeshParams& params);
	// it belongs to the mesh from now on
	void add_tile(unsigned char* data, int byte_size);
	void begin_query();
	// returns false if there is none that can be used
	bool read_cache(const std::filesystem::path& path);
	void write_cache(const std::filesystem::path& path, const std::vector<std::vector<std::byte>>& tiles) const;
};
} // namespace sim
