#include "devui/perfwidget.hpp"

#include <imgui.h>

#include <algorithm>
#include <cstddef>
#include <memory>

#include "core/clock.hpp"
#include "ecs/scheduler.hpp"
#include "ecs/world.hpp"

namespace engine::devui
{
	namespace
	{
		constexpr double kMillisecondsPerSecond = 1000.0;
		constexpr std::size_t kSlowestSystems = 5;

		double ElapsedMs(const core::SystemClock& clock, double start)
		{
			return (clock.Now() - start) * kMillisecondsPerSecond;
		}
	} // namespace

	void TimedGame::Update(double dt, const input::Input& input, audio::AudioDevice* audio)
	{
		const core::SystemClock clock;
		const double start = clock.Now();
		game.Update(dt, input, audio);
		pendingUpdateMs += ElapsedMs(clock, start);
	}

	void TimedGame::Render(graphics::Renderer& renderer, double alpha)
	{
		const core::SystemClock clock;
		const double start = clock.Now();
		game.Render(renderer, alpha);
		renderMs = ElapsedMs(clock, start);
		frameUpdateMs = pendingUpdateMs; // a frame ends at its Render
		pendingUpdateMs = 0.0;
	}

	void PerfHistory::Add(const PerfFrame& frame)
	{
		history.Add({.frameMs = frame.frameMs, .updateMs = frame.updateMs, .entities = frame.entities});
		const std::size_t capacity = renders.size();
		renders[next] = frame.renderMs;
		next = (next + 1) % capacity;
		count = std::min(count + 1, capacity);
	}

	float PerfHistory::AverageRenderMs() const
	{
		if (count == 0) return 0.0F;
		double total = 0.0;
		for (std::size_t i = 0; i < count; ++i)
			total += static_cast<double>(renders[i]);
		return static_cast<float>(total / static_cast<double>(count));
	}

	void AddPerfWidget(Overlay& overlay, TimedGame& game, ecs::World& world, const ecs::Scheduler* scheduler,
	                   double updateRate)
	{
		auto history = std::make_shared<PerfHistory>();
		overlay.AddOverlayWindow("Performance widget",
		                         [history, &game, &world, scheduler, updateRate]
		{
			const ImGuiIO& io = ImGui::GetIO();
			const std::size_t entities = world.registry.EntityCount();
			history->Add({.frameMs = io.DeltaTime * 1000.0F,
			              .updateMs = static_cast<float>(game.UpdateMs()),
			              .renderMs = static_cast<float>(game.RenderMs()),
			              .entities = entities});
			const std::vector<ProfilerSample> samples = history->Frames().Ordered();
			const ProfilerSummary summary = Summarize(samples);

			ImGui::Text("%.0f fps (update rate %.0f)", static_cast<double>(summary.fps), updateRate);
			ImGui::Text("frame %.2f ms (worst %.2f)", static_cast<double>(summary.averageFrameMs),
			            static_cast<double>(summary.maxFrameMs));
			ImGui::Text("update %.2f ms  render %.2f ms", static_cast<double>(summary.averageUpdateMs),
			            static_cast<double>(history->AverageRenderMs()));
			ImGui::Text("%zu entities", entities);

			std::vector<float> frame;
			frame.reserve(samples.size());
			for (const ProfilerSample& sample : samples)
				frame.push_back(sample.frameMs);
			const float scale = std::max(summary.maxFrameMs, 1000.0F / static_cast<float>(updateRate) * 2.0F);
			ImGui::PlotLines("##frame", frame.data(), static_cast<int>(frame.size()), 0, "frame ms", 0.0F, scale,
			                 ImVec2(240.0F, 48.0F));

			if (scheduler != nullptr)
			{
				const std::vector<ecs::Scheduler::SystemTiming> slowest = SlowestFirst(scheduler->Timings());
				ImGui::Separator();
				ImGui::TextDisabled("slowest systems");
				const std::size_t shown = std::min(slowest.size(), kSlowestSystems);
				for (std::size_t i = 0; i < shown; ++i)
					ImGui::Text("%.3f ms  %.*s", slowest[i].averageMs, static_cast<int>(slowest[i].name.size()),
					            slowest[i].name.data());
			}
		});
	}
} // namespace engine::devui
