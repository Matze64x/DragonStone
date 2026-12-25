import vkte;
import model_common;
import scene_common;

[[vk::push_constant]]
ConstantBuffer<model.PushConstants, ScalarDataLayout> pc;

[shader("fragment")]
float4 main(model.Varyings input, bool is_front : SV_IsFrontFace) : SV_Target0
{
	// not a copy: an index into one that isn't known before would put it into slow memory on some GPUs
	let ground = vkte.get_buffer<model.Ground>(pc.materials).get_pointer() + pc.material;
	const scene.Scene environment = vkte.get_ro_buffer<scene.Scene>(pc.scene)[0];
	const vkte.ImageHandle first_mask = ground.masks[0];
	const vkte.ImageHandle second_mask = ground.masks[1];
	const float4 first_strengths = first_mask.valid() ? vkte.get_texture(first_mask).Sample(input.uv) : float4(0.0);
	const float4 second_strengths = second_mask.valid() ? vkte.get_texture(second_mask).Sample(input.uv) : float4(0.0);
	float3 color = float3(0.0);
	float2 slope = float2(0.0);
	// what isn't read everywhere needs the size of its pixels
	const float2 right = ddx(input.second_uv.xy);
	const float2 down = ddy(input.second_uv.xy);
	// from the highest layer down, until nothing of the others can be seen
	float rest = 1.0;
	for (uint i = ground.layer_count; i-- > 0 && rest > 0.004;)
	{
		const model.GroundLayer layer = ground.layers[i];
		// the lowest one is everywhere
		const float strength = i == 0 ? rest : dot(layer.mask_channel < 4 ? first_strengths : second_strengths, float4(uint4(0, 1, 2, 3) == (layer.mask_channel & 3))) * rest;
		if (strength < 0.004) continue;
		rest -= strength;
		const float2 uv = input.second_uv.xy * layer.tiling;
		color += vkte.get_texture(layer.color).SampleGrad(uv, right * layer.tiling, down * layer.tiling).rgb * strength;
		if (layer.normal.valid()) slope += (vkte.get_texture(layer.normal).SampleGrad(uv, right * layer.tiling, down * layer.tiling).ag * 2.0 - 1.0) * strength;
	}
	const vkte.ImageHandle normal_map = ground.normal;
	const float3 large_normal = normal_map.valid() ? model.read_normal(normal_map, input.uv) : float3(0.0, 0.0, 1.0);
	scene.Surface surface;
	surface.position = input.world_position;
	surface.normal = model.to_world(input, normalize(float3(large_normal.xy + slope, large_normal.z)), is_front);
	surface.color = color;
	surface.specular = float3(0.0);
	surface.glossiness = 1.0;
	surface.pixel = input.position.xy;
	return float4(environment.add_fog(environment.get_light(surface), input.world_position), 1.0);
}
