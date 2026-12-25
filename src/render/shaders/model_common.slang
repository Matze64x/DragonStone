module model_common;

import vkte;
import scene_common;

namespace model
{
	public struct Vertex
	{
		public float3 position;
		public float3 normal;
		// the fourth number is -1 if the bitangent points the other way, or 0 if there is no tangent
		public float4 tangent;
		public float2 uv;
		public float2 second_uv;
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
		public float highlight;
		// among those of the frame, plus 1; 0 if the material doesn't change
		public uint material_state;
	};

	// what changes over time replaces what the material has
	public struct MaterialState
	{
		public float3 emission;
		public float opacity;
		// two rows for each picture: color, shade and detail
		public float3 pictures[6];

		public float2 place(uint picture, float2 uv) { return float2(dot(pictures[picture * 2], float3(uv, 1.0)), dot(pictures[picture * 2 + 1], float3(uv, 1.0))); }
	};

	public struct Material
	{
		public vkte.ImageHandle color;
		// its first two numbers are in alpha and green
		public vkte.ImageHandle normal;
		public vkte.ImageHandle specular;
		public vkte.ImageHandle glow;
		// multiplied with the color; twice for the second one
		public vkte.ImageHandle shade;
		public vkte.ImageHandle detail;
		public float3 specular_color;
		public float glossiness;
		public float3 emission;
		public float opacity;
		public float alpha_threshold;
		// they are the same for both sides
		public uint has_soft_normals;
		// which of them use the second coordinates; 1: shade, 2: detail
		public uint second_coordinates;
		// whether it only adds light to what is behind it
		public uint is_additive;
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
		// in the buffer of materials, or in that of grounds
		public uint material;
		// which part of the shadows is drawn, only for those
		public uint cascade;
		public vkte.BufferHandle material_states;
	};

	public struct Varyings
	{
		public float4 position : SV_Position;
		public float3 world_position : TEXCOORD0;
		public float2 uv : TEXCOORD1;
		public float3 normal : NORMAL0;
		public float4 tangent : TANGENT0;
		public float4 color : COLOR0;
		// The third number is how much the edges glow, the fourth one is Instance::material_state. As values of their own, those that don't use them would lack an input.
		public float4 second_uv : TEXCOORD2;
	};

	public struct GroundLayer
	{
		public vkte.ImageHandle color;
		public vkte.ImageHandle normal;
		public float tiling;
		// one of the four channels of both masks one after the other
		public uint mask_channel;
	};

	public struct Ground
	{
		public vkte.ImageHandle masks[2];
		public vkte.ImageHandle normal;
		public uint layer_count;
		public GroundLayer layers[9];
	};

	// a direction from a texture with its first two numbers in alpha and green, relative to the surface
	public float3 read_normal(vkte.ImageHandle texture, float2 uv)
	{
		const float2 slope = vkte.get_texture(texture).Sample(uv).ag * 2.0 - 1.0;
		return float3(slope, sqrt(saturate(1.0 - dot(slope, slope))));
	}

	// the normal in the world of one that is relative to the surface
	public float3 to_world(Varyings input, float3 local_normal, bool is_front)
	{
		if (dot(input.normal, input.normal) < 1e-8) return float3(0.0, 0.0, 1.0);
		float3 normal = normalize(input.normal);
		if (input.tangent.w != 0.0 && dot(input.tangent.xyz, input.tangent.xyz) > 1e-8)
		{
			const float3 tangent = normalize(input.tangent.xyz - normal * dot(input.tangent.xyz, normal));
			const float3 bitangent = cross(normal, tangent) * (input.tangent.w < 0.0 ? -1.0 : 1.0);
			normal = normalize(tangent * local_normal.x + bitangent * local_normal.y + normal * local_normal.z);
		}
		return is_front ? normal : -normal;
	}

	// how the bones move a vertex together
	Transform get_skin_transform(PushConstants pc, uint vertex_index, uint first_bone)
	{
		const Skinning skinning = vkte.get_ro_buffer<Skinning>(pc.skinning)[vertex_index];
		const vkte.ROBuffer<Transform> bones = vkte.get_ro_buffer<Transform>(pc.bones);
		Transform result;
		for (uint row = 0; row < 3; row++) result.rows[row] = float4(0.0);
		for (uint i = 0; i < 4; i++)
		{
			const uint shift = (i % 2) * 16;
			const float weight = float((skinning.weights[i / 2] >> shift) & 0xffff) / 65535.0;
			if (weight == 0.0) continue;
			const Transform bone = bones[first_bone + ((skinning.bones[i / 2] >> shift) & 0xffff)];
			for (uint row = 0; row < 3; row++) result.rows[row] += weight * bone.rows[row];
		}
		return result;
	}

	// everything but the position on the screen
	public Varyings place_vertex(PushConstants pc, uint vertex_index, uint instance_index)
	{
		const Instance instance = vkte.get_ro_buffer<Instance>(pc.instances)[instance_index];
		const Vertex vertex = vkte.get_ro_buffer<Vertex>(pc.vertices)[vertex_index];
		float3 position = vertex.position;
		float3 normal = vertex.normal;
		float3 tangent = vertex.tangent.xyz;
		if (pc.skinning.valid())
		{
			const Transform skin = get_skin_transform(pc, vertex_index, instance.first_bone);
			position = skin.apply(position);
			normal = skin.rotate(normal);
			tangent = skin.rotate(tangent);
		}
		Varyings output;
		output.position = float4(0.0);
		output.world_position = instance.transform.apply(position);
		output.uv = vertex.uv;
		output.second_uv = float4(vertex.second_uv, instance.highlight, float(instance.material_state));
		output.normal = instance.transform.rotate(normal);
		output.tangent = float4(instance.transform.rotate(tangent), vertex.tangent.w);
		output.color = float4((uint4(vertex.color) >> uint4(0, 8, 16, 24)) & 0xff) / 255.0;
		return output;
	}
}
