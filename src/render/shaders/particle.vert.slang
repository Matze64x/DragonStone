import vkte;
import particle_common;
import scene_common;

[[vk::push_constant]]
ConstantBuffer<particle.PushConstants, ScalarDataLayout> pc;

[shader("vertex")]
particle.Varyings main(uint vertex_index : SV_VulkanVertexID, uint instance_index : SV_VulkanInstanceID)
{
	static const float2 corners[6] = {float2(-1.0, -1.0), float2(1.0, -1.0), float2(1.0, 1.0), float2(-1.0, -1.0), float2(1.0, 1.0), float2(-1.0, 1.0)};
	const particle.Particle source = vkte.get_ro_buffer<particle.Particle>(pc.particles)[instance_index];
	const float4x4 view_projection = vkte.get_ro_buffer<scene.Scene>(pc.scene)[0].view_projection;
	// the directions of the picture
	const float3 right = normalize(view_projection[0].xyz);
	const float3 up = normalize(view_projection[1].xyz);
	const float2 corner = corners[vertex_index];
	const float2 turned = float2(corner.x * cos(source.angle) - corner.y * sin(source.angle), corner.x * sin(source.angle) + corner.y * cos(source.angle)) * source.radius;
	particle.Varyings output;
	output.world_position = source.position + right * turned.x + up * turned.y;
	output.position = mul(view_projection, float4(output.world_position, 1.0));
	output.uv = float2(corner.x, -corner.y) * 0.5 + 0.5;
	output.color = source.color;
	return output;
}
