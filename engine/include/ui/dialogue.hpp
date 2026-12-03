#pragma once
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "graphics/font.hpp"
#include "graphics/textmarkup.hpp"

namespace engine::ui
{
	// Dialogue: text split into box-sized pages and revealed a character at a time. Pure state, no ECS and
	// no input, so a game drives it from its own systems and draws it with a graphics::Text:
	//
	//     ui::Dialogue dialogue;
	//     dialogue.Start(font, "Hello, {c:FF8000}traveller{/c}.{p:0.5} Mind the {{ledge}}.", {.boxWidth = 300});
	//     // every update:
	//     dialogue.Update(dt);
	//     if (confirmPressed) dialogue.Confirm();     // finishes the reveal, then turns the page
	//     text.value = dialogue.PageSource();
	//     text.markup = true;
	//     text.visibleBytes = static_cast<int>(dialogue.VisibleBytes());
	//     text.wrapWidth = boxWidth;
	//
	// See graphics/textmarkup.hpp for the tags.
	struct DialogueOptions
	{
		int boxWidth = 0;            // pixels the text may take (0: no wrapping)
		int maxLines = 3;            // lines per page
		int scale = 1;               // the Text::scale it will be drawn at
		float charsPerSecond = 30.0f; // reveal speed; 0 or less shows each page at once
	};

	// A range of the markup's plain text that fills one box.
	struct DialoguePage
	{
		std::size_t begin = 0;
		std::size_t end = 0;
		std::size_t stretch = 0; // how many {pg} came before this page's text
	};

	// Splits markup.text into pages of at most maxLines wrapped lines (WrapText), also breaking at each {pg}.
	// Never empty: empty text is one empty page.
	[[nodiscard]] std::vector<DialoguePage> PaginateMarkup(const graphics::BitmapFont& font,
	                                                       const graphics::MarkupText& markup, int boxWidth,
	                                                       int maxLines, int scale = 1);

	// Reveals one page: characters appear at a steady rate, a space or newline is free, and a {p:} pause holds
	// the reveal. Plain text offsets, relative to the page.
	class Typewriter
	{
		std::string text;
		std::vector<graphics::TextPause> pauses;
		float charsPerSecond = 30.0f;
		std::size_t shown = 0;
		std::size_t nextPause = 0;
		float pauseLeft = 0;
		bool paused = false;
		float credit = 0; // time banked toward the next character

	public:
		Typewriter() = default;

		Typewriter(std::string pageText, std::vector<graphics::TextPause> pagePauses, float speed);

		void Update(float seconds);

		// Shows everything now, pauses included.
		void Skip() noexcept;

		[[nodiscard]] std::size_t VisibleBytes() const noexcept { return shown; }
		[[nodiscard]] bool Finished() const noexcept
		{
			return shown >= text.size() && nextPause >= pauses.size() && !paused;
		}
	};

	class Dialogue
	{
		graphics::MarkupText markup;
		std::vector<DialoguePage> pages;
		graphics::MarkupText page; // the current page, rebased to its own start
		std::size_t index = 0;
		float speed = 30.0f;
		bool done = true;
		Typewriter typewriter;

		void ShowPage();

	public:
		// Parses source and shows its first page from the start. Empty text finishes at once.
		void Start(const graphics::BitmapFont& font, std::string_view source, const DialogueOptions& options);

		// Advances the reveal by seconds.
		void Update(float seconds);

		// The confirm button: shows the rest of the page if it is still being revealed, else turns to the next
		// page, else finishes the dialogue. Returns true when it finished the dialogue.
		bool Confirm();

		// The current page as markup source to give a Text (colours kept, pauses and breaks removed).
		[[nodiscard]] std::string PageSource() const;

		// The plain text of the current page and how much of it shows (a Text::visibleBytes).
		[[nodiscard]] const std::string& PageText() const noexcept { return page.text; }
		[[nodiscard]] std::size_t VisibleBytes() const noexcept { return typewriter.VisibleBytes(); }

		// The whole page is showing, so a "more" arrow or choice menu can appear.
		[[nodiscard]] bool PageRevealed() const noexcept { return !done && typewriter.Finished(); }
		[[nodiscard]] bool OnLastPage() const noexcept { return pages.empty() || index + 1 >= pages.size(); }
		[[nodiscard]] bool Finished() const noexcept { return done; }
		[[nodiscard]] std::size_t PageNumber() const noexcept { return index; }
		[[nodiscard]] std::size_t PageCount() const noexcept { return pages.size(); }
	};
} // namespace engine::ui
