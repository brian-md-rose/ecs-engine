#include "ui/dialogue.hpp"

#include <algorithm>
#include <cstddef>
#include <utility>

namespace engine::ui
{
	std::vector<DialoguePage> PaginateMarkup(const graphics::BitmapFont& font, const graphics::MarkupText& markup,
	                                         int boxWidth, int maxLines, int scale)
	{
		const std::size_t perPage = static_cast<std::size_t>(std::max(maxLines, 1));
		std::vector<DialoguePage> pages;

		// Each stretch between page breaks is paginated on its own.
		std::vector<std::size_t> cuts = markup.pageBreaks;
		cuts.push_back(markup.text.size());
		std::size_t stretchBegin = 0;
		std::size_t stretchIndex = 0;
		for (const std::size_t cut : cuts)
		{
			const std::size_t stretchEnd = std::max(cut, stretchBegin);
			const std::string_view stretch = std::string_view(markup.text).substr(stretchBegin, stretchEnd - stretchBegin);
			const std::vector<std::string_view> lines = graphics::WrapText(font, stretch, boxWidth, scale);
			for (std::size_t first = 0; first < lines.size(); first += perPage)
			{
				const std::size_t last = std::min(first + perPage, lines.size()) - 1;
				const auto begin = static_cast<std::size_t>(lines[first].data() - markup.text.data());
				const auto end = static_cast<std::size_t>(lines[last].data() - markup.text.data()) + lines[last].size();
				pages.push_back({.begin = begin, .end = end, .stretch = stretchIndex});
			}
			stretchBegin = stretchEnd;
			++stretchIndex;
		}
		if (pages.empty()) pages.push_back({});
		return pages;
	}

	Typewriter::Typewriter(std::string pageText, std::vector<graphics::TextPause> pagePauses, float speed)
	    : text(std::move(pageText)), pauses(std::move(pagePauses)), charsPerSecond(speed)
	{
		if (charsPerSecond <= 0) Skip();
	}

	void Typewriter::Update(float seconds)
	{
		float budget = std::max(seconds, 0.0f);
		while (!Finished())
		{
			if (!paused && nextPause < pauses.size() && pauses[nextPause].offset <= shown)
			{
				pauseLeft = pauses[nextPause].seconds;
				paused = true;
				++nextPause;
			}
			if (paused)
			{
				if (budget < pauseLeft)
				{
					pauseLeft -= budget;
					return;
				}
				budget -= pauseLeft;
				paused = false;
				continue;
			}

			if (shown >= text.size()) return; // only a pause was left, and it has passed
			const char next = text[shown];
			const bool free = next == ' ' || next == '\n';
			const float cost = free ? 0.0f : 1.0f / charsPerSecond;
			if (credit + budget < cost)
			{
				credit += budget;
				return;
			}
			budget -= std::max(cost - credit, 0.0f);
			credit = 0;
			// Reveal the whole character, not a byte of it.
			++shown;
			while (shown < text.size() && (static_cast<unsigned char>(text[shown]) & 0xC0U) == 0x80U) ++shown;
		}
	}

	void Typewriter::Skip() noexcept
	{
		shown = text.size();
		nextPause = pauses.size();
		paused = false;
	}

	void Dialogue::ShowPage()
	{
		const DialoguePage& current = pages[index];
		page = graphics::SliceMarkup(markup, current.begin, current.end);
		// Pauses are placed by hand. One inside the page's text goes where it was written. One in the
		// whitespace after the page's text (before a {pg}, say, or where wrapping dropped a space) plays once the
		// page is all shown, and one in the whitespace before the first page of a {pg} stretch plays first. A
		// pause written before a {pg} belongs to the page before it, even though it has the same offset.
		const bool firstOfStretch = index == 0 || pages[index - 1].stretch != current.stretch;
		const bool lastOfStretch = index + 1 >= pages.size() || pages[index + 1].stretch != current.stretch;
		const std::size_t until = lastOfStretch ? markup.text.size() : pages[index + 1].begin;
		page.pauses.clear();
		for (const graphics::TextPause& pause : markup.pauses)
		{
			if (pause.pageBreaksBefore != current.stretch) continue;
			if (pause.offset >= current.begin && pause.offset < current.end)
				page.pauses.push_back({.offset = pause.offset - current.begin, .seconds = pause.seconds});
			else if (pause.offset >= current.end && (lastOfStretch || pause.offset < until))
				page.pauses.push_back({.offset = page.text.size(), .seconds = pause.seconds});
			else if (firstOfStretch && pause.offset < current.begin)
				page.pauses.push_back({.offset = 0, .seconds = pause.seconds});
		}
		std::ranges::stable_sort(page.pauses, {}, &graphics::TextPause::offset);
		typewriter = Typewriter(page.text, page.pauses, speed);
	}

	void Dialogue::Start(const graphics::BitmapFont& font, std::string_view source, const DialogueOptions& options)
	{
		markup = graphics::ParseMarkup(source);
		pages = PaginateMarkup(font, markup, options.boxWidth, options.maxLines, options.scale);
		speed = options.charsPerSecond;
		index = 0;
		done = markup.text.empty();
		ShowPage();
	}

	void Dialogue::Update(float seconds)
	{
		if (!done) typewriter.Update(seconds);
	}

	bool Dialogue::Confirm()
	{
		if (done) return false;
		if (!typewriter.Finished())
		{
			typewriter.Skip();
			return false;
		}
		if (index + 1 < pages.size())
		{
			++index;
			ShowPage();
			return false;
		}
		done = true;
		return true;
	}

	std::string Dialogue::PageSource() const
	{
		return graphics::ToMarkupSource(page);
	}
} // namespace engine::ui
