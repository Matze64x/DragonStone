#include "sim/collision.hpp"

#include <algorithm>
#include <atomic>
#include <limits>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>

// has to come before all others of the library
#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>
#include <glm/gtc/quaternion.hpp>

#include "sim/jolt_types.hpp"

namespace sim
{
namespace
{
// The library has global state. It exists as long as something uses it.
std::shared_ptr<void> use_library()
{
	static std::mutex mutex;
	static std::weak_ptr<void> current;
	const std::scoped_lock lock(mutex);
	if (std::shared_ptr<void> library = current.lock()) return library;
	JPH::RegisterDefaultAllocator();
	JPH::Factory::sInstance = new JPH::Factory();
	JPH::RegisterTypes();
	// the pointer itself doesn't matter
	std::shared_ptr<void> library(JPH::Factory::sInstance, [](void*)
	{
		JPH::UnregisterTypes();
		delete JPH::Factory::sInstance;
		JPH::Factory::sInstance = nullptr;
	});
	current = library;
	return library;
}

// the vertices with the scale, as the bodies can't have one
JPH::Ref<JPH::Shape> build_shape(const SolidMesh& mesh, float scale)
{
	JPH::VertexList vertices;
	vertices.reserve(mesh.vertices.size());
	for (const glm::vec3& vertex : mesh.vertices) vertices.push_back(JPH::Float3(vertex.x * scale, vertex.y * scale, vertex.z * scale));
	JPH::IndexedTriangleList triangles;
	triangles.reserve(mesh.indices.size() / 3);
	for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) triangles.push_back(JPH::IndexedTriangle(mesh.indices[i], mesh.indices[i + 1], mesh.indices[i + 2], 0, i / 3 < mesh.textures.size() ? mesh.textures[i / 3] : 0));
	JPH::MeshShapeSettings settings(std::move(vertices), std::move(triangles));
	settings.SetEmbedded();
	// the texture
	settings.mPerTriangleUserData = true;
	// triangles without an area are left out by it
	const JPH::ShapeSettings::ShapeResult result = settings.Create();
	return result.IsValid() ? result.Get() : nullptr;
}
} // namespace

struct Collision::Layers
{
	JPH::BroadPhaseLayerInterfaceTable broad_phase{layer_count, 1};
	JPH::ObjectLayerPairFilterTable pairs{layer_count};
	JPH::ObjectVsBroadPhaseLayerFilterTable broad_phase_pairs;

	Layers() : broad_phase_pairs(make_broad_phase(broad_phase), 1, make_pairs(pairs), layer_count) {}

	static const JPH::BroadPhaseLayerInterfaceTable& make_broad_phase(JPH::BroadPhaseLayerInterfaceTable& table)
	{
		table.MapObjectToBroadPhaseLayer(solid_layer, JPH::BroadPhaseLayer(0));
		table.MapObjectToBroadPhaseLayer(barrier_layer, JPH::BroadPhaseLayer(0));
		table.MapObjectToBroadPhaseLayer(water_layer, JPH::BroadPhaseLayer(0));
		table.MapObjectToBroadPhaseLayer(dragon_wall_layer, JPH::BroadPhaseLayer(0));
		table.MapObjectToBroadPhaseLayer(dragon_layer, JPH::BroadPhaseLayer(0));
		return table;
	}
	static const JPH::ObjectLayerPairFilterTable& make_pairs(JPH::ObjectLayerPairFilterTable& table)
	{
		table.EnableCollision(solid_layer, solid_layer);
		// characters move as if they were in the first one
		table.EnableCollision(solid_layer, barrier_layer);
		for (const JPH::ObjectLayer layer : {solid_layer, barrier_layer, dragon_wall_layer}) table.EnableCollision(dragon_layer, layer);
		return table;
	}
};

Collision::Collision(const Geometry& geometry) : library(use_library()), layers(std::make_unique<Layers>()), system(std::make_unique<JPH::PhysicsSystem>()), textures(geometry.textures)
{
	// each mesh is only built once for each scale
	std::map<std::pair<std::size_t, float>, std::size_t> indices;
	std::vector<std::pair<std::size_t, float>> keys;
	const auto get_scale = [](const glm::mat4& transform) { return glm::length(glm::vec3(transform[0])); };
	for (const SolidPlacement& placement : geometry.placements)
	{
		const std::pair key(placement.mesh, get_scale(placement.transform));
		if (indices.emplace(key, keys.size()).second) keys.push_back(key);
	}
	std::vector<JPH::Ref<JPH::Shape>> shapes(keys.size());
	{
		std::atomic<std::size_t> next = 0;
		std::vector<std::jthread> threads;
		for (unsigned int i = 0; i < std::max(std::thread::hardware_concurrency() / 2, 1u); i++)
		{
			threads.emplace_back([&]
			{
				for (std::size_t j = next++; j < keys.size(); j = next++) shapes[j] = build_shape(geometry.meshes.at(keys[j].first), keys[j].second);
			});
		}
	}

	const JPH::uint max_bodies = JPH::uint(geometry.placements.size()) + 1;
	system->Init(max_bodies, 0, 1024, 1024, layers->broad_phase, layers->broad_phase_pairs, layers->pairs);
	JPH::BodyInterface& bodies = system->GetBodyInterface();
	JPH::BodyIDVector added;
	lowest_height = std::numeric_limits<float>::max();
	for (const SolidPlacement& placement : geometry.placements)
	{
		const float scale = get_scale(placement.transform);
		const JPH::Ref<JPH::Shape>& shape = shapes[indices.at({placement.mesh, scale})];
		if (!shape || scale <= 0.0f) continue;
		const glm::quat rotation = glm::normalize(glm::quat_cast(glm::mat3(placement.transform) / scale));
		const JPH::BodyCreationSettings settings(shape, to_jolt(glm::vec3(placement.transform[3])), JPH::Quat(rotation.x, rotation.y, rotation.z, rotation.w), JPH::EMotionType::Static, placement.is_water ? water_layer : placement.is_dragon_wall ? dragon_wall_layer : placement.is_barrier ? barrier_layer : solid_layer);
		const JPH::Body* const body = bodies.CreateBody(settings);
		if (!body) continue;
		added.push_back(body->GetID());
		if (!placement.is_water) lowest_height = std::min(lowest_height, body->GetWorldSpaceBounds().mMin.GetZ());
		if (!placement.name.empty()) named_bodies.emplace(placement.name, body->GetID().GetIndexAndSequenceNumber());
	}
	if (!added.empty())
	{
		const JPH::BodyInterface::AddState state = bodies.AddBodiesPrepare(added.data(), int(added.size()));
		bodies.AddBodiesFinalize(added.data(), int(added.size()), state, JPH::EActivation::DontActivate);
	}
	system->OptimizeBroadPhase();
	if (lowest_height == std::numeric_limits<float>::max()) lowest_height = 0.0f;
}

Collision::~Collision()
{
	JPH::BodyInterface& bodies = system->GetBodyInterface();
	JPH::BodyIDVector all;
	system->GetBodies(all);
	for (const JPH::BodyID body : all)
	{
		// some may have been taken away
		if (bodies.IsAdded(body)) bodies.RemoveBody(body);
		bodies.DestroyBody(body);
	}
}

void Collision::set_solid(const std::string& name, bool is_solid)
{
	JPH::BodyInterface& bodies = system->GetBodyInterface();
	const auto [first, last] = named_bodies.equal_range(name);
	for (auto entry = first; entry != last; ++entry)
	{
		const JPH::BodyID body(entry->second);
		if (bodies.IsAdded(body) == is_solid) continue;
		if (is_solid) bodies.AddBody(body, JPH::EActivation::DontActivate);
		else bodies.RemoveBody(body);
	}
}

void Collision::move(const std::string& name, glm::vec3 way)
{
	JPH::BodyInterface& bodies = system->GetBodyInterface();
	const auto [first, last] = named_bodies.equal_range(name);
	for (auto entry = first; entry != last; ++entry)
	{
		const JPH::BodyID body(entry->second);
		bodies.SetPosition(body, bodies.GetPosition(body) + to_jolt(way), JPH::EActivation::DontActivate);
	}
}

bool Collision::is_standing_on(const std::string& name, glm::vec3 feet) const
{
	// also while it goes down quickly
	constexpr float above = 0.5f;
	constexpr float below = 0.6f;
	const JPH::RRayCast ray(to_jolt(feet + glm::vec3(0.0f, 0.0f, above)), to_jolt(glm::vec3(0.0f, 0.0f, -above - below)));
	JPH::RayCastResult hit;
	if (!system->GetNarrowPhaseQuery().CastRay(ray, hit, {}, JPH::SpecifiedObjectLayerFilter(solid_layer))) return false;
	const auto [first, last] = named_bodies.equal_range(name);
	return std::any_of(first, last, [&](const auto& entry) { return JPH::BodyID(entry.second) == hit.mBodyID; });
}

std::optional<float> Collision::cast_ray(glm::vec3 start, glm::vec3 direction, float max_distance) const
{
	const JPH::RRayCast ray(to_jolt(start), to_jolt(direction * max_distance));
	JPH::RayCastResult hit;
	if (!system->GetNarrowPhaseQuery().CastRay(ray, hit, {}, JPH::SpecifiedObjectLayerFilter(solid_layer))) return std::nullopt;
	return hit.mFraction * max_distance;
}

std::optional<float> Collision::find_water_height(glm::vec3 feet) const
{
	// nobody gets deeper than that, even after a long fall
	constexpr float max_depth = 12.0f;
	const JPH::RRayCast ray(to_jolt(feet + glm::vec3(0.0f, 0.0f, max_depth)), to_jolt(glm::vec3(0.0f, 0.0f, -max_depth)));
	JPH::RayCastResult hit;
	if (!system->GetNarrowPhaseQuery().CastRay(ray, hit, {}, JPH::SpecifiedObjectLayerFilter(water_layer))) return std::nullopt;
	return feet.z + max_depth * (1.0f - hit.mFraction);
}

const std::string& Collision::find_ground_texture(glm::vec3 position) const
{
	constexpr float depth = 1.0f;
	constexpr float height = 0.5f;
	static const std::string none;
	const JPH::RRayCast ray(to_jolt(position + glm::vec3(0.0f, 0.0f, height)), to_jolt(glm::vec3(0.0f, 0.0f, -height - depth)));
	JPH::RayCastResult hit;
	if (!system->GetNarrowPhaseQuery().CastRay(ray, hit, {}, JPH::SpecifiedObjectLayerFilter(solid_layer))) return none;
	const JPH::RefConst<JPH::Shape> shape = system->GetBodyInterface().GetShape(hit.mBodyID);
	if (!shape || shape->GetSubType() != JPH::EShapeSubType::Mesh) return none;
	const std::size_t texture = static_cast<const JPH::MeshShape*>(shape.GetPtr())->GetTriangleUserData(hit.mSubShapeID2);
	return texture < textures.size() ? textures[texture] : none;
}

std::optional<float> Collision::cast_sphere(glm::vec3 start, float radius, glm::vec3 direction, float max_distance) const
{
	const JPH::SphereShape sphere(radius);
	sphere.SetEmbedded();
	const JPH::RShapeCast cast(&sphere, JPH::Vec3::sReplicate(1.0f), JPH::RMat44::sTranslation(to_jolt(start)), to_jolt(direction * max_distance));
	JPH::ShapeCastSettings settings;
	settings.mBackFaceModeTriangles = JPH::EBackFaceMode::CollideWithBackFaces;
	JPH::ClosestHitCollisionCollector<JPH::CastShapeCollector> collector;
	system->GetNarrowPhaseQuery().CastShape(cast, settings, JPH::RVec3::sZero(), collector, {}, JPH::SpecifiedObjectLayerFilter(solid_layer));
	if (!collector.HadHit()) return std::nullopt;
	return collector.mHit.mFraction * max_distance;
}
} // namespace sim
