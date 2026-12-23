import vkte;
import model_common;
import scene_common;

[[vk::push_constant]]
ConstantBuffer<model.PushConstants, ScalarDataLayout> pc;

// how the bones move a vertex together
model.Transform get_skin_transform(uint vertex_index, uint first_bone)
{
	const model.Skinning skinning = vkte.get_ro_buffer<model.Skinning>(pc.skinning)[vertex_index];
	const vkte.ROBuffer<model.Transform> bones = vkte.get_ro_buffer<model.Transform>(pc.bones);
	model.Transform result;
	for (uint row = 0; row < 3; row++) result.rows[row] = float4(0.0);
	for (uint i = 0; i < 4; i++)
	{
		const uint shift = (i % 2) * 16;
		const float weight = float((skinning.weights[i / 2] >> shift) & 0xffff) / 65535.0;
		if (weight == 0.0) continue;
		const model.Transform bone = bones[first_bone + ((skinning.bones[i / 2] >> shift) & 0xffff)];
		for (uint row = 0; row < 3; row++) result.rows[row] += weight * bone.rows[row];
	}
	return result;
}

[shader("vertex")]
model.Varyings main(uint vertex_index : SV_VulkanVertexID, uint instance_index : SV_VulkanInstanceID)
{
	const model.Instance instance = vkte.get_ro_buffer<model.Instance>(pc.instances)[instance_index];
	const model.Vertex vertex = vkte.get_ro_buffer<model.Vertex>(pc.vertices)[vertex_index];
	float3 position = vertex.position;
	float3 normal = vertex.normal;
	float3 tangent = vertex.tangent.xyz;
	if (pc.skinning.valid())
	{
		const model.Transform skin = get_skin_transform(vertex_index, instance.first_bone);
		position = skin.apply(position);
		normal = skin.rotate(normal);
		tangent = skin.rotate(tangent);
	}
	model.Varyings output;
	output.world_position = instance.transform.apply(position);
	output.position = mul(vkte.get_ro_buffer<scene.Scene>(pc.scene)[0].view_projection, float4(output.world_position, 1.0));
	output.uv = vertex.uv;
	output.second_uv = vertex.second_uv;
	output.normal = instance.transform.rotate(normal);
	output.tangent = float4(instance.transform.rotate(tangent), vertex.tangent.w);
	output.color = float4((uint4(vertex.color) >> uint4(0, 8, 16, 24)) & 0xff) / 255.0;
	return output;
}
