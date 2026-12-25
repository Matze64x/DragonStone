import vkte;
import model_common;
import scene_common;

[[vk::push_constant]]
ConstantBuffer<model.PushConstants, ScalarDataLayout> pc;

[shader("vertex")]
model.Varyings main(uint vertex_index : SV_VulkanVertexID, uint instance_index : SV_VulkanInstanceID)
{
	model.Varyings output = model.place_vertex(pc, vertex_index, instance_index);
	// the same for all who use this shader, as the depth is drawn first
	precise float4 position = mul(vkte.get_ro_buffer<scene.Scene>(pc.scene)[0].view_projection, float4(output.world_position, 1.0));
	output.position = position;
	return output;
}
