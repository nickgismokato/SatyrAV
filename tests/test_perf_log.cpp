// (2.2.0) The performance log's core: per-second rows, spikes, events and
// the files. Time is passed in, so nothing here waits.

#include <doctest/doctest.h>
#include "helpers.hpp"
#include "core/PerfLog.hpp"
#include <fstream>
#include <sstream>

using namespace SatyrAV;
using SatyrTest::TempDir;

namespace{

std::string Slurp(const std::string& path){
	std::ifstream in(path, std::ios::binary);
	std::stringstream ss;
	ss << in.rdbuf();
	return ss.str();
}

std::vector<std::string> Split(const std::string& s, char sep){
	std::vector<std::string> out(1);
	bool quoted = false;
	for(char c : s){
		if(c == '"') quoted = !quoted;
		if(c == sep && !quoted) out.emplace_back();
		else out.back() += c;
	}
	return out;
}

std::vector<std::string> Lines(const std::string& s){
	std::vector<std::string> out;
	std::istringstream in(s);
	for(std::string l; std::getline(in, l);) out.push_back(l);
	return out;
}

int Column(const std::string& name){
	const auto h = Split(Perf::CsvHeader(), ',');
	for(size_t i = 0; i < h.size(); i++) if(h[i] == name) return (int)i;
	return -1;
}

Perf::Setup MakeSetup(const TempDir& tmp){
	Perf::Setup s;
	s.projectPath = tmp.Str();
	s.revyName = "Test Revy";
	s.date.tm_year = 126; s.date.tm_mon = 11; s.date.tm_mday = 4;
	s.refreshHz = 60;
	s.header = {"CPU: test"};
	s.sampler = [](Perf::Sample& x){
		x.ramBytes = 300ll * 1024 * 1024;
		x.clip = "a, b.mp4";
		x.decodeMode = "software";
	};
	return s;
}

constexpr uint64_t MS = 1000000;

} // namespace

TEST_CASE("Perf: off, nothing is measured or written"){
	TempDir tmp("perf");
	CHECK_FALSE(Perf::On());
	Perf::Count(Perf::Counter::TextDraws);
	{ Perf::Scope s(Perf::Stage::SlaveText); }
	Perf::Event("x");
	Perf::FrameDone(Perf::NowNs());
	CHECK_FALSE(std::filesystem::exists(tmp.Path() / "perflog"));
}

TEST_CASE("Perf: a second of frames becomes one row"){
	TempDir tmp("perf");
	std::string base;
	REQUIRE(Perf::Start(MakeSetup(tmp), &base));
	CHECK(Perf::On());
	CHECK(base.find("perflog/TestRevy-2026-12-04-1-perf") != std::string::npos);

	// 59 frames of 10 ms, one of 50 ms: a spike (over 2 x 16.7 ms).
	uint64_t t = Perf::NowNs();
	for(int i = 0; i < 60; i++){
		Perf::Add(Perf::Stage::SlaveText, 4 * MS);
		Perf::Add(Perf::Stage::PresentSlave, i == 30 ? 40 * MS : 2 * MS);
		Perf::Count(Perf::Counter::TextRasterised, 3);
		Perf::Set(Perf::Gauge::Images, i);
		if(i == 20) Perf::Cue("Akt 1, line 7: show a.png");
		t += (i == 30 ? 50 : 10) * MS;
		if(i == 59) t += 1000 * MS;      // makes sure the second is over
		Perf::FrameDone(t);
	}
	Perf::Event("after the second");
	Perf::Stop();
	CHECK_FALSE(Perf::On());

	const auto csv = Lines(Slurp(base + ".csv"));
	REQUIRE(csv.size() == 2);
	CHECK(csv[0] == Perf::CsvHeader());
	const auto row = Split(csv[1], ',');
	REQUIRE(row.size() == Split(csv[0], ',').size());
	CHECK(row[Column("frame_min_ms")] == "10.00");
	CHECK(row[Column("frame_max_ms")] == "1010.00");
	CHECK(row[Column("frame_p95_ms")] == "10.00");
	CHECK(row[Column("frames_over_33_3ms")] == "2");
	CHECK(row[Column("spikes")] == "2");
	CHECK(row[Column("slave_text_avg_ms")] == "4.000");
	CHECK(row[Column("present_slave_max_ms")] == "40.000");
	CHECK(row[Column("text_rasterised")] == "180");
	CHECK(row[Column("images_max")] == "59");
	CHECK(row[Column("ram_mb")] == "300");
	CHECK(row[Column("video")] == "\"a, b.mp4\"");
	CHECK(row[Column("decode_mode")] == "software");
	CHECK(row[Column("vram_used_mb")].empty());     // not sampled: left empty

	const std::string log = Slurp(base + ".log");
	CHECK(log.find("CPU: test") != std::string::npos);
	CHECK(log.find("Show started") != std::string::npos);
	CHECK(log.find("Cue Akt 1, line 7: show a.png") != std::string::npos);
	// The spike names its biggest stage first, and the last cue.
	CHECK(log.find("SPIKE 50.0 ms: present_slave 40.0 slave_text 4.0 | not measured 6.0 | last cue: Akt 1, line 7: show a.png") != std::string::npos);
	CHECK(log.find("after the second") != std::string::npos);
	CHECK(log.find("Show ended") != std::string::npos);
}

TEST_CASE("Perf: counters start again every second, and a new show gets a new run"){
	TempDir tmp("perf");
	std::string first, second;
	REQUIRE(Perf::Start(MakeSetup(tmp), &first));
	uint64_t t = Perf::NowNs();
	Perf::Count(Perf::Counter::DrawCalls, 5);
	Perf::FrameDone(t += 1001 * MS);
	Perf::FrameDone(t += 1001 * MS);
	Perf::Stop();
	const auto csv = Lines(Slurp(first + ".csv"));
	REQUIRE(csv.size() == 3);
	CHECK(Split(csv[1], ',')[Column("draw_calls")] == "5");
	CHECK(Split(csv[2], ',')[Column("draw_calls")] == "0");

	REQUIRE(Perf::Start(MakeSetup(tmp), &second));
	Perf::Stop();
	CHECK(second.find("-2-perf") != std::string::npos);
}

TEST_CASE("Perf: the live numbers follow the last second"){
	TempDir tmp("perf");
	REQUIRE(Perf::Start(MakeSetup(tmp)));
	uint64_t t = Perf::NowNs();
	for(int i = 0; i < 50; i++){
		Perf::Add(Perf::Stage::MasterDraw, 2 * MS);
		Perf::FrameDone(t += 20 * MS);
	}
	// The 50th frame ends the second.
	const auto& l = Perf::LastSecond();
	CHECK(l.valid);
	CHECK(l.fps == doctest::Approx(50.0).epsilon(0.01));
	CHECK(l.frameAvgMs == doctest::Approx(20.0).epsilon(0.001));
	CHECK(l.over16 == 50);
	CHECK(l.stageAvgMs[(int)Perf::Stage::MasterDraw] == doctest::Approx(2.0));
	Perf::Stop();
}

TEST_CASE("Perf: a project folder that can't be written leaves it off"){
	TempDir tmp("perf");
	tmp.Write("perflog", "a file, not a folder");
	CHECK_FALSE(Perf::Start(MakeSetup(tmp)));
	CHECK_FALSE(Perf::On());
}
