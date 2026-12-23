#include "formats/spt_writer.hpp"

#include <format>
#include <initializer_list>
#include <string>

#include "formats/byte_writer.hpp"

namespace
{
void append_curve(std::vector<std::byte>& data, std::size_t id, float value)
{
	append_u32(data, id);
	append_string(data, std::format("BezierSpline {} {} 0\n{{\n\t2\n\t0 1 1 0 0.1\n\t1 1 1 0 0.1\n\n}}\n", value, value));
}

void append_value(std::vector<std::byte>& data, std::size_t id, std::initializer_list<float> numbers)
{
	append_u32(data, id);
	append_f32(data, numbers);
}

void append_level(std::vector<std::byte>& data, float length, float angle, std::size_t segment_count, float child_count)
{
	append_u32(data, 1016);
	for (const std::size_t id : {6000, 6001, 6002, 6003}) append_curve(data, id, 0.0f);
	append_curve(data, 6004, length);
	append_curve(data, 6005, 0.02f);
	append_curve(data, 6006, 1.0f);
	append_curve(data, 6007, angle);
	append_u32(data, 6008);
	append_u32(data, 5);
	append_u32(data, 6009);
	append_u32(data, segment_count);
	append_value(data, 6010, {0.5f});
	append_value(data, 6011, {1.0f});
	append_value(data, 6012, {child_count});
	append_u32(data, 1017);
}
} // namespace

std::vector<std::byte> make_spt_file()
{
	std::vector<std::byte> data;
	append_u32(data, 1000);
	append_string(data, "__IdvSpt_02_");
	append_u32(data, 1002);
	append_u32(data, 2000);
	append_string(data, "Bark.tga");
	append_u32(data, 2002);
	append_u8(data, 0);
	append_u32(data, 1014);
	append_u32(data, 3);
	append_level(data, 0.8f, -90.0f, 5, 6.0f);
	append_level(data, 0.3f, 60.0f, 4, 10.0f);
	append_level(data, 0.01f, 90.0f, 1, 0.0f);
	append_u32(data, 1007);
	append_u32(data, 4003);
	append_string(data, "Leaf.tga");
	append_value(data, 4004, {0.5f, 0.5f, 0.0f});
	append_value(data, 4005, {0.1f, 0.2f, 0.0f});
	append_u32(data, 1008);
	append_u32(data, 1001);
	// what follows isn't understood completely
	append_text(data, "?????");
	append_u32(data, 10000);
	append_u32(data, 10002);
	append_u32(data, 1);
	append_f32(data, {0.75f, 0.5f, 0.5f, 0.5f, 0.5f, 0.25f, 0.75f, 0.25f});
	append_text(data, "C:\\Trees\\Test_CompositeMap_Diffuse.dds");
	return data;
}
