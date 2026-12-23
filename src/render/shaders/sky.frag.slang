import vkte;
import scene_common;

struct Constants
{
	float4x4 from_clip_space;
	vkte.BufferHandle scene;
};

[[vk::push_constant]]
ConstantBuffer<Constants, ScalarDataLayout> pc;

[shader("fragment")]
float4 main(float4 position : SV_Position, float2 clip_position : TEXCOORD0) : SV_Target0
{
	const scene.Scene environment = vkte.get_ro_buffer<scene.Scene>(pc.scene)[0];
	const float4 far_position = mul(pc.from_clip_space, float4(clip_position, 1.0, 1.0));
	const float3 direction = normalize(far_position.xyz / far_position.w - environment.camera_position);
	return float4(environment.get_sky(direction), 1.0);
}
