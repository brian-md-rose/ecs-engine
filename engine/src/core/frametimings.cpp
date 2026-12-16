#include "core/frametimings.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <system_error>

namespace engine::core
{
	namespace
	{
		double Clean(double seconds) noexcept
		{
			return std::isfinite(seconds) && seconds > 0.0 ? seconds : 0.0;
		}

		// value with `decimals` digits after the point.
		std::string Number(double value, int decimals)
		{
			std::array<char, 64> buffer{};
			const auto result =
			    std::to_chars(buffer.data(), buffer.data() + buffer.size(), value, std::chars_format::fixed, decimals);
			if (result.ec != std::errc()) return "0";
			return std::string(buffer.data(), result.ptr);
		}

		constexpr std::string_view kFramesFlag = "--bench-frames";
		constexpr std::string_view kCsvFlag = "--frame-csv";

		bool IsFlag(std::string_view arg, std::string_view flag) noexcept
		{
			return arg.substr(0, flag.size()) == flag && (arg.size() == flag.size() || arg[flag.size()] == '=');
		}
	} // namespace

	void FrameTimings::AddFrame(double update, double render, double frame, int updatesRun) noexcept
	{
		update = Clean(update);
		render = Clean(render);
		frame = Clean(frame);
		++frames;
		if (updatesRun > 0) updates += static_cast<std::uint64_t>(updatesRun);
		frameTotal += frame;
		updateTotal += update;
		renderTotal += render;
		updateWorst = std::max(updateWorst, update);
		renderWorst = std::max(renderWorst, render);
		frameWorst = std::max(frameWorst, frame);
	}

	FrameTimingSummary FrameTimings::Summary() const noexcept
	{
		FrameTimingSummary summary;
		summary.frames = frames;
		summary.updates = updates;
		summary.seconds = frameTotal;
		summary.updateWorstMs = updateWorst * 1000.0;
		summary.renderWorstMs = renderWorst * 1000.0;
		summary.frameWorstMs = frameWorst * 1000.0;
		if (frames > 0)
		{
			const auto count = static_cast<double>(frames);
			summary.updateAverageMs = updateTotal * 1000.0 / count;
			summary.renderAverageMs = renderTotal * 1000.0 / count;
			summary.frameAverageMs = frameTotal * 1000.0 / count;
		}
		if (frameTotal > 0.0) summary.fps = static_cast<double>(frames) / frameTotal;
		return summary;
	}

	std::string detail::FormatSummary(const FrameTimingSummary& s)
	{
		std::string line = "frames=" + std::to_string(s.frames) + " updates=" + std::to_string(s.updates) +
		                   " fps=" + Number(s.fps, 1);
		line += " update_ms=" + Number(s.updateAverageMs, 3) + "/" + Number(s.updateWorstMs, 3);
		line += " render_ms=" + Number(s.renderAverageMs, 3) + "/" + Number(s.renderWorstMs, 3);
		line += " frame_ms=" + Number(s.frameAverageMs, 3) + "/" + Number(s.frameWorstMs, 3);
		return line;
	}

	std::string detail::FrameCsvHeader()
	{
		return "frame,update_ms,render_ms,frame_ms,updates\n";
	}

	std::string detail::FrameCsvRow(std::uint64_t frame, double update, double render, double frameTime, int updatesRun)
	{
		return std::to_string(frame) + "," + Number(Clean(update) * 1000.0, 4) + "," +
		       Number(Clean(render) * 1000.0, 4) + "," + Number(Clean(frameTime) * 1000.0, 4) + "," +
		       std::to_string(std::max(updatesRun, 0)) + "\n";
	}

	int BenchArgWidth(std::string_view arg) noexcept
	{
		for (const std::string_view flag : {kFramesFlag, kCsvFlag})
		{
			if (!IsFlag(arg, flag)) continue;
			return arg.size() == flag.size() ? 2 : 1;
		}
		return 0;
	}

	BenchArgs ParseBenchArgs(int argc, const char* const* argv)
	{
		BenchArgs args;
		for (int i = 1; i < argc; ++i)
		{
			const std::string_view arg = argv[i] != nullptr ? argv[i] : "";
			const int width = BenchArgWidth(arg);
			if (width == 0) continue;
			const bool isFrames = IsFlag(arg, kFramesFlag);
			const std::string_view flag = isFrames ? kFramesFlag : kCsvFlag;
			std::string_view value;
			if (width == 1)
			{
				value = arg.substr(arg.find('=') + 1);
			}
			else if (i + 1 < argc && argv[i + 1] != nullptr)
			{
				value = argv[++i];
			}
			else
			{
				args.error = std::string(arg) + " needs a value";
				continue;
			}
			if (isFrames)
			{
				int frames = 0;
				const auto [end, code] = std::from_chars(value.data(), value.data() + value.size(), frames);
				if (code != std::errc() || end != value.data() + value.size() || frames <= 0)
				{
					args.error = std::string(flag) + " needs a whole number of frames above 0, not '" +
					             std::string(value) + "'";
					continue;
				}
				args.frames = frames;
			}
			else
			{
				if (value.empty())
				{
					args.error = std::string(flag) + " needs a file name";
					continue;
				}
				args.csvPath = std::filesystem::path(std::string(value));
			}
		}
		return args;
	}
} // namespace engine::core
