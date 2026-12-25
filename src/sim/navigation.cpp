#include "sim/navigation.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <fstream>
#include <iterator>
#include <limits>
#include <new>
#include <span>
#include <stdexcept>
#include <utility>

#include <DetourNavMesh.h>
#include <DetourNavMeshBuilder.h>
#include <DetourNavMeshQuery.h>
#include <Recast.h>

#include "parallel/for_each.hpp"
#include "profile/profile.hpp"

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

// Has to change whenever the same geometry gives other tiles, except for the numbers at the top, which are a part of the key.
constexpr uint32_t cache_version = 1;
constexpr uint64_t hash_start = 14695981039346656037ull;

struct CacheHeader
{
	uint32_t version;
	uint32_t tile_count;
	uint64_t checksum;
	std::array<std::byte, 28> params;
	uint32_t unused = 0;
};

// FNV-1a, but with eight bytes at once
uint64_t hash(std::span<const std::byte> bytes, uint64_t value)
{
	constexpr uint64_t prime = 1099511628211ull;
	std::size_t i = 0;
	for (; i + sizeof(uint64_t) <= bytes.size(); i += sizeof(uint64_t))
	{
		uint64_t next = 0;
		std::memcpy(&next, bytes.data() + i, sizeof(next));
		value = (value ^ next) * prime;
		// otherwise, the upper bits would never change the lower ones
		value ^= value >> 32;
	}
	for (; i < bytes.size(); i++) value = (value ^ std::to_integer<uint64_t>(bytes[i])) * prime;
	return value;
}

// what the ways through a level depend on
uint64_t get_key(const TriangleSoup& soup, const std::vector<glm::vec3>& places)
{
	constexpr std::array numbers{float(cache_version), cell_size, cell_height, agent_radius, agent_height, max_climb, max_slope_degrees, max_edge_length, float(cells_per_tile), float(tiles_around_places)};
	uint64_t key = hash(std::as_bytes(std::span(numbers)), hash_start);
	key = hash(std::as_bytes(std::span(soup.vertices)), key);
	key = hash(std::as_bytes(std::span(soup.indices)), key);
	return hash(std::as_bytes(std::span(places)), key);
}

struct TileData
{
	unsigned char* data = nullptr;
	int byte_size = 0;
};

// Without data if one can't walk there. The triangles are those that touch the tile with its border.
TileData build_tile(const std::vector<glm::vec3>& soup, const std::vector<int>& triangles, const dtNavMeshParams& params, glm::ivec2 tile)
{
	glm::vec2 heights(std::numeric_limits<float>::max(), std::numeric_limits<float>::lowest());
	for (const int index : triangles)
	{
		const float height = soup[std::size_t(index)].y;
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
	const float* const vertices = &soup[0].x;
	const int triangle_count = int(triangles.size() / 3);
	rcMarkWalkableTriangles(&context, config.walkableSlopeAngle, vertices, int(soup.size()), triangles.data(), triangle_count, areas.data());
	const LibraryPointer<rcHeightfield, rcFreeHeightField> solid(rcAllocHeightfield());
	if (!solid || !rcCreateHeightfield(&context, *solid, config.width, config.height, config.bmin, config.bmax, config.cs, config.ch)) return {};
	if (!rcRasterizeTriangles(&context, vertices, int(soup.size()), triangles.data(), areas.data(), triangle_count, *solid, config.walkableClimb)) return {};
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
	TileData result;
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

Navigation::Navigation(std::shared_ptr<const Geometry> geometry, std::filesystem::path cache_directory)
{
	building = std::async(std::launch::async, [this, geometry = std::move(geometry), directory = std::move(cache_directory)]
	{
		const profile::Scope scope("load: navigation (background)");
		const TriangleSoup soup = collect_triangles(*geometry);
		const std::filesystem::path path = directory.empty() ? std::filesystem::path() : directory / std::format("{:016x}.ways", get_key(soup, geometry->places));
		if (!path.empty() && read_cache(path)) return;
		std::vector<std::vector<std::byte>> tiles;
		build(soup.vertices, soup.indices, geometry->places, path.empty() ? nullptr : &tiles);
		if (!path.empty()) write_cache(path, tiles);
	}).share();
}

std::size_t Navigation::get_polygon_count() const
{
	building.get();
	return polygon_count;
}

void Navigation::build(const std::vector<glm::vec3>& vertices, const std::vector<int>& indices, const std::vector<glm::vec3>& places, std::vector<std::vector<std::byte>>* copies)
{
	if (indices.empty()) return;
	glm::vec3 min(std::numeric_limits<float>::max());
	glm::vec3 max(std::numeric_limits<float>::lowest());
	for (const int index : indices)
	{
		min = glm::min(min, vertices[std::size_t(index)]);
		max = glm::max(max, vertices[std::size_t(index)]);
	}
	if (!std::isfinite(max.x - min.x + max.y - min.y + max.z - min.z)) throw std::runtime_error("The level has places that aren't numbers");
	const glm::ivec2 tile_counts(int((max.x - min.x) / tile_size) + 1, int((max.z - min.z) / tile_size) + 1);
	const auto get_tile = [&](float value, float start, int count) { return std::clamp(int(std::floor((value - start) / tile_size)), 0, count - 1); };
	std::vector<std::vector<int>> tile_triangles(std::size_t(tile_counts.x) * std::size_t(tile_counts.y));
	const float border = float(int(std::ceil(agent_radius / cell_size)) + 3) * cell_size;
	for (std::size_t i = 0; i < indices.size(); i += 3)
	{
		const std::array corners{vertices[std::size_t(indices[i])], vertices[std::size_t(indices[i + 1])], vertices[std::size_t(indices[i + 2])]};
		const glm::vec3 low = glm::min(glm::min(corners[0], corners[1]), corners[2]) - border;
		const glm::vec3 high = glm::max(glm::max(corners[0], corners[1]), corners[2]) + border;
		for (int y = get_tile(low.z, min.z, tile_counts.y); y <= get_tile(high.z, min.z, tile_counts.y); y++)
		{
			for (int x = get_tile(low.x, min.x, tile_counts.x); x <= get_tile(high.x, min.x, tile_counts.x); x++)
			{
				std::vector<int>& triangles = tile_triangles[std::size_t(y) * std::size_t(tile_counts.x) + std::size_t(x)];
				triangles.insert(triangles.end(), {indices[i], indices[i + 1], indices[i + 2]});
			}
		}
	}

	std::vector<bool> is_needed(tile_triangles.size(), places.empty());
	for (const glm::vec3& place : places)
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
	parallel::for_each(tiles.size(), [&](std::size_t i)
	{
		if (is_needed[i] && !tile_triangles[i].empty()) tiles[i] = build_tile(vertices, tile_triangles[i], params, {int(i) % tile_counts.x, int(i) / tile_counts.x});
	});
	begin_mesh(params);
	for (const TileData& tile : tiles)
	{
		if (!tile.data) continue;
		if (copies) copies->emplace_back(reinterpret_cast<const std::byte*>(tile.data), reinterpret_cast<const std::byte*>(tile.data) + tile.byte_size);
		add_tile(tile.data, tile.byte_size);
	}
	begin_query();
}

void Navigation::begin_mesh(const dtNavMeshParams& params)
{
	mesh.reset(dtAllocNavMesh());
	if (!mesh || dtStatusFailed(mesh->init(&params))) throw std::runtime_error("The ways through the level can't be prepared");
}

void Navigation::add_tile(unsigned char* data, int byte_size)
{
	const int count = reinterpret_cast<const dtMeshHeader*>(data)->polyCount;
	if (dtStatusFailed(mesh->addTile(data, byte_size, DT_TILE_FREE_DATA, 0, nullptr))) dtFree(data);
	else polygon_count += std::size_t(count);
}

void Navigation::begin_query()
{
	query.reset(dtAllocNavMeshQuery());
	if (!query || dtStatusFailed(query->init(mesh.get(), max_nodes))) throw std::runtime_error("The ways through the level can't be prepared");
}

bool Navigation::read_cache(const std::filesystem::path& path)
{
	std::ifstream file(path, std::ios::binary);
	if (!file) return false;
	const std::vector<char> data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	CacheHeader header{};
	if (data.size() < sizeof(header)) return false;
	std::memcpy(&header, data.data(), sizeof(header));
	const std::span<const std::byte> contents = std::as_bytes(std::span(data).subspan(sizeof(header)));
	// a file that was only written in part, or damaged later
	if (header.version != cache_version || header.checksum != hash(contents, hash_start)) return false;
	std::vector<std::span<const std::byte>> tiles;
	std::size_t offset = 0;
	for (uint32_t i = 0; i < header.tile_count; i++)
	{
		uint32_t byte_size = 0;
		if (contents.size() - offset < sizeof(byte_size)) return false;
		std::memcpy(&byte_size, contents.data() + offset, sizeof(byte_size));
		offset += sizeof(byte_size);
		if (byte_size < sizeof(dtMeshHeader) || contents.size() - offset < byte_size) return false;
		tiles.push_back(contents.subspan(offset, byte_size));
		offset += byte_size;
	}
	if (tiles.empty()) return true;
	dtNavMeshParams params{};
	static_assert(sizeof(params) == sizeof(header.params));
	std::memcpy(&params, header.params.data(), sizeof(params));
	begin_mesh(params);
	for (const std::span<const std::byte> tile : tiles)
	{
		unsigned char* const copy = static_cast<unsigned char*>(dtAlloc(tile.size(), DT_ALLOC_PERM));
		if (!copy) throw std::bad_alloc();
		std::memcpy(copy, tile.data(), tile.size());
		add_tile(copy, int(tile.size()));
	}
	begin_query();
	return true;
}

void Navigation::write_cache(const std::filesystem::path& path, const std::vector<std::vector<std::byte>>& tiles) const
{
	std::vector<std::byte> contents;
	const auto append = [&](std::span<const std::byte> bytes) { contents.insert(contents.end(), bytes.begin(), bytes.end()); };
	for (const std::vector<std::byte>& tile : tiles)
	{
		const uint32_t byte_size = uint32_t(tile.size());
		append(std::as_bytes(std::span(&byte_size, 1)));
		append(tile);
	}
	CacheHeader header{.version = cache_version, .tile_count = uint32_t(tiles.size()), .checksum = hash(contents, hash_start), .params = {}};
	if (mesh) std::memcpy(header.params.data(), mesh->getParams(), sizeof(header.params));
	// one can do without it
	std::error_code error;
	std::filesystem::create_directories(path.parent_path(), error);
	std::ofstream file(path, std::ios::binary);
	file.write(reinterpret_cast<const char*>(&header), sizeof(header));
	file.write(reinterpret_cast<const char*>(contents.data()), std::streamsize(contents.size()));
}

Navigation::~Navigation() = default;

std::vector<glm::vec3> Navigation::find_path(glm::vec3 start, glm::vec3 destination)
{
	constexpr std::array start_extents{1.0f, 2.0f, 1.0f};
	constexpr std::array destination_extents{2.0f, 3.0f, 2.0f};
	building.get();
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
	building.get();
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
