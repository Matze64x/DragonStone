import vkte;
import model_common;

[[vk::push_constant]]
ConstantBuffer<model.PushConstants, ScalarDataLayout> pc;

// only leaves out what can be seen through
[shader("fragment")]
void main(model.Varyings input)
{
	if (pc.material == 0xffffffff) return;
	const model.Material material = vkte.get_ro_buffer<model.Material>(pc.materials)[pc.material];
	if (material.alpha_threshold > 0.0 && material.color.valid() && vkte.get_texture(material.color).Sample(input.uv).a * input.color.a < material.alpha_threshold) discard;
}
