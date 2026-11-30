#include "Cli/FrameRecorder.h"
#include "doctest/doctest.h"
#include "support/TempDir.h"
#include <fstream>
#include <iterator>
#include <string>

TEST_CASE("FrameRecorder: names frames and clears stale takes")
{
    TempDir temp("raywaves_record");
    const fs::path dir = temp.Path() / "take";

    FrameRecorder recorder;
    std::string error;
    REQUIRE(recorder.b_Open(dir, error));
    CHECK(error.empty());
    CHECK(fs::is_directory(dir));

    const fs::path frame = recorder.FramePath(7);
    CHECK(frame.filename().string() == "frame_00007.png");
    CHECK(frame.parent_path() == dir);

    std::ofstream(frame).put('x');
    std::ofstream(dir / "frame_99999.png").put('x');
    std::ofstream(dir / "notes.txt").put('x');

    FrameRecorder reopened;
    REQUIRE(reopened.b_Open(dir, error));
    CHECK(!fs::exists(frame));
    CHECK(!fs::exists(dir / "frame_99999.png"));
    CHECK(fs::exists(dir / "notes.txt"));

    REQUIRE(reopened.b_WriteManifest("{\"frames\":0}", error));
    std::ifstream manifest(dir / "record.json");
    const std::string text((std::istreambuf_iterator<char>(manifest)), std::istreambuf_iterator<char>());
    CHECK(text == "{\"frames\":0}");
}

TEST_CASE("FrameRecorder: reports an unusable output path")
{
    FrameRecorder recorder;
    std::string error;
    const fs::path file_path = fs::temp_directory_path() / "raywaves_record_file";
    std::ofstream(file_path).put('x');

    CHECK(!recorder.b_Open(file_path / "child", error));
    CHECK(!error.empty());

    std::error_code ignore;
    fs::remove(file_path, ignore);
}
