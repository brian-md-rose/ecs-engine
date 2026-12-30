- **`Application::SetBenchFrames` and `SetFrameCsv`** are deprecated and will be removed after the next release. Nothing in the engine calls them;
  `Application::SetBenchArgs(core::ParseBenchArgs(argc, argv))` sets the same two things from `--bench-frames` and `--frame-csv`. Unlike
  `SetBenchFrames(0)`, it cannot switch an earlier setting off: a zero frame count or an empty path is ignored.
