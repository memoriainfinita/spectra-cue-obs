// SPDX-License-Identifier: GPL-3.0
// Writes examples/shows/*.spectra. The shows are generated, never hand-edited:
// a hand-written fixture can carry a value the parser degrades in silence (a
// group_mode that does not exist becomes none, and the cue then reads as an
// unknown cue-type), while a typed struct cannot compile that mistake.
//
// Ids are literal so regenerating unchanged content yields a byte-identical
// file. Run it by hand after changing the content or the show format, then
// commit its output alongside this file.
#include <spectra/show.h>
#include <spectra/show_io.h>

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>

namespace fs = std::filesystem;
using namespace spectra;

namespace {

fs::path g_dir;   // examples/shows

// Media lives next to the show and is addressed absolutely here: save_show
// relativises it on the way out, but only for paths under the show folder
// (relativize_media skips anything that would start with "..", leaving this
// machine's absolute path in the committed file).
std::string media(const std::string& name) {
    fs::path p = g_dir / "media" / name;
    if (!fs::exists(p)) {
        std::cerr << "missing media: " << p.string() << "\n";
        std::exit(1);
    }
    return p.generic_string();
}

Cue make_cue(std::string id, const std::string& number, std::string name,
             std::string type) {
    Cue c;
    c.id = std::move(id);   // literal, never new_id(): regeneration must be stable
    if (auto n = CueNumber::parse(number)) c.number = *n;
    c.name = std::move(name);
    c.type = std::move(type);
    c.params = nlohmann::json::object();
    return c;
}

Cue audio_cue(std::string id, const std::string& number, std::string name,
              const std::string& file) {
    Cue c = make_cue(std::move(id), number, std::move(name), "audio");
    c.target = media(file);
    c.params = {{"volume", 1.0}, {"loop", false}, {"play_count", 1}, {"rate", 1.0},
                {"sends", nlohmann::json::array({{{"bus", kMainBusId}, {"level", 1.0}}})}};
    return c;
}

Show build_tour() {
    Show s;
    s.name = "Spectra tour";
    s.buses.push_back(Bus::main());

    CueList list;
    list.id = "tour-list-main";
    list.name = "Tour";
    list.cues.push_back(
        audio_cue("tour-audio-plain", "1", "GO: plain audio, no fades", "beep.wav"));
    s.lists.push_back(std::move(list));
    s.active_list_id = "tour-list-main";
    return s;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: make_example_shows <examples/shows dir>\n";
        return 2;
    }
    // Absolute, always. relativize_media only rewrites absolute targets, so a
    // relative directory here yields paths relative to whatever the working
    // directory happened to be, and the show only resolves when opened from
    // that same place.
    std::error_code ec;
    g_dir = fs::weakly_canonical(fs::absolute(fs::path(argv[1]), ec), ec);
    if (ec || !fs::exists(g_dir)) {
        std::cerr << "no such directory: " << argv[1] << "\n";
        return 2;
    }

    if (!save_show(build_tour(), g_dir / "01-tour.spectra")) {
        std::cerr << "failed to write 01-tour.spectra\n";
        return 1;
    }
    std::cout << "wrote 01-tour.spectra\n";
    return 0;
}
