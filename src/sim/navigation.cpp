#include "sim/navigation.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <thread>

#include <DetourNavMesh.h>
#include <DetourNavMeshBuilder.h>
#include <DetourNavMeshQuery.h>
#include <Recast.h>

namespace sim
{
namespace
{
// all in meters
constexpr float cell_size = 0.2f;
constexpr float cell_height = 0.1f;
constexpr float agent_radius = 0.35f;
constexpr float agent_height = 1.7f;
constexpr float max_climb = 0.45f;
constexpr float max_slope_degrees = 50.0f;
constexpr float max_edge_length = 12.0f;
constexpr int cells_per_tile = 160;
constexpr float tile_size = cell_size * float(cells_per_tile);
// how many tiles around a place are prepared
constexpr int tiles_around_places = 3;
constexpr int vertices_per_polygon = 6;
// the library has 32 bits for tile, polygon and a counter that has to have at least 10
constexpr int index_bits = 22;
constexpr int max_nodes = 8192;
constexpr int max_path_polygons = 1024;
constexpr int max_path_corners = 256;
constexpr uint16_t walkable_flag = 1;

// for the library, the second axis points up
glm::vec3 to_library(glm::vec3 position)
{
	return {position.x, position.z, -position.y};
}

glm::vec3 from_library(const float* position)
{
	return {position[0], -position[2], position[1]};
}

struct TriangleSoup
{
	std::vector<glm::vec3> vertices;
	std::vector<int> indices;
};

TriangleSoup collect_triangles(const Geometry& geometry)
{
	TriangleSoup soup;
	for (const SolidPlacement& placement : geometry.placements)
	{
		// their visible parts are there twice
		if (placement.is_barrier || placement.is_water || placement.is_dragon_wall) continue;
		if (placement.is_door) continue;
		const SolidMesh& mesh = geometry.meshes.at(placement.mesh);
		const int first = int(soup.vertices.size());
		for (const glm::vec3& vertex : mesh.vertices) soup.vertices.push_back(to_library(glm::vec3(placement.transform * glm::vec4(vertex, 1.0f))));
		for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
		{
			for (std::size_t j = 0; j < 3; j++) soup.indices.push_back(first + int(mesh.indices[i + j]));
		}
	}
	return soup;
}

template<class T, void (*free)(T*)>
struct LibraryDeleter
{
	void operator()(T* object) const { free(object); }
};
template<class T, void (*free)(T*)>
using LibraryPointer = std::unique_ptr<T, LibraryDeleter<T, free>>;

struct TileData
{
	unsigned char* data = nullptr;
	int byte_size = 0;
	std::size_t polygon_count = 0;
};

// Without data if one can't walk there. The triangles are those that touch the tile with its border.
TileData build_tile(const TriangleSoup& soup, const std::vector<int>& triangles, const dtNavMeshParams& params, glm::ivec2 tile)
{
	glm::vec2 heights(std::numeric_limits<float>::max(), std::numeric_limits<float>::lowest());
	for (const int index : triangles)
	{
		const float height = soup.vertices[std::size_t(index)].y;
		heights = {std::min(heights.x, height), std::max(heights.y, height)};
	}
	heights += glm::vec2(-1.0f, agent_height + 1.0f);
	rcConfig config{};
	config.cs = cell_size;
	config.ch = cell_height;
	config.walkableSlopeAngle = max_slope_degrees;
	config.walkableHeight = int(std::ceil(agent_height / cell_height));
	config.walkableClimb = int(std::floor(max_climb / cell_height));
	config.walkableRadius = int(std::ceil(agent_radius / cell_size));
	config.maxEdgeLen = int(max_edge_length / cell_size);
	config.maxSimplificationError = 1.3f;
	config.minRegionArea = 64;
	config.mergeRegionArea = 400;
	config.maxVertsPerPoly = vertices_per_polygon;
	config.tileSize = cells_per_tile;
	config.borderSize = config.walkableRadius + 3;
	config.width = config.tileSize + config.borderSize * 2;
	config.height = config.width;
	// the heights between the corners don't matter, as whoever walks is put on the ground anyway
	// 0 makes the library read memory that it hasn't set.
	config.detailSampleDist = 1000.0f;
	config.detailSampleMaxError = 1.0f;
	const float border = float(config.borderSize) * cell_size;
	const std::array<float, 3> tile_min{params.orig[0] + float(tile.x) * tile_size, heights.x, params.orig[2] + float(tile.y) * tile_size};
	config.bmin[0] = tile_min[0] - border;
	config.bmin[1] = heights.x;
	config.bmin[2] = tile_min[2] - border;
	config.bmax[0] = tile_min[0] + tile_size + border;
	config.bmax[1] = heights.y;
	config.bmax[2] = tile_min[2] + tile_size + border;

	rcContext context(false);
	std::vector<unsigned char> areas(triangles.size() / 3, 0);
	const float* const vertices = &soup.vertices[0].x;
	const int triangle_count = int(triangles.size() / 3);
	rcMarkWalkableTriangles(&context, config.walkableSlopeAngle, vertices, int(soup.vertices.size()), triangles.data(), triangle_count, areas.data());
	const LibraryPointer<rcHeightfield, rcFreeHeightField> solid(rcAllocHeightfield());
	if (!solid || !rcCreateHeightfield(&context, *solid, config.width, config.height, config.bmin, config.bmax, config.cs, config.ch)) return {};
	if (!rcRasterizeTriangles(&context, vertices, int(soup.vertices.size()), triangles.data(), areas.data(), triangle_count, *solid, config.walkableClimb)) return {};
	rcFilterLowHangingWalkableObstacles(&context, config.walkableClimb, *solid);
	rcFilterLedgeSpans(&context, config.walkableHeight, config.walkableClimb, *solid);
	rcFilterWalkableLowHeightSpans(&context, config.walkableHeight, *solid);
	const LibraryPointer<rcCompactHeightfield, rcFreeCompactHeightfield> compact(rcAllocCompactHeightfield());
	if (!compact || !rcBuildCompactHeightfield(&context, config.walkableHeight, config.walkableClimb, *solid, *compact)) return {};
	if (!rcErodeWalkableArea(&context, config.walkableRadius, *compact)) return {};
	if (!rcBuildDistanceField(&context, *compact) || !rcBuildRegions(&context, *compact, config.borderSize, config.minRegionArea, config.mergeRegionArea)) return {};
	const LibraryPointer<rcContourSet, rcFreeContourSet> contours(rcAllocContourSet());
	if (!contours || !rcBuildContours(&context, *compact, config.maxSimplificationError, config.maxEdgeLen, *contours) || contours->nconts == 0) return {};
	const LibraryPointer<rcPolyMesh, rcFreePolyMesh> polygons(rcAllocPolyMesh());
	if (!polygons || !rcBuildPolyMesh(&context, *contours, config.maxVertsPerPoly, *polygons) || polygons->npolys == 0) return {};
	const LibraryPointer<rcPolyMeshDetail, rcFreePolyMeshDetail> details(rcAllocPolyMeshDetail());
	if (!details || !rcBuildPolyMeshDetail(&context, *polygons, *compact, config.detailSampleDist, config.detailSampleMaxError, *details)) return {};
	if (polygons->npolys > params.maxPolys) return {};
	for (int i = 0; i < polygons->npolys; i++) polygons->flags[i] = polygons->areas[i] == RC_NULL_AREA ? 0 : walkable_flag;

	dtNavMeshCreateParams create{};
	create.verts = polygons->verts;
	create.vertCount = polygons->nverts;
	create.polys = polygons->polys;
	create.polyAreas = polygons->areas;
	create.polyFlags = polygons->flags;
	create.polyCount = polygons->npolys;
	create.nvp = polygons->nvp;
	create.detailMeshes = details->meshes;
	create.detailVerts = details->verts;
	create.detailVertsCount = details->nverts;
	create.detailTris = details->tris;
	create.detailTriCount = details->ntris;
	create.walkableHeight = agent_height;
	create.walkableRadius = agent_radius;
	create.walkableClimb = max_climb;
	create.tileX = tile.x;
	create.tileY = tile.y;
	std::copy_n(polygons->bmin, 3, create.bmin);
	std::copy_n(polygons->bmax, 3, create.bmax);
	create.cs = cell_size;
	create.ch = cell_height;
	create.buildBvTree = true;
	TileData result{.polygon_count = std::size_t(create.polyCount)};
	if (!dtCreateNavMeshData(&create, &result.data, &result.byte_size)) return {};
	return result;
}
} // namespace

void Navigation::Deleter::operator()(dtNavMesh* mesh) const
{
	dtFreeNavMesh(mesh);
}

void Navigation::Deleter::operator()(dtNavMeshQuery* query) const
{
	dtFreeNavMeshQuery(query);
}

Navigation::Navigation(const Geometry& geometry)
{
	const TriangleSoup soup = collect_triangles(geometry);
	if (soup.indices.empty()) return;
	glm::vec3 min(std::numeric_limits<float>::max());
	glm::vec3 max(std::numeric_limits<float>::lowest());
	for (const int index : soup.indices)
	{
		min = glm::min(min, soup.vertices[std::size_t(index)]);
		max = glm::max(max, soup.vertices[std::size_t(index)]);
	}
	if (!std::isfinite(max.x - min.x + max.y - min.y + max.z - min.z)) throw std::runtime_error("The level has places that aren't numbers");
	const glm::ivec2 tile_counts(int((max.x - min.x) / tile_size) + 1, int((max.z - min.z) / tile_size) + 1);
	const auto get_tile = [&](float value, float start, int count) { return std::clamp(int(std::floor((value - start) / tile_size)), 0, count - 1); };
	std::vector<std::vector<int>> tile_triangles(std::size_t(tile_counts.x) * std::size_t(tile_counts.y));
	const float border = float(int(std::ceil(agent_radius / cell_size)) + 3) * cell_size;
	for (std::size_t i = 0; i < soup.indices.size(); i += 3)
	{
		const std::array corners{soup.vertices[std::size_t(soup.indices[i])], soup.vertices[std::size_t(soup.indices[i + 1])], soup.vertices[std::size_t(soup.indices[i + 2])]};
		const glm::vec3 low = glm::min(glm::min(corners[0], corners[1]), corners[2]) - border;
		const glm::vec3 high = glm::max(glm::max(corners[0], corners[1]), corners[2]) + border;
		for (int y = get_tile(low.z, min.z, tile_counts.y); y <= get_tile(high.z, min.z, tile_counts.y); y++)
		{
			for (int x = get_tile(low.x, min.x, tile_counts.x); x <= get_tile(high.x, min.x, tile_counts.x); x++)
			{
				std::vector<int>& triangles = tile_triangles[std::size_t(y) * std::size_t(tile_counts.x) + std::size_t(x)];
				triangles.insert(triangles.end(), {soup.indices[i], soup.indices[i + 1], soup.indices[i + 2]});
			}
		}
	}

	std::vector<bool> is_needed(tile_triangles.size(), geometry.places.empty());
	for (const glm::vec3& place : geometry.places)
	{
		const glm::vec3 position = to_library(place);
		const glm::ivec2 tile(get_tile(position.x, min.x, tile_counts.x), get_tile(position.z, min.z, tile_counts.y));
		for (int y = std::max(tile.y - tiles_around_places, 0); y <= std::min(tile.y + tiles_around_places, tile_counts.y - 1); y++)
		{
			for (int x = std::max(tile.x - tiles_around_places, 0); x <= std::min(tile.x + tiles_around_places, tile_counts.x - 1); x++) is_needed[std::size_t(y) * std::size_t(tile_counts.x) + std::size_t(x)] = true;
		}
	}

	dtNavMeshParams params{};
	params.orig[0] = min.x;
	params.orig[1] = min.y;
	params.orig[2] = min.z;
	params.tileWidth = tile_size;
	params.tileHeight = tile_size;
	std::size_t tile_total = 0;
	for (std::size_t i = 0; i < tile_triangles.size(); i++) tile_total += is_needed[i] && !tile_triangles[i].empty() ? 1 : 0;
	const int tile_bits = std::bit_width(tile_total);
	if (tile_bits > index_bits - 6) throw std::runtime_error("The level is too large to find ways in it");
	params.maxTiles = 1 << tile_bits;
	params.maxPolys = 1 << (index_bits - tile_bits);

	std::vector<TileData> tiles(tile_triangles.size());
	{
		std::atomic<std::size_t> next = 0;
		std::vector<std::jthread> threads;
		for (unsigned int i = 0; i < std::max(std::thread::hardware_concurrency() / 2, 1u); i++)
		{
			threads.emplace_back([&]
			{
				for (std::size_t j = next++; j < tiles.size(); j = next++)
				{
					if (is_needed[j] && !tile_triangles[j].empty()) tiles[j] = build_tile(soup, tile_triangles[j], params, {int(j) % tile_counts.x, int(j) / tile_counts.x});
				}
			});
		}
	}
	mesh.reset(dtAllocNavMesh());
	if (!mesh || dtStatusFailed(mesh->init(&params))) throw std::runtime_error("The ways through the level can't be prepared");
	for (const TileData& tile : tiles)
	{
		if (!tile.data) continue;
		if (dtStatusFailed(mesh->addTile(tile.data, tile.byte_size, DT_TILE_FREE_DATA, 0, nullptr))) dtFree(tile.data);
		else polygon_count += tile.polygon_count;
	}
	query.reset(dtAllocNavMeshQuery());
	if (!query || dtStatusFailed(query->init(mesh.get(), max_nodes))) throw std::runtime_error("The ways through the level can't be prepared");
}

Navigation::~Navigation() = default;

std::vector<glm::vec3> Navigation::find_path(glm::vec3 start, glm::vec3 destination)
{
	constexpr std::array start_extents{1.0f, 2.0f, 1.0f};
	constexpr std::array destination_extents{2.0f, 3.0f, 2.0f};
	if (!query) return {};
	const dtQueryFilter filter;
	const glm::vec3 library_start = to_library(start);
	const glm::vec3 library_destination = to_library(destination);
	dtPolyRef start_polygon = 0;
	dtPolyRef end_polygon = 0;
	glm::vec3 nearest_start(0.0f);
	glm::vec3 nearest_end(0.0f);
	query->findNearestPoly(&library_start.x, start_extents.data(), &filter, &start_polygon, &nearest_start.x);
	query->findNearestPoly(&library_destination.x, destination_extents.data(), &filter, &end_polygon, &nearest_end.x);
	if (start_polygon == 0 || end_polygon == 0) return {};
	std::array<dtPolyRef, max_path_polygons> polygons{};
	int polygon_total = 0;
	if (dtStatusFailed(query->findPath(start_polygon, end_polygon, &nearest_start.x, &nearest_end.x, &filter, polygons.data(), &polygon_total, max_path_polygons)) || polygon_total == 0) return {};
	if (polygons[std::size_t(polygon_total - 1)] != end_polygon) query->closestPointOnPoly(polygons[std::size_t(polygon_total - 1)], &library_destination.x, &nearest_end.x, nullptr);
	std::array<glm::vec3, max_path_corners> corners{};
	int corner_count = 0;
	query->findStraightPath(&nearest_start.x, &nearest_end.x, polygons.data(), polygon_total, &corners[0].x, nullptr, nullptr, &corner_count, max_path_corners);
	std::vector<glm::vec3> path;
	for (int i = 1; i < corner_count; i++) path.push_back(from_library(&corners[std::size_t(i)].x));
	// already there
	if (path.empty()) path.push_back(from_library(&nearest_end.x));
	return path;
}

std::optional<glm::vec3> Navigation::find_ground(glm::vec3 position, float max_distance) const
{
	if (!query) return std::nullopt;
	const dtQueryFilter filter;
	const glm::vec3 library_position = to_library(position);
	const std::array extents{max_distance, 3.0f, max_distance};
	dtPolyRef polygon = 0;
	glm::vec3 nearest(0.0f);
	query->findNearestPoly(&library_position.x, extents.data(), &filter, &polygon, &nearest.x);
	if (polygon == 0) return std::nullopt;
	return from_library(&nearest.x);
}
} // namespace sim
