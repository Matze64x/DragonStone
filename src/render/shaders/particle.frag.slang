import vkte;
import particle_common;
import scene_common;

[[vk::push_constant]]
ConstantBuffer<particle.PushConstants, ScalarDataLayout> pc;

[shader("fragment")]
float4 main(particle.Varyings input) : SV_Target0
{
	const scene.Scene environment = vkte.get_ro_buffer<scene.Scene>(pc.scene)[0];
	const float4 texel = vkte.get_texture(pc.texture).Sample(input.uv);
	// the colors were chosen for how they look on the screen, so they are as bright by day as by night
	const float brightness = (pc.is_additive != 0 ? 2.8 : 0.9) / max(pc.exposure, 0.01);
	// Many flames lie over each other. The original adds them up as they are on the screen, where dark ones count for more than their real light.
	float3 color = texel.rgb * pow(input.color.rgb, pc.is_additive != 0 ? 1.4 : 2.2) * brightness;
	if (pc.is_additive != 0) color *= exp(-environment.fog_density * length(input.world_position - environment.camera_position));
	else color = environment.add_fog(color, input.world_position);
	return float4(color, pc.ignores_alpha != 0 ? 1.0 : texel.a * input.color.a);
}
