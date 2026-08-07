// SPDX-License-Identifier: GPL-3.0
#include <catch2/catch_amalgamated.hpp>
#include <spectra_host/fs_capability.h>

#include <filesystem>
#include <fstream>

using namespace spectra::host;

namespace {

// Runs the job when told to, so a test can assert that dispatch returned
// BEFORE any disk work happened -- which is the whole point of the seam.
struct ManualAsync {
    std::vector<std::function<void()>> jobs;
    Async runner() { return [this](std::function<void()> j) { jobs.push_back(std::move(j)); }; }
    void run_all() {
        auto pending = std::move(jobs);
        jobs.clear();
        for (auto& j : pending) j();
    }
};

std::filesystem::path temp_dir(const std::string& name) {
    auto p = std::filesystem::temp_directory_path() / ("spectra-fs-" + name);
    std::filesystem::remove_all(p);
    std::filesystem::create_directories(p);
    return p;
}

CapabilityCall fs_call(const std::string& method, nlohmann::json args,
                       const std::string& ref = "p#1") {
    CapabilityCall c;
    c.client = "cli1";
    c.plugin = "p";
    c.capability = "fs";
    c.method = method;
    c.ref = ref;
    c.args = std::move(args);
    return c;
}

}  // namespace

TEST_CASE("fs list answers in the call because a directory listing is bounded") {
    auto dir = temp_dir("list");
    std::ofstream(dir / "a.txt") << "hi";
    std::filesystem::create_directories(dir / "sub");

    ManualAsync async;
    FsCapability cap(async.runner(), [](const std::string&, const nlohmann::json&) {});
    auto r = cap.call(fs_call("list", {{"path", dir.string()}}));
    REQUIRE(r.ok);
    REQUIRE(r.result["entries"].size() == 2);
    REQUIRE(async.jobs.empty());   // no worker needed
}

TEST_CASE("fs list on a path that is not there says not_found and not bad_args") {
    ManualAsync async;
    FsCapability cap(async.runner(), [](const std::string&, const nlohmann::json&) {});
    auto r = cap.call(fs_call(
        "list",
        {{"path", (std::filesystem::temp_directory_path() / "spectra-nope-xyz").string()}}));
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == std::string(kErrNotFound));
}

TEST_CASE("fs list of a file is the plugin's mistake and not a permission problem") {
    auto dir = temp_dir("listfile");
    std::ofstream(dir / "a.txt") << "hi";

    ManualAsync async;
    FsCapability cap(async.runner(), [](const std::string&, const nlohmann::json&) {});
    auto r = cap.call(fs_call("list", {{"path", (dir / "a.txt").string()}}));
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == std::string(kErrBadArgs));
}

TEST_CASE("fs read returns before touching the disk and delivers on the ref") {
    auto dir = temp_dir("read");
    std::ofstream(dir / "b.bin", std::ios::binary) << "AB";

    ManualAsync async;
    std::vector<std::pair<std::string, nlohmann::json>> pushed;
    FsCapability cap(async.runner(), [&pushed](const std::string& c, const nlohmann::json& p) {
        pushed.push_back({c, p});
    });

    auto r = cap.call(fs_call("read", {{"path", (dir / "b.bin").string()}}));
    REQUIRE(r.ok);
    REQUIRE(pushed.empty());          // nothing read yet: the answer is async
    REQUIRE(async.jobs.size() == 1);

    async.run_all();
    REQUIRE(pushed.size() == 2);      // one chunk, then the end marker
    REQUIRE(pushed[0].first == "cli1");
    REQUIRE(pushed[0].second["ref"] == "p#1");
    REQUIRE(pushed[0].second["capability"] == "fs");
    REQUIRE(pushed[0].second["payload"]["seq"] == 0);
    // Bytes as integers, the same shape midi uses. A string would have to pick
    // an encoding, and file bytes have none.
    REQUIRE(pushed[0].second["payload"]["data"] == nlohmann::json::array({65, 66}));
    REQUIRE(pushed[1].second["payload"]["eof"] == true);
    REQUIRE(pushed[1].second["payload"]["total"] == 2);
}

TEST_CASE("a file bigger than one chunk arrives as several numbered chunks and one end marker") {
    // Without the sequence number a plugin cannot tell a complete file from one
    // that lost a chunk to an overflowing stream -- it would just write a
    // shorter file and never know.
    auto dir = temp_dir("chunks");
    {
        std::ofstream f(dir / "m.bin", std::ios::binary);
        std::vector<char> chunk(FsCapability::kChunkBytes, 'z');
        f.write(chunk.data(), static_cast<std::streamsize>(chunk.size()));
        f.write(chunk.data(), 10);
    }

    ManualAsync async;
    std::vector<nlohmann::json> pushed;
    FsCapability cap(async.runner(), [&pushed](const std::string&, const nlohmann::json& p) {
        pushed.push_back(p);
    });
    REQUIRE(cap.call(fs_call("read", {{"path", (dir / "m.bin").string()}})).ok);
    async.run_all();

    REQUIRE(pushed.size() == 3);
    REQUIRE(pushed[0]["payload"]["seq"] == 0);
    REQUIRE(pushed[0]["payload"]["data"].size() == FsCapability::kChunkBytes);
    REQUIRE(pushed[1]["payload"]["seq"] == 1);
    REQUIRE(pushed[1]["payload"]["data"].size() == 10);
    REQUIRE(pushed[2]["payload"]["eof"] == true);
    REQUIRE(pushed[2]["payload"]["total"] == FsCapability::kChunkBytes + 10);
}

TEST_CASE("fs read of a file over the ceiling says too_large instead of loading it") {
    auto dir = temp_dir("big");
    {
        std::ofstream f(dir / "big.bin", std::ios::binary);
        std::vector<char> chunk(1024 * 1024, 'x');
        for (int i = 0; i < 5; ++i) f.write(chunk.data(), static_cast<std::streamsize>(chunk.size()));
    }

    ManualAsync async;
    std::vector<nlohmann::json> pushed;
    FsCapability cap(async.runner(), [&pushed](const std::string&, const nlohmann::json& p) {
        pushed.push_back(p);
    });
    REQUIRE(cap.call(fs_call("read", {{"path", (dir / "big.bin").string()}})).ok);
    async.run_all();
    REQUIRE(pushed.size() == 1);
    REQUIRE(pushed[0]["payload"]["error"] == std::string(kErrTooLarge));
    REQUIRE_FALSE(pushed[0]["payload"].contains("data"));
}

TEST_CASE("fs write puts the bytes on disk and reports how many") {
    auto dir = temp_dir("write");
    ManualAsync async;
    std::vector<nlohmann::json> pushed;
    FsCapability cap(async.runner(), [&pushed](const std::string&, const nlohmann::json& p) {
        pushed.push_back(p);
    });

    auto path = (dir / "out.bin").string();
    REQUIRE(cap.call(fs_call("write", {{"path", path}, {"data", {104, 105}}})).ok);
    async.run_all();

    REQUIRE(pushed.size() == 1);
    REQUIRE(pushed[0]["payload"]["written"] == 2);
    std::ifstream f(path, std::ios::binary);
    std::string content((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    REQUIRE(content == "hi");
}

TEST_CASE("fs write refuses a byte outside 0-255 rather than truncating it") {
    ManualAsync async;
    FsCapability cap(async.runner(), [](const std::string&, const nlohmann::json&) {});
    auto r = cap.call(fs_call("write", {{"path", "x"}, {"data", {104, 999}}}));
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.error == std::string(kErrBadArgs));
}

TEST_CASE("an fs result for a panel that already left is dropped") {
    auto dir = temp_dir("gone");
    std::ofstream(dir / "c.bin", std::ios::binary) << "Z";

    ManualAsync async;
    int pushes = 0;
    FsCapability cap(async.runner(), [&pushes](const std::string&, const nlohmann::json&) { ++pushes; });
    REQUIRE(cap.call(fs_call("read", {{"path", (dir / "c.bin").string()}})).ok);
    cap.release("cli1", "");
    async.run_all();
    REQUIRE(pushes == 0);
}

TEST_CASE("fs refuses a call with no path or an unknown method") {
    ManualAsync async;
    FsCapability cap(async.runner(), [](const std::string&, const nlohmann::json&) {});
    REQUIRE(cap.call(fs_call("list", nlohmann::json::object())).error == std::string(kErrBadArgs));
    REQUIRE(cap.call(fs_call("delete", {{"path", "x"}})).error == std::string(kErrUnknownMethod));
    auto no_ref = fs_call("read", {{"path", "x"}}, "");
    REQUIRE(cap.call(no_ref).error == std::string(kErrBadArgs));   // nowhere to answer
}
