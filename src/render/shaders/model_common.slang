module model_common;

import vkte;

namespace model
{
	public struct Vertex
	{
		public float3 position;
		public float3 normal;
		// the fourth number is -1 if the bitangent points the other way, or 0 if there is no tangent
		public float4 tangent;
		public float2 uv;
		// 8 bits each, red in the lowest ones
		public uint color;
	};

	public struct Skinning
	{
		// four numbers of 16 bits each
		public uint bones[2];
		public uint weights[2];
	};

	// a matrix without its fourth row, which is always the same
	public struct Transform
	{
		public float4 rows[3];

		public float3 apply(float3 position) { return float3(dot(rows[0], float4(position, 1.0)), dot(rows[1], float4(position, 1.0)), dot(rows[2], float4(position, 1.0))); }
		public float3 rotate(float3 direction) { return float3(dot(rows[0].xyz, direction), dot(rows[1].xyz, direction), dot(rows[2].xyz, direction)); }
	};

	public struct Instance
	{
		public Transform transform;
		public uint first_bone;
	};

	public struct Material
	{
		public vkte.ImageHandle color;
		// its first two numbers are in alpha and green
		public vkte.ImageHandle normal;
		public vkte.ImageHandle specular;
		public vkte.ImageHandle glow;
		public float3 specular_color;
		public float glossiness;
		public float3 emission;
		public float opacity;
		public float alpha_threshold;
	};

	public struct Scene
	{
		public float4x4 view_projection;
		public float3 camera_position;
	};

	public struct PushConstants
	{
		public vkte.BufferHandle scene;
		public vkte.BufferHandle vertices;
		// invalid for rigid meshes
		public vkte.BufferHandle skinning;
		public vkte.BufferHandle instances;
		public vkte.BufferHandle bones;
		public vkte.BufferHandle materials;
		public uint material;
	};

	public struct Varyings
	{
		public float4 position : SV_Position;
		public float3 world_position : TEXCOORD0;
		public float2 uv : TEXCOORD1;
		public float3 normal : NORMAL0;
		public float4 tangent : TANGENT0;
		public float4 color : COLOR0;
	};
}
