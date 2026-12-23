import vkte;
import model_common;
import scene_common;

[[vk::push_constant]]
ConstantBuffer<model.PushConstants, ScalarDataLayout> pc;

[shader("vertex")]
model.Varyings main(uint vertex_index : SV_VulkanVertexID, uint instance_index : SV_VulkanInstanceID)
{
	model.Varyings output = model.place_vertex(pc, vertex_index, instance_index);
	const scene.Cascade cascade = vkte.get_ro_buffer<scene.Scene>(pc.scene)[0].cascades[pc.cascade];
	const float4 position = float4(output.world_position, 1.0);
	output.position = float4(dot(cascade.rows[0], position), dot(cascade.rows[1], position), dot(cascade.rows[2], position), 1.0);
	return output;
}
