import vkte;
import model_common;
import scene_common;

[[vk::push_constant]]
ConstantBuffer<model.PushConstants, ScalarDataLayout> pc;

// thin lines that wander over it, from 0 to 1
float get_veins(float3 position, float seconds)
{
	float sum = 0.0;
	float weight = 0.6;
	float3 place = position * 0.12;
	for (uint i = 0; i < 3; i++)
	{
		place += sin(place.yzx * 1.7 + seconds * float3(0.21, 0.17, 0.13)) * 0.8;
		const float wave = 1.0 - abs(sin(place.x + sin(place.y) + place.z));
		sum += wave * wave * wave * weight;
		weight *= 0.5;
		place = place.zxy * 2.1;
	}
	return saturate(sum);
}

[shader("fragment")]
float4 main(model.Varyings input) : SV_Target0
{
	const model.Material material = vkte.get_ro_buffer<model.Material>(pc.materials)[pc.material];
	const scene.Scene environment = vkte.get_ro_buffer<scene.Scene>(pc.scene)[0];
	const float3 path = environment.camera_position - input.world_position;
	const float distance = length(path);
	const float3 normal = dot(input.normal, input.normal) < 1e-8 ? float3(0.0, 0.0, 1.0) : normalize(input.normal);
	const float edge = 1.0 - abs(dot(normal, path / max(distance, 0.001)));
	// smaller than a pixel, they would only flicker
	const float veins = get_veins(input.world_position, environment.seconds) / (1.0 + distance * 0.004);
	// whoever comes close should notice it
	const float warning = 1.0 / (1.0 + distance * distance * 0.0006);
	const float strength = 0.018 + 0.11 * edge * edge * edge + veins * (0.03 + 0.25 * warning);
	return float4(material.emission * strength * (0.9 + 0.1 * sin(environment.seconds * 1.3)), 1.0);
}
