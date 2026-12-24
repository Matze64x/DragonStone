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
	if (material.color.valid()) color = vkte.get_texture(material.color).Sample(input.uv);
	color *= input.color;
	if (color.a < material.alpha_threshold) discard;
	const float3 normal = model.to_world(input, material.normal.valid() ? model.read_normal(material.normal, input.uv) : float3(0.0, 0.0, 1.0), is_front || material.has_soft_normals != 0);
	scene.Surface surface;
	surface.position = input.world_position;
	surface.normal = normal;
	surface.color = color.rgb;
	surface.specular = material.specular.valid() ? vkte.get_texture(material.specular).Sample(input.uv).rgb * material.specular_color : float3(0.0);
	surface.glossiness = material.glossiness;
	float3 light = environment.get_light(surface);
	light += material.emission * color.rgb;
	if (material.glow.valid()) light += vkte.get_texture(material.glow).Sample(input.uv).rgb;
	if (input.second_uv.z > 0.0)
	{
		// mostly at the edges, and a bit everywhere, slowly coming and going
		const float edge = 1.0 - saturate(dot(normal, normalize(environment.camera_position - input.world_position)));
		light += float3(1.0, 0.72, 0.3) * input.second_uv.z * (0.08 + 0.7 * edge * edge) * (0.8 + 0.2 * sin(environment.seconds * 5.0));
	}
	return float4(environment.add_fog(light, input.world_position), color.a * material.opacity);
}
