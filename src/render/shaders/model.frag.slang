import vkte;
import model_common;

[[vk::push_constant]]
ConstantBuffer<model.PushConstants, ScalarDataLayout> pc;

// Only for looking at models: a sun, and light from the sky and the ground.
static const float3 sun_direction = normalize(float3(-0.4, -0.7, 0.8));
static const float3 sun_color = float3(2.2, 2.1, 1.9);
static const float3 sky_color = float3(0.42, 0.47, 0.55);
static const float3 ground_color = float3(0.20, 0.17, 0.14);

float3 get_normal(model.Varyings input, model.Material material, bool is_front)
{
	float3 normal = input.normal;
	if (dot(normal, normal) < 1e-8) return float3(0.0, 0.0, 1.0);
	normal = normalize(normal);
	if (material.normal.valid() && input.tangent.w != 0.0 && dot(input.tangent.xyz, input.tangent.xyz) > 1e-8)
	{
		const float4 texel = vkte.get_texture(material.normal).Sample(input.uv);
		const float2 slope = texel.ag * 2.0 - 1.0;
		const float3 tangent = normalize(input.tangent.xyz - normal * dot(input.tangent.xyz, normal));
		const float3 bitangent = cross(normal, tangent) * (input.tangent.w < 0.0 ? -1.0 : 1.0);
		normal = normalize(tangent * slope.x + bitangent * slope.y + normal * sqrt(saturate(1.0 - dot(slope, slope))));
	}
	return is_front ? normal : -normal;
}

// the window's image has the values as the display wants them
float3 to_srgb(float3 color)
{
	const float3 clamped = saturate(color);
	return select(clamped <= 0.0031308, clamped * 12.92, 1.055 * pow(clamped, 1.0 / 2.4) - 0.055);
}

[shader("fragment")]
float4 main(model.Varyings input, bool is_front : SV_IsFrontFace) : SV_Target0
{
	const model.Material material = vkte.get_ro_buffer<model.Material>(pc.materials)[pc.material];
	float4 color = float4(0.6, 0.6, 0.6, 1.0);
	if (material.color.valid()) color = vkte.get_texture(material.color).Sample(input.uv);
	color *= input.color;
	if (color.a < material.alpha_threshold) discard;
	const float3 normal = get_normal(input, material, is_front);
	const float3 to_camera = normalize(vkte.get_ro_buffer<model.Scene>(pc.scene)[0].camera_position - input.world_position);
	const float diffuse = saturate(dot(normal, sun_direction));
	float3 light = color.rgb * (sun_color * diffuse + lerp(ground_color, sky_color, 0.5 + 0.5 * normal.z));
	if (material.specular.valid())
	{
		const float3 strength = vkte.get_texture(material.specular).Sample(input.uv).rgb * material.specular_color;
		const float highlight = pow(saturate(dot(normal, normalize(sun_direction + to_camera))), max(material.glossiness, 1.0));
		light += strength * sun_color * highlight * diffuse;
	}
	light += material.emission * color.rgb;
	if (material.glow.valid()) light += vkte.get_texture(material.glow).Sample(input.uv).rgb;
	return float4(to_srgb(light), color.a * material.opacity);
}
