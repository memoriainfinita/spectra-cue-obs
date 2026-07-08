// SPDX-License-Identifier: GPL-3.0
#include <spectra_host/media_import.h>

namespace fs = std::filesystem;

namespace spectra::host {

// Same rule save uses to decide relative-vs-absolute (show_io relativize_media),
// so import and save can never disagree.
static bool under_dir(const fs::path& src, const fs::path& dir) {
    std::error_code ec;
    fs::path rel = fs::relative(src, dir, ec);
    return !ec && !rel.empty() && rel.native()[0] != '.';
}

ImportResult import_into_show(const fs::path& src, const fs::path& show_dir) {
    ImportResult r;
    r.name = src.filename().string();

    if (under_dir(src, show_dir)) {          // already portable: reference in place
        r.target = fs::absolute(src);
        return r;
    }

    std::error_code ec;
    fs::path media = show_dir / "media";
    fs::create_directories(media, ec);

    fs::path dest = media / src.filename();
    if (fs::exists(dest)) {                   // collision with a different file
        std::string stem = src.stem().string();
        std::string ext = src.extension().string();
        for (int n = 1; ; ++n) {
            dest = media / (stem + "-" + std::to_string(n) + ext);
            if (!fs::exists(dest)) break;
        }
    }

    bool done = fs::copy_file(src, dest, ec);
    if (!done || ec) { r.ok = false; return r; }
    r.target = fs::absolute(dest);
    r.name = dest.filename().string();
    r.copied = true;
    return r;
}

fs::path show_bundle_path(const fs::path& picked) {
    fs::path stem = picked.stem();
    fs::path parent = picked.parent_path();
    if (parent.filename() == stem) return picked;   // already its own folder
    return parent / stem / picked.filename();
}

}  // namespace spectra::host
