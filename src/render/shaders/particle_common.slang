module particle_common;

import vkte;

namespace particle
{
	// laid out like in particle_renderer.cpp
	public struct Particle
	{
		public float3 position;
		public float radius;
		public float4 color;
		public float angle;
	};

	public struct PushConstants
	{
		public vkte.BufferHandle scene;
		public vkte.BufferHandle particles;
		public vkte.ImageHandle texture;
		public float exposure;
		// 0: transparent, 1: additive, 2: a filter
		public uint blend;
		public uint ignores_alpha;
	};

	public struct Varyings
	{
		public float4 position : SV_Position;
		public float2 uv : TEXCOORD0;
		public float4 color : COLOR0;
		public float3 world_position : TEXCOORD1;
	};
}
