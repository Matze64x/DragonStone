import vkte;
import model_common;
import scene_common;

[[vk::push_constant]]
ConstantBuffer<model.PushConstants, ScalarDataLayout> pc;

// Takes light away from what is behind: what comes out is the part of each color that is lost.
[shader("fragment")]
float4 main(model.Varyings input) : SV_Target0
{
	const model.Material material = vkte.get_ro_buffer<model.Material>(pc.materials)[pc.material];
	const scene.Scene environment = vkte.get_ro_buffer<scene.Scene>(pc.scene)[0];
	float2 uv = input.uv;
	float2 shade_uv = (material.second_coordinates & 1) != 0 ? input.second_uv.xy : input.uv;
	float2 detail_uv = (material.second_coordinates & 2) != 0 ? input.second_uv.xy : input.uv;
	float3 emission = material.emission;
	const uint state_number = uint(input.second_uv.w + 0.5);
	if (state_number > 0)
	{
		const model.MaterialState state = vkte.get_ro_buffer<model.MaterialState>(pc.material_states)[state_number - 1];
		uv = state.place(0, uv);
		shade_uv = state.place(1, shade_uv);
		detail_uv = state.place(2, detail_uv);
		emission = state.emission;
	}
	// like a color of a texture
	float3 color = pow(max(emission, 0.0), 2.2);
	if (material.color.valid()) color *= vkte.get_texture(material.color).Sample(uv).rgb;
	if (material.shade.valid()) color *= vkte.get_texture(material.shade).Sample(shade_uv).rgb;
	if (material.detail.valid()) color *= vkte.get_texture(material.detail).Sample(detail_uv).rgb * 4.6;
	return float4(scene.get_lost_part(color * input.color.rgb) * environment.get_clearness(input.world_position), 1.0);
}
