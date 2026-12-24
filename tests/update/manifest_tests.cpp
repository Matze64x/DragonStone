#include <catch2/catch_test_macros.hpp>

#include <string>

#include "update/manifest.hpp"

namespace
{
// a pair of keys made for these tests; its private part was thrown away
const std::string public_key = "40de68407a2f1aaeba7511bf42209b1c04e9296f6b6ae535102798a4c41b9e2982e0bca54e38f5593386dbf90544587ee55746beae8ab403fdc22431aa203c00";

std::string make_content(const std::string& product, const std::string& file)
{
	return "product=" + product + "\nversion=1.2.3\nsave_version=7\nfile=" + file + "\nsize=1000\nsha256=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\n";
}

std::string sign(const std::string& signature, const std::string& content)
{
	return "signature=" + signature + "\n" + content;
}

const std::string signature = "f31111d6e89bfd32c6c8172eaf3bba317f3594b5886151946fe18d0f8128c64c247169239d0f03508b868f44beece260fa946a1cb0f9ae30577e18aa3908e78e";
} // namespace

TEST_CASE("versions are compared by their numbers")
{
	CHECK(update::parse_version("0.10.0") > update::parse_version("0.9.12"));
	CHECK(update::parse_version("1.2.3") == update::Version{{1, 2, 3}});
	CHECK(update::to_string(*update::parse_version("1.2.3")) == "1.2.3");
	for (const char* const text : {"", "1", "1.2", "1.2.3.4", "1.2.", "1.2.x", "v1.2.3", "1.-2.3", "1.2.3 ", "1.2.99999999999"}) CHECK_FALSE(update::parse_version(text));
}

#ifdef _WIN32
TEST_CASE("a signed manifest is read")
{
	const update::Manifest manifest = update::parse_manifest(sign(signature, make_content("game", "game-1.2.3.exe")), "game", public_key);
	CHECK(manifest.version == update::Version{{1, 2, 3}});
	CHECK(manifest.save_version == 7);
	CHECK(manifest.file_name == "game-1.2.3.exe");
	CHECK(manifest.byte_size == 1000);
	CHECK(manifest.sha256.starts_with("0123456789abcdef"));
}

TEST_CASE("a manifest that was changed is rejected")
{
	std::string text = sign(signature, make_content("game", "game-1.2.3.exe"));
	text.replace(text.find("1.2.3"), 5, "1.2.4");
	CHECK_THROWS_AS(update::parse_manifest(text, "game", public_key), update::UpdateError);
	CHECK_THROWS_AS(update::parse_manifest(sign(signature, make_content("game", "game-1.2.3.exe")) + "size=5\n", "game", public_key), update::UpdateError);
}
#endif

TEST_CASE("a manifest without a valid signature is rejected")
{
	const std::string content = make_content("game", "game-1.2.3.exe");
	std::string other_key = public_key;
	other_key.back() = other_key.back() == '0' ? '1' : '0';
	CHECK_THROWS_AS(update::parse_manifest(content, "game", public_key), update::UpdateError);
	CHECK_THROWS_AS(update::parse_manifest("", "game", public_key), update::UpdateError);
	CHECK_THROWS_AS(update::parse_manifest(sign("", content), "game", public_key), update::UpdateError);
	CHECK_THROWS_AS(update::parse_manifest(sign(std::string(128, '0'), content), "game", public_key), update::UpdateError);
	CHECK_THROWS_AS(update::parse_manifest(sign(signature, content), "game", other_key), update::UpdateError);
	CHECK_THROWS_AS(update::parse_manifest(sign(signature, content), "game", ""), update::UpdateError);
}

TEST_CASE("signed manifests of other programs or with paths are rejected")
{
	CHECK_THROWS_AS(update::parse_manifest(sign("86de4e274d6d88e46ce853407c8beea321efb703cba95955d03994c5e05f67c2235bb78f4694b112e65520b23d6ec87b482c135a93eeaaced3b2d8352d13f91a", make_content("other", "game-1.2.3.exe")), "game", public_key), update::UpdateError);
	CHECK_THROWS_AS(update::parse_manifest(sign("42cc589617988060a32efdbb1a975bcb7b0d9cbe3d913646cf839abe58492729dd61c5b865d3d79965be9dda26fd1fd35bcf920738ef47c9cf794d7e2161af6a", make_content("game", "../game.exe")), "game", public_key), update::UpdateError);
}
