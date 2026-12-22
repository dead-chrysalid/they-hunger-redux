#include "FolderObserver.h"
#include <cassert>
#include <fstream>
#include <iostream>
#include <thread>

namespace fs = std::filesystem;
struct Changes : RTGL1::IFileDependency
{
    std::vector<fs::path> paths;
    void OnFileChanged(RTGL1::FileType, const fs::path& path) override { paths.push_back(path); }
};

int main()
{
    const auto root = fs::temp_directory_path() / ("rtgl-folder-test-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(root / "mat");
    fs::create_directories(root / "scenes" / "map" / "mat_junction");
    const auto first = root / "mat" / "first.png";
    const auto second = root / "mat" / "second.ktx2";
    std::ofstream(first) << "initial";
    std::ofstream(root / "scenes" / "map" / "mat_junction" / "ignored.png") << "ignored";
    std::ofstream(root / "mat" / "ignored.txt") << "ignored";
    RTGL1::FolderObserver observer(root);
    auto changes = std::make_shared<Changes>();
    observer.Subscribe(changes);
    auto check = [&] {
        changes->paths.clear();
        std::this_thread::sleep_for(std::chrono::milliseconds(510));
        observer.RecheckFiles();
    };
    check();
    assert(changes->paths == std::vector<fs::path>{first});
    check();
    assert(changes->paths.empty());
    fs::last_write_time(first, fs::last_write_time(first) + std::chrono::seconds(2));
    std::ofstream(second) << "new";
    check();
    assert(changes->paths.size() == 2);
    assert(std::ranges::find(changes->paths, first) != changes->paths.end());
    assert(std::ranges::find(changes->paths, second) != changes->paths.end());
    fs::remove(first);
    check();
    assert(changes->paths.empty()); // Preserve existing deletion semantics.
    std::ofstream(first) << "recreated";
    check();
    assert(changes->paths == std::vector<fs::path>{first});
    fs::remove_all(root);
    std::cout << "Folder observer: initial, unchanged, modified, new, removed, recreated and ignored files passed\n";
}
