#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "core/json.hpp"
#include "input/actions.hpp"
#include "input/names.hpp"

namespace
{
	using namespace engine::input;
	using engine::core::JsonValue;

	struct Harness
	{
		Input input;
		ActionMap actions;
		ActionId confirm = actions.Define("Confirm");
		ActionId down = actions.Define("Down");

		Harness()
		{
			input.pads[0].Connect(PadFamily::Xbox);
			actions.Bind(confirm, Key::Enter);
			actions.Bind(confirm, Key::Space);
			actions.Bind(confirm, PadButton::South);
			actions.Bind(down, Key::Down);
			actions.Bind(down, PadDirection::Down);
		}

		void Update(double seconds = 0)
		{
			actions.Update(input, seconds);
			input.EndUpdate();
		}
	};

	struct TempFolder
	{
		std::filesystem::path path;
		explicit TempFolder(const std::string& name)
		    : path(std::filesystem::temp_directory_path() / ("ecs_engine_actions_" + name))
		{
			std::filesystem::remove_all(path);
			std::filesystem::create_directories(path);
		}
		~TempFolder() { std::filesystem::remove_all(path); }
	};
} // namespace

TEST_CASE("Actions have names and ids in the order they were defined", "[input][actions]")
{
	ActionMap actions;
	CHECK(actions.Define("Confirm") == 0);
	CHECK(actions.Define("Cancel") == 1);
	CHECK(actions.Define("Confirm") == 0); // again: the same one
	CHECK(actions.Count() == 2);
	CHECK(actions.Name(1) == "Cancel");
	CHECK(actions.Find("Cancel") == 1);
	CHECK_FALSE(actions.Find("Missing").has_value());
}

TEST_CASE("An action is held while any of its keys, buttons or directions is down", "[input][actions]")
{
	Harness h;
	h.input.keyboard.OnKeyDown(Key::Enter);
	h.Update();
	CHECK(h.actions.Pressed(h.confirm));
	CHECK(h.actions.Held(h.confirm));
	CHECK_FALSE(h.actions.Held(h.down));

	h.input.keyboard.OnKeyDown(Key::Space); // a second key for an action already held
	h.Update();
	CHECK_FALSE(h.actions.Pressed(h.confirm));
	CHECK(h.actions.HadPress(h.confirm)); // but it was a press
	CHECK(h.actions.Held(h.confirm));

	h.input.keyboard.OnKeyUp(Key::Enter);
	h.Update();
	CHECK(h.actions.Held(h.confirm)); // Space is still down
	CHECK_FALSE(h.actions.Released(h.confirm));

	h.input.keyboard.OnKeyUp(Key::Space);
	h.Update();
	CHECK_FALSE(h.actions.Held(h.confirm));
	CHECK(h.actions.Released(h.confirm));

	h.input.pads[0].OnButton(PadButton::South, true);
	h.Update();
	CHECK(h.actions.Pressed(h.confirm));
	h.input.pads[0].OnButton(PadButton::South, false);
	h.input.pads[0].OnAxis(PadAxis::LeftY, 1.0f); // the stick down
	h.Update();
	CHECK(h.actions.Pressed(h.down));
}

TEST_CASE("A tap between two updates still counts as a press", "[input][actions]")
{
	Harness h;
	h.input.keyboard.OnKeyDown(Key::Enter);
	h.input.keyboard.OnKeyUp(Key::Enter);
	h.Update();
	CHECK(h.actions.Pressed(h.confirm));
	CHECK(h.actions.Released(h.confirm));
	CHECK_FALSE(h.actions.Held(h.confirm));
}

TEST_CASE("The keyboard-only update ignores pads", "[input][actions]")
{
	Harness h;
	h.input.pads[0].OnButton(PadButton::South, true);
	h.actions.Update(h.input.keyboard);
	CHECK_FALSE(h.actions.Held(h.confirm));
	h.actions.Update(h.input);
	CHECK(h.actions.Held(h.confirm));
}

TEST_CASE("Bindings are added, removed and listed", "[input][actions]")
{
	ActionMap actions;
	const ActionId a = actions.Define("A");
	const ActionId b = actions.Define("B");
	CHECK(actions.Bind(a, Key::Q));
	CHECK_FALSE(actions.Bind(a, Key::Q)); // already
	CHECK(actions.Bind(b, Key::Q));       // a key can serve two actions
	CHECK(actions.Bind(a, PadButton::East));
	CHECK(actions.Bind(a, PadDirection::Left));
	CHECK(actions.Keys(a).size() == 1);
	CHECK(actions.PadButtons(a).size() == 1);
	CHECK(actions.PadDirections(a).size() == 1);

	const std::vector<ActionId> users = actions.ActionsUsing(Key::Q);
	REQUIRE(users.size() == 2);
	CHECK(users[0] == a);
	CHECK(users[1] == b);
	CHECK(actions.ActionsUsing(PadButton::East) == std::vector<ActionId>{a});

	actions.UnbindEverywhere(Key::Q);
	CHECK(actions.Keys(a).empty());
	CHECK(actions.Keys(b).empty());
	CHECK(actions.Unbind(a, PadButton::East));
	CHECK_FALSE(actions.Unbind(a, PadButton::East));
	actions.ClearBindings(a);
	CHECK(actions.PadDirections(a).empty());
}

TEST_CASE("Rebinding takes effect on the next update even with the key held", "[input][actions]")
{
	Harness h;
	h.input.keyboard.OnKeyDown(Key::Tab);
	h.Update();
	CHECK_FALSE(h.actions.Held(h.confirm));
	h.actions.Bind(h.confirm, Key::Tab);
	h.Update();
	CHECK(h.actions.Held(h.confirm));
	h.actions.Unbind(h.confirm, Key::Tab);
	h.Update();
	CHECK_FALSE(h.actions.Held(h.confirm));
}

TEST_CASE("Repeated fires on the press, after the delay, then at the interval", "[input][actions][repeat]")
{
	Harness h;
	h.actions.repeatDelay = 0.4f;
	h.actions.repeatInterval = 0.1f;
	h.input.keyboard.OnKeyDown(Key::Down);
	h.Update(0.05);
	CHECK(h.actions.Repeated(h.down)); // the press itself

	int fired = 0;
	for (int i = 0; i < 20; ++i) // one second in 0.05 s updates
	{
		h.Update(0.05);
		if (h.actions.Repeated(h.down)) ++fired;
	}
	// Presses at 0; the delay ends at 0.4; then 0.5, 0.6 ... 1.0 (+0.05 for the press update): about 6 or 7.
	CHECK(fired >= 5);
	CHECK(fired <= 8);

	h.input.keyboard.OnKeyUp(Key::Down);
	h.Update(0.05);
	CHECK_FALSE(h.actions.Repeated(h.down));
}

TEST_CASE("A long update fires one repeat, not a burst", "[input][actions][repeat]")
{
	Harness h;
	h.input.keyboard.OnKeyDown(Key::Down);
	h.Update(0.016);
	h.Update(5.0);
	CHECK(h.actions.Repeated(h.down));
	h.Update(0.0);
	CHECK_FALSE(h.actions.Repeated(h.down)); // the timer was reset, not left deeply negative
}

TEST_CASE("An interval of zero turns repeating off", "[input][actions][repeat]")
{
	Harness h;
	h.actions.repeatInterval = 0;
	h.input.keyboard.OnKeyDown(Key::Down);
	h.Update(0.016);
	CHECK(h.actions.Repeated(h.down));
	h.Update(10.0);
	CHECK_FALSE(h.actions.Repeated(h.down));
}

TEST_CASE("Names of keys and buttons round-trip", "[input][names]")
{
	CHECK(KeyName(Key::Space) == "Space");
	CHECK(KeyName(Key::Num1) == "Num1");
	CHECK(FindKey("PageUp") == Key::PageUp);
	CHECK_FALSE(FindKey("Banana").has_value());
	for (std::size_t i = 0; i < kKeyCount; ++i)
		CHECK(FindKey(KeyName(static_cast<Key>(i))) == static_cast<Key>(i));
	for (std::size_t i = 0; i < kPadButtonCount; ++i)
		CHECK(FindPadButton(PadButtonName(static_cast<PadButton>(i))) == static_cast<PadButton>(i));
	CHECK(PadButtonName(PadButton::South) == "South");
	CHECK(FindPadDirection("Left") == PadDirection::Left);
	CHECK(PadDirectionName(PadDirection::Right) == "Right");
	CHECK_FALSE(FindPadDirection("up").has_value()); // case matters
}

TEST_CASE("Bindings save to JSON by action name and load back", "[input][actions][save]")
{
	Harness h;
	const JsonValue json = h.actions.ToJson();
	REQUIRE(json.Find("actions") != nullptr);
	CHECK(json.Find("actions")->Find("Confirm")->Find("keys")->Size() == 2);

	ActionMap other;
	const ActionId confirm = other.Define("Confirm");
	other.Define("Down");
	other.Bind(confirm, Key::Q); // replaced by the load
	REQUIRE(other.FromJson(json));
	CHECK(other.Keys(confirm).size() == 2);
	CHECK(other.Keys(confirm)[0] == Key::Enter);
	CHECK(other.PadButtons(confirm).size() == 1);
	CHECK(other.PadDirections(*other.Find("Down")).size() == 1);
}

TEST_CASE("Loading keeps what the file leaves out and ignores what it cannot use", "[input][actions][save]")
{
	ActionMap actions;
	const ActionId confirm = actions.Define("Confirm");
	const ActionId cancel = actions.Define("Cancel");
	actions.Bind(confirm, Key::Enter);
	actions.Bind(confirm, PadButton::South);
	actions.Bind(cancel, Key::Escape);

	const auto parsed = engine::core::ParseJson(R"({
	  "version": 1,
	  "actions": {
	    "Confirm": { "keys": ["Space", "NoSuchKey"] },
	    "Removed": { "keys": ["A"] }
	  }
	})");
	REQUIRE(parsed.value.has_value());
	REQUIRE(actions.FromJson(*parsed.value));
	REQUIRE(actions.Keys(confirm).size() == 1);
	CHECK(actions.Keys(confirm)[0] == Key::Space);  // replaced; the unknown name skipped
	CHECK(actions.PadButtons(confirm).size() == 1); // not listed: kept
	REQUIRE(actions.Keys(cancel).size() == 1);      // not in the file: kept
	CHECK(actions.Keys(cancel)[0] == Key::Escape);
	CHECK_FALSE(actions.Find("Removed").has_value());
}

TEST_CASE("A file in the wrong shape changes nothing", "[input][actions][save]")
{
	ActionMap actions;
	const ActionId confirm = actions.Define("Confirm");
	actions.Bind(confirm, Key::Enter);

	CHECK_FALSE(actions.FromJson(JsonValue(5)));
	CHECK_FALSE(actions.FromJson(JsonValue::Object()));
	const auto bad = engine::core::ParseJson(R"({ "actions": { "Confirm": { "keys": "Enter" } } })");
	REQUIRE(bad.value.has_value());
	CHECK_FALSE(actions.FromJson(*bad.value));
	CHECK(actions.Keys(confirm).size() == 1);
	CHECK(actions.Keys(confirm)[0] == Key::Enter);
}

TEST_CASE("Bindings go to a file and come back", "[input][actions][save]")
{
	const TempFolder folder("file");
	const auto file = folder.path / "bindings.json";
	Harness h;
	h.actions.Unbind(h.confirm, Key::Space);
	REQUIRE(h.actions.Save(file));

	ActionMap other;
	const ActionId confirm = other.Define("Confirm");
	CHECK_FALSE(other.Load(folder.path / "missing.json"));
	REQUIRE(other.Load(file));
	CHECK(other.Keys(confirm).size() == 1);

	{
		std::ofstream broken(folder.path / "broken.json");
		broken << "{ not json";
	}
	CHECK_FALSE(other.Load(folder.path / "broken.json"));
	CHECK(other.Keys(confirm).size() == 1);
}

TEST_CASE("A held pad direction repeats, and the delay can change", "[input][actions][repeat]")
{
	Harness h;
	h.actions.repeatDelay = 0.2f;
	h.actions.repeatInterval = 0.1f;
	h.input.pads[0].OnAxis(PadAxis::LeftY, 1.0f);
	h.Update(0.016);
	CHECK(h.actions.Repeated(h.down));
	int fired = 0;
	for (int i = 0; i < 10; ++i) // 0.5 s
	{
		h.Update(0.05);
		if (h.actions.Repeated(h.down)) ++fired;
	}
	CHECK(fired >= 3); // the delay of 0.2, then every 0.1
	CHECK(fired <= 5);
}

TEST_CASE("Repeat starts its delay on a hold that began without a press", "[input][actions][repeat]")
{
	Harness h;
	h.actions.repeatDelay = 0.4f;
	h.actions.repeatInterval = 0.1f;
	h.input.keyboard.OnKeyDown(Key::Tab); // down before it is bound to anything
	h.Update(0.016);
	h.actions.Bind(h.down, Key::Tab);
	h.Update(0.016); // held now, but nothing was pressed
	CHECK(h.actions.Held(h.down));
	CHECK_FALSE(h.actions.Pressed(h.down));
	CHECK_FALSE(h.actions.Repeated(h.down)); // not at once
	h.Update(0.1);
	CHECK_FALSE(h.actions.Repeated(h.down)); // still inside the delay
	h.Update(0.4);
	CHECK(h.actions.Repeated(h.down));
}

TEST_CASE("Every pad button and direction has a name that finds it again", "[input][names]")
{
	for (std::size_t i = 0; i < kPadButtonCount; ++i)
		CHECK_FALSE(PadButtonName(static_cast<PadButton>(i)).empty());
	for (const PadDirection direction : {PadDirection::Up, PadDirection::Down, PadDirection::Left, PadDirection::Right})
		CHECK(FindPadDirection(PadDirectionName(direction)) == direction);
}

TEST_CASE("Pad directions can be looked up and cleared everywhere", "[input][actions]")
{
	ActionMap actions;
	const ActionId a = actions.Define("A");
	const ActionId b = actions.Define("B");
	actions.Bind(a, PadDirection::Up);
	actions.Bind(b, PadDirection::Up);
	actions.Bind(b, PadDirection::Down);
	CHECK(actions.ActionsUsing(PadDirection::Up) == std::vector<ActionId>{a, b});
	CHECK(actions.ActionsUsing(PadDirection::Left).empty());
	actions.UnbindEverywhere(PadDirection::Up);
	CHECK(actions.PadDirections(a).empty());
	CHECK(actions.PadDirections(b).size() == 1);
}

TEST_CASE("Key labels are for players and read back in any case", "[input][names]")
{
	CHECK(KeyLabel(Key::Space) == "SPACE");
	CHECK(KeyLabel(Key::Num1) == "1");
	CHECK(KeyLabel(Key::PageUp) == "PAGE UP");
	CHECK(KeyLabel(Key::Escape) == "ESC");
	CHECK(KeyLabel(Key::W) == "W");
	CHECK(KeyLabel(Key::F9) == "F9");
	CHECK(KeyLabel(static_cast<Key>(kKeyCount)).empty());
	CHECK(FindKeyByLabel("page up") == Key::PageUp);
	CHECK(FindKeyByLabel("1") == Key::Num1);
	CHECK_FALSE(FindKeyByLabel("Banana").has_value());
	for (std::size_t i = 0; i < kKeyCount; ++i)
	{
		const auto key = static_cast<Key>(i);
		CHECK_FALSE(KeyLabel(key).empty());
		CHECK(FindKeyByLabel(KeyLabel(key)) == key);
	}
}
