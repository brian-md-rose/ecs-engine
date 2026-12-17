#include <catch2/catch_test_macros.hpp>

#include "core/assetsource.hpp"
#include "data/localization.hpp"
#include "memorysource.hpp"

namespace
{
	using namespace engine;

	struct Fixture
	{
		test::MemorySource source;
		core::ScopedAssetSource scope{source};
		data::Localization text;
		ecs::Issues issues;

		Fixture()
		{
			source.Put("t/en.json", R"({"name":"English","strings":{"a":"Start","b":"Score: {0}","c":"Only English"}})");
			source.Put("t/fr.json", R"({"name":"Français","strings":{"a":"Commencer","b":"Score : {0}"}})");
			source.Put("t/ru.json", R"({"name":"Русский","strings":{"a":"Начать","b":"Счёт: {0}","c":"Только"}})");
		}
	};
} // namespace

TEST_CASE("Localization loads languages and switches between them")
{
	Fixture f;
	REQUIRE(f.text.Load("t", f.issues));
	CHECK(f.text.Languages() == std::vector<std::string>{"en", "fr", "ru"});
	CHECK(f.text.Fallback() == "en");
	CHECK(f.text.Language() == "en");
	CHECK(f.text.Text("a") == "Start");
	REQUIRE(f.text.SetLanguage("fr"));
	CHECK(f.text.Text("a") == "Commencer");
	CHECK(f.text.DisplayName("fr") == "Français");
	REQUIRE(f.text.SetLanguage("ru"));
	CHECK(f.text.Text("a") == "Начать");
	CHECK_FALSE(f.text.SetLanguage("xx"));
	CHECK(f.text.Language() == "ru");
}

TEST_CASE("Localization falls back to the fallback language, then the key")
{
	Fixture f;
	REQUIRE(f.text.Load("t", f.issues));
	f.text.SetLanguage("fr");
	CHECK(f.text.Text("c") == "Only English");
	CHECK(f.text.Text("nope") == "nope");
	CHECK_FALSE(f.text.Has("nope"));
	CHECK(f.text.MissingKeys().contains("nope"));
	CHECK_FALSE(f.text.MissingKeys().contains("c"));
	CHECK(f.text.SetFallback("ru"));
	CHECK(f.text.Fallback() == "ru");
}

TEST_CASE("Localization warns about untranslated keys")
{
	Fixture f;
	REQUIRE(f.text.Load("t", f.issues));
	REQUIRE(f.issues.warnings.size() == 1);
	CHECK(f.issues.warnings[0].path == "fr.c");
}

TEST_CASE("Localization formats placeholders")
{
	Fixture f;
	REQUIRE(f.text.Load("t", f.issues));
	f.text.SetLanguage("fr");
	CHECK(f.text.Format("b", {"120"}) == "Score : 120");
	CHECK(data::FormatText("{1} and {0}", {"x", "y"}) == "y and x");
	CHECK(data::FormatText("{{0}} {0} {2}", {"x"}) == "{0} x {2}");
	CHECK(data::FormatText("open {", {"x"}) == "open {");
}

TEST_CASE("Localization keeps the old data when a file is bad")
{
	Fixture f;
	REQUIRE(f.text.Load("t", f.issues));
	f.source.Put("t/de.json", R"({"strings":{"a":5}})");
	ecs::Issues bad;
	CHECK_FALSE(f.text.Load("t", bad));
	CHECK(bad.errors.size() == 1);
	CHECK(f.text.Languages().size() == 3);
	f.source.Put("t/de.json", "{\"strings\":{\"a\":\"\xff\"}}");
	ecs::Issues invalid;
	CHECK_FALSE(f.text.Load("t", invalid));
	f.source.Put("t/de.json", "not json");
	ecs::Issues unparsed;
	CHECK_FALSE(f.text.Load("t", unparsed));
}

TEST_CASE("Localization keeps the current language over a reload and bumps Generation")
{
	Fixture f;
	REQUIRE(f.text.Load("t", f.issues));
	const auto g = f.text.Generation();
	f.text.SetLanguage("fr");
	CHECK(f.text.Generation() > g);
	ecs::Issues again;
	REQUIRE(f.text.Load("t", again));
	CHECK(f.text.Language() == "fr");
	f.source.Remove("t/fr.json");
	ecs::Issues third;
	REQUIRE(f.text.Load("t", third));
	CHECK(f.text.Language() == "en");
}

TEST_CASE("Localization with no files is an error")
{
	test::MemorySource source;
	core::ScopedAssetSource scope(source);
	data::Localization text;
	ecs::Issues issues;
	CHECK_FALSE(text.Load("empty", issues));
	CHECK_FALSE(issues.Ok());
}
