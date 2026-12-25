import vkte;
import model_common;
import scene_common;

[[vk::push_constant]]
ConstantBuffer<model.PushConstants, ScalarDataLayout> pc;

[shader("vertex")]
model.Varyings main(uint vertex_index : SV_VulkanVertexID, uint instance_index : SV_VulkanInstanceID)
{
	model.Varyings output = model.place_vertex(pc, vertex_index, instance_index);
	const float3 place = vkte.get_ro_buffer<scene.Scene>(pc.scene)[0].place_in_shadow(output.world_position, float4(uint4(0, 1, 2, 3) == pc.cascade));
	output.position = float4(place, 1.0);
	return output;
}
