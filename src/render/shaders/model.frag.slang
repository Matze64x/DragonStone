import vkte;
import model_common;
import scene_common;

[[vk::push_constant]]
ConstantBuffer<model.PushConstants, ScalarDataLayout> pc;

[shader("fragment")]
float4 main(model.Varyings input, bool is_front : SV_IsFrontFace) : SV_Target0
{
	const model.Material material = vkte.get_ro_buffer<model.Material>(pc.materials)[pc.material];
	const scene.Scene environment = vkte.get_ro_buffer<scene.Scene>(pc.scene)[0];
	float4 color = float4(0.35, 0.35, 0.35, 1.0);
	model.MaterialState state;
	float2 color_uv = input.uv;
	float2 shade_uv = (material.second_coordinates & 1) != 0 ? input.second_uv.xy : input.uv;
	float2 detail_uv = (material.second_coordinates & 2) != 0 ? input.second_uv.xy : input.uv;
	state.emission = material.emission;
	state.opacity = material.opacity;
	const uint state_number = uint(input.second_uv.w + 0.5);
	if (state_number > 0)
	{
		state = vkte.get_ro_buffer<model.MaterialState>(pc.material_states)[state_number - 1];
		color_uv = state.place(0, color_uv);
		shade_uv = state.place(1, shade_uv);
		detail_uv = state.place(2, detail_uv);
	}
	if (material.color.valid()) color = vkte.get_texture(material.color).Sample(color_uv);
	// the original multiplies colors as they are in the files, where twice as much is 4.6 times as much light
	if (material.shade.valid()) color *= vkte.get_texture(material.shade).Sample(shade_uv);
	if (material.detail.valid()) color.rgb *= vkte.get_texture(material.detail).Sample(detail_uv).rgb * 4.6;
	color *= input.color;
	if (color.a < material.alpha_threshold) discard;
	const float3 normal = model.to_world(input, material.normal.valid() ? model.read_normal(material.normal, input.uv) : float3(0.0, 0.0, 1.0), is_front || material.has_soft_normals != 0);
	scene.Surface surface;
	surface.position = input.world_position;
	surface.normal = normal;
	surface.color = color.rgb;
	surface.specular = material.specular.valid() ? vkte.get_texture(material.specular).Sample(input.uv).rgb * material.specular_color : float3(0.0);
	surface.glossiness = material.glossiness;
	surface.pixel = input.position.xy;
	float3 light = environment.get_light(surface);
	light += state.emission * color.rgb;
	if (material.glow.valid()) light += vkte.get_texture(material.glow).Sample(input.uv).rgb;
	if (input.second_uv.z > 0.0)
	{
		// mostly at the edges, and a bit everywhere, slowly coming and going
		const float edge = 1.0 - saturate(dot(normal, normalize(environment.camera_position - input.world_position)));
		light += float3(1.0, 0.72, 0.3) * input.second_uv.z * (0.08 + 0.7 * edge * edge) * (0.8 + 0.2 * sin(environment.seconds * 5.0));
	}
	// what is behind it has its fog already
	const float3 seen = material.is_additive != 0 ? light * environment.get_clearness(input.world_position) : environment.add_fog(light, input.world_position);
	return float4(seen, color.a * state.opacity);
}
