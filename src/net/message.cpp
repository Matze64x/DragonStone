#include "net/message.hpp"

#include <stdexcept>
#include <utility>

#include "net/connection.hpp"

namespace net
{
namespace
{
constexpr std::size_t max_text_size = 4096;
constexpr std::size_t max_reason_size = 500;

class Writer
{
public:
	std::vector<std::byte> data;

	void add(uint64_t value)
	{
		for (int i = 0; i < 8; i++) data.push_back(std::byte(value >> (8 * i) & 0xff));
	}
	void add(uint32_t value)
	{
		for (int i = 0; i < 4; i++) data.push_back(std::byte(value >> (8 * i) & 0xff));
	}
	void add(uint8_t value) { data.push_back(std::byte(value)); }
	void add(bool value) { data.push_back(std::byte(value ? 1 : 0)); }
	void add(const Bytes& bytes)
	{
		add(uint32_t(bytes.size()));
		data.insert(data.end(), bytes.begin(), bytes.end());
	}
	void add(const std::string& text)
	{
		add(uint32_t(text.size()));
		for (const char c : text) data.push_back(std::byte(c));
	}
};

class Reader
{
public:
	explicit Reader(std::span<const std::byte> data) : data(data) {}

	uint64_t read_u64() { return read(8); }
	uint32_t read_u32() { return uint32_t(read(4)); }
	uint8_t read_u8() { return uint8_t(read(1)); }
	bool read_bool()
	{
		const uint8_t value = read_u8();
		if (value > 1) throw std::runtime_error("A message has an invalid value");
		return value == 1;
	}
	std::string read_text(std::size_t max_size)
	{
		const uint32_t size = read_u32();
		if (size > max_size || size > data.size()) throw std::runtime_error("A message has a text that is too long");
		std::string text;
		for (const std::byte byte : data.first(size)) text += char(byte);
		data = data.subspan(size);
		return text;
	}
	Bytes read_bytes(std::size_t max_size)
	{
		const uint32_t size = read_u32();
		if (size > max_size || size > data.size()) throw std::runtime_error("A message has more data than it may");
		const Bytes bytes(data.begin(), data.begin() + size);
		data = data.subspan(size);
		return bytes;
	}
	std::span<const std::byte> take_rest() { return std::exchange(data, {}); }
	bool is_at_end() const { return data.empty(); }

private:
	std::span<const std::byte> data;

	uint64_t read(std::size_t size)
	{
		if (data.size() < size) throw std::runtime_error("A message ends too early");
		uint64_t value = 0;
		for (std::size_t i = 0; i < size; i++) value |= uint64_t(data[i]) << (8 * i);
		data = data.subspan(size);
		return value;
	}
};

void write(Writer& writer, const Hello& message)
{
	writer.add(message.protocol);
	writer.add(message.rules.version);
	writer.add(message.rules.files);
	writer.add(message.name);
	writer.add(message.hero);
	writer.add(message.key);
}
void write(Writer& writer, const Refusal& message) { writer.add(message.reason); }
void write(Writer& writer, const Lobby& message)
{
	for (const std::string& name : message.names) writer.add(name);
	writer.add(message.player);
	writer.add(message.token);
}
void write(Writer& writer, const Chat& message)
{
	writer.add(message.player);
	writer.add(message.text);
}
void write(Writer& writer, const World& message)
{
	writer.add(message.number);
	writer.add(message.data);
}
void write(Writer& writer, const Loaded& message)
{
	writer.add(message.world);
	writer.add(message.checksum);
}
void write(Writer& writer, const Input& message) { writer.add(message.data); }
void write(Writer& writer, const Tick& message) { writer.add(message.data); }
void write(Writer& writer, const Progress& message)
{
	writer.add(message.world);
	writer.add(message.tick_count);
	writer.add(message.checksum.has_value());
	if (message.checksum) writer.add(*message.checksum);
}
void write(Writer&, const Ping&) {}
void write(Writer& writer, const Resume& message)
{
	writer.add(message.protocol);
	writer.add(message.token);
	writer.add(message.world);
	writer.add(message.tick_count);
}
void write(Writer&, const Resumed&) {}
void write(Writer&, const Leave&) {}

uint32_t read_player(Reader& reader)
{
	const uint32_t player = reader.read_u32();
	if (player >= max_player_count) throw std::runtime_error("A message has an unknown player");
	return player;
}

void read(Reader& reader, Hello& message)
{
	message.protocol = reader.read_u32();
	// the rest may be something else then
	if (message.protocol != protocol_version)
	{
		reader.take_rest();
		return;
	}
	message.rules.version = clean_text(reader.read_text(max_text_size), max_name_size);
	message.rules.files = reader.read_u64();
	message.name = clean_text(reader.read_text(max_text_size), max_name_size);
	message.hero = reader.read_bytes(max_hero_size);
	message.key = reader.read_u64();
}
void read(Reader& reader, Refusal& message) { message.reason = clean_text(reader.read_text(max_text_size), max_reason_size); }
void read(Reader& reader, Lobby& message)
{
	for (std::string& name : message.names) name = clean_text(reader.read_text(max_text_size), max_name_size);
	message.player = read_player(reader);
	message.token = reader.read_u64();
}
void read(Reader& reader, Chat& message)
{
	message.player = read_player(reader);
	message.text = clean_text(reader.read_text(max_text_size), max_chat_size);
}
void read(Reader& reader, World& message)
{
	message.number = reader.read_u32();
	message.data = reader.read_bytes(max_message_size);
}
void read(Reader& reader, Loaded& message)
{
	message.world = reader.read_u32();
	message.checksum = reader.read_u64();
}
void read(Reader& reader, Input& message) { message.data = reader.read_bytes(max_input_size); }
void read(Reader& reader, Tick& message) { message.data = reader.read_bytes(max_player_count * (max_input_size + 64)); }
void read(Reader& reader, Progress& message)
{
	message.world = reader.read_u32();
	message.tick_count = reader.read_u64();
	if (reader.read_bool()) message.checksum = reader.read_u64();
}
void read(Reader&, Ping&) {}
void read(Reader& reader, Resume& message)
{
	message.protocol = reader.read_u32();
	message.token = reader.read_u64();
	message.world = reader.read_u32();
	message.tick_count = reader.read_u64();
}
void read(Reader&, Resumed&) {}
void read(Reader&, Leave&) {}

template<std::size_t... indices>
Message make_message(std::size_t index, std::index_sequence<indices...>)
{
	Message message;
	((index == indices ? void(message.emplace<indices>()) : void()), ...);
	return message;
}
} // namespace

std::vector<std::byte> write_message(const Message& message)
{
	Writer writer;
	writer.add(uint8_t(message.index()));
	std::visit([&](const auto& content) { write(writer, content); }, message);
	return std::move(writer.data);
}

Message read_message(std::span<const std::byte> data)
{
	Reader reader(data);
	const std::size_t index = reader.read_u8();
	if (index >= std::variant_size_v<Message>) throw std::runtime_error("This is an unknown message");
	Message message = make_message(index, std::make_index_sequence<std::variant_size_v<Message>>());
	std::visit([&](auto& content) { read(reader, content); }, message);
	if (!reader.is_at_end()) throw std::runtime_error("A message is followed by unknown data");
	return message;
}

std::string clean_text(std::string text, std::size_t max_size)
{
	std::erase_if(text, [](char c) { return uint8_t(c) < 32 || uint8_t(c) == 127; });
	if (text.size() <= max_size) return text;
	// not in the middle of a character
	std::size_t end = max_size;
	while (end > 0 && (uint8_t(text[end]) & 0xc0) == 0x80) end--;
	text.resize(end);
	return text;
}
} // namespace net
