import vkte;
import model_common;
import scene_common;

[[vk::push_constant]]
ConstantBuffer<model.PushConstants, ScalarDataLayout> pc;

[shader("fragment")]
float4 main(model.Varyings input, bool is_front : SV_IsFrontFace) : SV_Target0
{
	const model.Ground ground = vkte.get_ro_buffer<model.Ground>(pc.materials)[pc.material];
	const scene.Scene environment = vkte.get_ro_buffer<scene.Scene>(pc.scene)[0];
	float masks[8];
	for (uint i = 0; i < 2; i++)
	{
		const float4 mask = ground.masks[i].valid() ? vkte.get_texture(ground.masks[i]).Sample(input.uv) : float4(0.0);
		for (uint j = 0; j < 4; j++) masks[i * 4 + j] = mask[j];
	}
	float3 color = float3(0.0);
	float2 slope = float2(0.0);
	for (uint i = 0; i < ground.layer_count; i++)
	{
		const model.GroundLayer layer = ground.layers[i];
		// the lowest one is everywhere
		const float strength = i == 0 ? 1.0 : masks[layer.mask_channel];
		// textures have to be read everywhere, for the size of their pixels
		const float2 uv = input.second_uv.xy * layer.tiling;
		color = lerp(color, vkte.get_texture(layer.color).Sample(uv).rgb, strength);
		slope = lerp(slope, layer.normal.valid() ? model.read_normal(layer.normal, uv).xy : float2(0.0), strength);
	}
	const float3 large_normal = ground.normal.valid() ? model.read_normal(ground.normal, input.uv) : float3(0.0, 0.0, 1.0);
	scene.Surface surface;
	surface.position = input.world_position;
	surface.normal = model.to_world(input, normalize(float3(large_normal.xy + slope, large_normal.z)), is_front);
	surface.color = color;
	surface.specular = float3(0.0);
	surface.glossiness = 1.0;
	return float4(environment.add_fog(environment.get_light(surface), input.world_position), 1.0);
}
