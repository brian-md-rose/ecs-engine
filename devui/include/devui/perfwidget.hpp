#pragma once

#include <cstddef>
#include <vector>

#include "application/application.hpp"
#include "devui/overlay.hpp"
#include "devui/profiler.hpp"

namespace engine::ecs
{
	struct World;
	class Scheduler;
} // namespace engine::ecs

namespace engine::devui
{
	// Wraps a Game and times it, so the performance widget can show what Update and Render cost. Run the
	// wrapper instead of the game: Application::Run(timed). Update is summed over the frame's fixed updates
	// (there may be none, or several), Render is the game's Render call. Everything else the Game interface asks
	// (quit, cursor, display, screenshot, time) is passed through.
	class TimedGame final : public application::Game
	{
	public:
		explicit TimedGame(application::Game& wrapped) noexcept : game(wrapped) {}

		void Update(double dt, const input::Input& input, audio::AudioDevice* audio) override;
		void Render(graphics::Renderer& renderer, double alpha) override;
		[[nodiscard]] bool WantsToQuit() const override { return game.WantsToQuit(); }
		[[nodiscard]] bool ShowSystemCursor() const override { return game.ShowSystemCursor(); }
		[[nodiscard]] application::DisplayLink Display() override { return game.Display(); }
		[[nodiscard]] application::ScreenshotLink Screenshot() override { return game.Screenshot(); }
		[[nodiscard]] application::TimeLink Time() override { return game.Time(); }

		// Milliseconds spent in the last Render, and in the Update calls of the frame before it (summed; 0 when the
		// frame ran none). Both are kept up to date whether or not anything reads them, so a widget switched off
		// and on again shows the current frame, not a backlog.
		[[nodiscard]] double RenderMs() const noexcept { return renderMs; }
		[[nodiscard]] double UpdateMs() const noexcept { return frameUpdateMs; }

	private:
		application::Game& game;
		double pendingUpdateMs = 0.0; // the updates since the last Render
		double frameUpdateMs = 0.0;   // the updates of the last whole frame
		double renderMs = 0.0;
	};

	// The numbers the widget shows, gathered one frame at a time. Plain data, so it is tested without a window.
	struct PerfFrame
	{
		float frameMs = 0.0F;
		float updateMs = 0.0F;
		float renderMs = 0.0F;
		std::size_t entities = 0;
	};

	// The last frames' timings, with Summarize's averages for the frame and update times.
	class PerfHistory
	{
	public:
		explicit PerfHistory(std::size_t frames = 240) : history(frames), renders(frames == 0 ? 1 : frames, 0.0F) {}

		void Add(const PerfFrame& frame);
		[[nodiscard]] const ProfilerHistory& Frames() const noexcept { return history; }
		[[nodiscard]] float AverageRenderMs() const;

	private:
		ProfilerHistory history;
		std::vector<float> renders; // a ring over the same frames
		std::size_t next = 0;
		std::size_t count = 0;
	};

	// Adds an always-on window to overlay with: FPS against the update rate, the frame, update and render times,
	// the entity count of world, a frame-time graph (the last 240 frames) and the slowest systems of scheduler
	// (null for a game with none). It is an overlay window, so it stays on screen while the overlay is hidden, and
	// has a switch in the overlay's Debug menu. game, world and scheduler must outlive the overlay's use. The
	// window is named "Performance widget"; updateRate is the game's fixed update rate, to read the FPS against.
	void AddPerfWidget(Overlay& overlay, TimedGame& game, ecs::World& world, const ecs::Scheduler* scheduler,
	                   double updateRate = 60.0);
} // namespace engine::devui
