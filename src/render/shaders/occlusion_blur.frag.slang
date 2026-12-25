import vkte;
import scene_common;

struct Constants
{
	vkte.BufferHandle scene;
	vkte.ImageHandle depth;
	vkte.ImageHandle image;
};

[[vk::push_constant]]
ConstantBuffer<Constants, ScalarDataLayout> pc;

// The average of the 16 pixels that have looked in different directions, without those of other surfaces.
[shader("fragment")]
float4 main(float4 position : SV_Position) : SV_Target0
{
	const scene.Scene environment = vkte.get_ro_buffer<scene.Scene>(pc.scene)[0];
	const int2 pixel = int2(position.xy);
	const int2 last = int2(0.5 / environment.pixel_size) - 1;
	const float center = environment.get_view_depth(pc.depth, float2(pixel) * 2.0 + 0.5);
	float sum = 0.0;
	float weights = 0.0;
	for (int y = -2; y < 2; y++)
	{
		for (int x = -2; x < 2; x++)
		{
			const int2 place = clamp(pixel + int2(x, y), int2(0), last);
			const float weight = max(1.0 - abs(environment.get_view_depth(pc.depth, float2(place) * 2.0 + 0.5) - center) / (0.03 * center + 0.05), 0.001);
			sum += vkte.get_texture(pc.image).Load(int3(place, 0)).r * weight;
			weights += weight;
		}
	}
	return float4(sum / weights);
}
