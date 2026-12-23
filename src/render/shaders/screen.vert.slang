// a triangle that covers the whole picture, as far away as possible
[shader("vertex")]
float4 main(uint vertex_index : SV_VulkanVertexID, out float2 clip_position : TEXCOORD0) : SV_Position
{
	clip_position = float2((vertex_index << 1) & 2, vertex_index & 2) * 2.0 - 1.0;
	return float4(clip_position, 1.0, 1.0);
}
