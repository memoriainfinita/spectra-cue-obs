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
#include <map>
#include <string>
#include <vector>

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

FadeSpec fade(long long ms, Curve::Shape shape) {
    FadeSpec f;
    f.duration = Ms{ms};
    f.curve.shape = shape;
    return f;
}

// An automation point is [milliseconds, value] — an array, and absolute time,
// not a normalised position (host/src/audio_params.cpp:70-72). An object here
// is skipped without a word, leaving a lane that exists in the file and does
// nothing.
nlohmann::json point(long long ms, double v) {
    return nlohmann::json::array({ms, v});
}

Show build_tour() {
    Show s;
    s.name = "Spectra tour";
    s.buses.push_back(Bus::main());

    Bus fx;
    fx.id = "tour-bus-fx";
    fx.name = "FX";
    fx.volume = 0.8;
    s.buses.push_back(fx);

    Bus monitor;
    monitor.id = "tour-bus-monitor";
    monitor.name = "Monitor";
    monitor.balance = -0.5;                       // audibly off-centre
    // Without routing a bus is decorative: apply_routing reads these two keys
    // (host/src/bus_manager.cpp:50-55), and monitor_only is one of the three
    // values mon_parse accepts (:16-20).
    monitor.routing = {{"monitoring", "monitor_only"}, {"tracks", 2}};
    s.buses.push_back(monitor);

    CueList list;
    list.id = "tour-list-main";
    list.name = "Tour";
    list.cues.push_back(
        audio_cue("tour-audio-plain", "1", "GO: plain audio, no fades", "beep.wav"));

    // bed.wav dura 4 s: con loop.wav (1 s) el fade de entrada de 2 s se cortaba
    // a la mitad y el de salida no llegaba a empezar, asi que la cue no podia
    // ensenar lo que su nombre promete (medido en el recorrido del tour).
    Cue fades = audio_cue("tour-audio-fade", "2",
                          "GO: waits 0.5 s, fades in over 2 s, fades out over 1 s",
                          "bed.wav");
    fades.fade_in = fade(2000, Curve::Shape::s_curve);
    fades.fade_out = fade(1000, Curve::Shape::ease_out);
    fades.pre_wait = Ms{500};
    list.cues.push_back(std::move(fades));

    Cue loop = audio_cue("tour-audio-loop", "3",
                         "GO: loops its middle 3 times then plays out. Volume rises "
                         "and it pans left to right over the first 3 s",
                         "bed.wav");
    // Los puntos caen DENTRO del medio: con loop.wav (1 s) el loop_end de 2 s y
    // el media_out de 3 s quedaban fuera del archivo, la cue duraba 2,8 s en vez
    // de los 3 que dice su automatizacion, y al devampar (cue 17) quedaban 241 ms
    // de cola, que al oido es un corte. bed.wav son ocho notas de 500 ms, asi que
    // el centro que se repite se oye como tal.
    loop.params["loop"] = true;
    loop.params["loop_count"] = 3;
    loop.params["loop_start_ms"] = 1000;
    loop.params["loop_end_ms"] = 2500;
    loop.params["media_in_ms"] = 0;
    loop.params["media_out_ms"] = 4000;
    // volume and pan are the only live automation targets
    // (host/src/audio_params.cpp:101-107).
    loop.params["automation"] = nlohmann::json::array({
        {{"target", "volume"},
         {"points", nlohmann::json::array({point(0, 0.4), point(3000, 1.0)})}},
        {{"target", "pan"},
         {"points", nlohmann::json::array({point(0, -1.0), point(3000, 1.0)})}},
    });
    list.cues.push_back(std::move(loop));

    Cue vid = make_cue("tour-video-geom", "4",
                       "GO: video at half size off-centre with its bottom edge "
                       "pulled in. Follows straight on to cue 5",
                       "video");
    vid.target = media("clip.mp4");
    vid.params = {
        {"volume", 1.0}, {"loop", false}, {"play_count", 1}, {"rate", 1.0},
        {"sends", nlohmann::json::array({{{"bus", kMainBusId}, {"level", 1.0}}})},
        {"x", 120}, {"y", 80}, {"scale", 0.5}, {"rotation", 0.0},
        {"opacity", 0.9}, {"anchor", "center"}, {"fill", "fit"},
        // Corner-pin: bottom edge pulled in, so the warp is obvious on screen.
        {"corners", nlohmann::json::array({
            nlohmann::json::array({0.0, 0.0}), nlohmann::json::array({1.0, 0.0}),
            nlohmann::json::array({0.85, 1.0}), nlohmann::json::array({0.15, 1.0})})},
    };
    vid.next_action = NextAction::trigger_after_end;
    list.cues.push_back(std::move(vid));

    Cue img = make_cue("tour-image-hold", "5",
                       "follows cue 4 by itself: still image held for 5 s", "image");
    img.target = media("still.png");
    img.duration_override = Ms{5000};
    img.post_wait = Ms{500};
    img.params = {{"scale", 0.5}, {"opacity", 1.0},
                  {"anchor", "center"}, {"fill", "fit"}};
    list.cues.push_back(std::move(img));

    auto group = [&](const std::string& id, const std::string& number,
                     const std::string& name, GroupMode mode) {
        Cue g = make_cue(id, number, name, "group");
        g.group_mode = mode;   // a typed enum: an invented mode cannot compile
        return g;
    };

    Cue timeline = group("tour-group-timeline", "6",
                         "GO: timeline group, its two children on their own offsets",
                         GroupMode::timeline);
    timeline.children.push_back(
        audio_cue("tour-group-timeline-a", "6.1", "starts now", "beep.wav"));
    Cue late = audio_cue("tour-group-timeline-b", "6.2", "starts 1 s in", "beep.wav");
    late.pre_wait = Ms{1000};
    timeline.children.push_back(std::move(late));
    list.cues.push_back(std::move(timeline));

    // Los dos modos start_first arrancan SOLO el primer hijo (engine.cpp:346-353).
    // Lo que los distingue es donde queda el playhead, no cuando acaba el grupo:
    // enter lo deja en el segundo hijo y exit lo saca a la cue siguiente. Medido
    // en el recorrido del tour; los nombres anteriores describian otra cosa.
    Cue first_enter = group("tour-group-enter", "7",
                            "GO: starts its first child only, playhead ENTERS the "
                            "group. Next GO fires 7.2",
                            GroupMode::start_first_enter);
    first_enter.children.push_back(
        audio_cue("tour-group-enter-a", "7.1", "the one that fires now", "beep.wav"));
    first_enter.children.push_back(
        audio_cue("tour-group-enter-b", "7.2", "waits for the next GO", "bed.wav"));
    list.cues.push_back(std::move(first_enter));

    Cue first_exit = group("tour-group-exit", "8",
                           "GO: starts its first child only, playhead LEAVES the "
                           "group. Next GO fires cue 9, not 8.2",
                           GroupMode::start_first_exit);
    first_exit.children.push_back(
        audio_cue("tour-group-exit-a", "8.1", "the one that fires now", "beep.wav"));
    first_exit.children.push_back(
        audio_cue("tour-group-exit-b", "8.2", "never reached by GO", "bed.wav"));
    list.cues.push_back(std::move(first_exit));

    // "GO again to stop" no era posible: las politicas son restart, new_instance
    // e ignore (cue.h:28), y esta cue usa restart, que reordena y vuelve a empezar.
    Cue playlist = group("tour-group-playlist", "9",
                         "GO: playlist, shuffled and repeating. GO again reshuffles "
                         "and restarts it",
                         GroupMode::playlist);
    playlist.playlist_repeat = true;
    playlist.playlist_shuffle = true;
    playlist.children.push_back(
        audio_cue("tour-group-playlist-a", "9.1", "one", "beep.wav"));
    playlist.children.push_back(
        audio_cue("tour-group-playlist-b", "9.2", "two", "loop.wav"));
    list.cues.push_back(std::move(playlist));

    // Choke: two cues in group 1, so firing the second cuts the first.
    Cue choke_a = audio_cue("tour-choke-a", "10",
                            "GO: choke group 1. Now fire 11 and hear this cut",
                            "loop.wav");
    choke_a.choke_group = 1;
    choke_a.color = 0xE0533A;
    list.cues.push_back(std::move(choke_a));

    Cue choke_b = audio_cue("tour-choke-b", "11",
                            "GO: same choke group, cuts cue 10", "beep.wav");
    choke_b.choke_group = 1;
    choke_b.color = 0xE0533A;
    list.cues.push_back(std::move(choke_b));

    // loop.wav and not beep.wav: beep lasts 400 ms, and two of them stacked are
    // over before anyone can hear that there were two.
    Cue stacked = audio_cue("tour-retrigger-new", "12",
                            "GO twice quickly: stacks a second voice (new_instance)",
                            "loop.wav");
    stacked.retrigger = RetriggerPolicy::new_instance;
    list.cues.push_back(std::move(stacked));

    Cue once = audio_cue("tour-retrigger-ignore", "13",
                         "GO twice: the second press does nothing (ignore)",
                         "loop.wav");
    once.retrigger = RetriggerPolicy::ignore;
    list.cues.push_back(std::move(once));

    Cue disarmed = audio_cue("tour-disarmed", "14",
                             "GO: nothing happens, this cue is disarmed",
                             "beep.wav");
    disarmed.armed = false;
    list.cues.push_back(std::move(disarmed));

    auto control = [&](const std::string& id, const std::string& number,
                       const std::string& name, const std::string& target,
                       const std::string& action, nlohmann::json extra) {
        Cue c = make_cue(id, number, name, "control");
        c.target = target;           // a cue id, not a number (engine.cpp:1042)
        c.params = {{"target_cue", target}, {"action", action}};
        for (auto& [k, v] : extra.items()) c.params[k] = v;
        return c;
    };

    // The fade length is the cue's own duration, NOT a "fade_time" param:
    // begin_control reads cue.duration_override (core/src/engine.cpp:431), and
    // the inspector's "Fade time" field edits that same value. Writing
    // fade_time into params would leave the fade at 0 ms — an instant jump,
    // while this cue's name promises three seconds.
    // stop_target has to be explicit too: the engine defaults it to false
    // (engine.cpp:435), even though default_params() offers true to new cues.
    Cue fade_cue = control("tour-control-fade", "15",
                           "GO: fades cue 3 to silence over 3 s then stops it",
                           "tour-audio-loop", "fade",
                           {{"to", 0.0}, {"param", "volume"},
                            {"curve", "ease_out"}, {"stop_target", true}});
    fade_cue.duration_override = Ms{3000};
    list.cues.push_back(std::move(fade_cue));

    list.cues.push_back(control("tour-control-stop", "16", "GO: stops cue 3",
                                "tour-audio-loop", "stop", nlohmann::json::object()));
    list.cues.push_back(control("tour-control-devamp", "17",
                                "GO: cue 3 leaves its loop and plays out",
                                "tour-audio-loop", "devamp", nlohmann::json::object()));

    Cue sends = audio_cue("tour-sends", "18",
                          "GO: to Main at unity, FX at -6 dB, Monitor at -12 dB",
                          "loop.wav");
    sends.params["sends"] = nlohmann::json::array({
        {{"bus", kMainBusId}, {"level", 1.0}},
        {{"bus", "tour-bus-fx"}, {"level", 0.5}},
        {{"bus", "tour-bus-monitor"}, {"level", 0.25}},
    });
    list.cues.push_back(std::move(sends));

    s.lists.push_back(std::move(list));
    s.active_list_id = "tour-list-main";

    CueList spare;
    spare.id = "tour-list-spare";
    spare.name = "Second list";
    spare.cues.push_back(
        audio_cue("tour-spare-audio", "20", "a cue in the other list", "beep.wav"));
    s.lists.push_back(std::move(spare));

    ButtonSet set;
    set.id = "tour-set";
    set.name = "Tour buttons";
    set.rows = 4;
    set.cols = 6;
    set.pages = 1;

    ButtonSlot owned;
    owned.page = 0;
    owned.row = 0;
    owned.col = 0;
    owned.key = "q";
    // A control cue, so the button owns no media: an owned cue's media is never
    // relativised on save nor resolved on load (core/src/show_io.cpp:490, :517),
    // so it would keep this machine's absolute path.
    Cue button_stop = make_cue("tour-button-owned", "19", "Button: stop cue 3",
                               "control");
    button_stop.target = "tour-audio-loop";
    button_stop.params = {{"target_cue", "tour-audio-loop"}, {"action", "stop"}};
    owned.cue = std::move(button_stop);
    set.layout.push_back(std::move(owned));

    ButtonSlot ref;
    ref.page = 0;
    ref.row = 0;
    ref.col = 1;
    ref.key = "w";
    ref.cue_ref = "tour-control-stop";
    set.layout.push_back(std::move(ref));

    s.button_sets.push_back(std::move(set));
    s.active_set_id = "tour-set";
    return s;
}

// The cues here are all valid: nothing in validate() checks that the other end
// exists (osc_cue.cpp:56-61, midi_cue.cpp:62-64, http_cue.cpp:68-73,
// obs_cue.cpp:105-111). Without a receiver they simply fire into silence, which
// is precisely why they are not in the tour: there you must be able to tell a
// working product from a missing one by looking and listening.
Show build_integrations() {
    Show s;
    s.name = "Spectra integrations";
    s.buses.push_back(Bus::main());

    OscDestination osc;
    osc.id = "int-osc-local";
    osc.name = "Local OSC receiver";
    osc.host = "127.0.0.1";
    osc.port = 9000;
    s.osc_destinations.push_back(osc);

    HttpDestination http;
    http.id = "int-http-local";
    http.name = "Local HTTP receiver";
    http.base_url = "http://127.0.0.1:8080";
    http.headers.push_back(HttpHeader{"X-Spectra-Example", "1"});
    s.http_destinations.push_back(http);

    MidiDestination midi;
    midi.id = "int-midi-loop";
    midi.name = "loopMIDI";
    midi.port_name = "loopMIDI Port";
    s.midi_destinations.push_back(midi);

    CueList list;
    list.id = "int-list-main";
    list.name = "Integrations";

    Cue osc_cue = make_cue("int-osc-cue", "1",
                           "GO: sends /spectra/example 1 to 127.0.0.1:9000", "osc");
    osc_cue.params = {{"destination", "int-osc-local"},
                      {"address", "/spectra/example"},
                      {"args", nlohmann::json::array({{{"type", "i"}, {"value", 1}}})}};
    list.cues.push_back(std::move(osc_cue));

    Cue http_cue = make_cue("int-http-cue", "2",
                            "GO: POSTs to 127.0.0.1:8080/example", "http");
    http_cue.params = {{"destination", "int-http-local"},
                       {"method", "POST"},
                       {"path", "/example"},
                       {"body", "{\"from\":\"spectra\"}"}};
    list.cues.push_back(std::move(http_cue));

    Cue midi_cue = make_cue("int-midi-cue", "3",
                            "GO: note on, channel 1, note 60", "midi");
    midi_cue.params = {{"destination", "int-midi-loop"},
                       {"messages", nlohmann::json::array({
                           {{"type", "note_on"}, {"channel", 1},
                            {"number", 60}, {"value", 127}}})}};
    list.cues.push_back(std::move(midi_cue));

    Cue obs_cue = make_cue("int-obs-cue", "4",
                           "GO: switches to a scene called Spectra Example", "obs");
    obs_cue.params = {{"action", "set_scene"}, {"scene", "Spectra Example"}};
    list.cues.push_back(std::move(obs_cue));

    s.lists.push_back(std::move(list));
    s.active_list_id = "int-list-main";

    // The key is "op", not "command" (host/src/trigger_dispatch.cpp:21). A wrong
    // key falls back to the default in silence, so the binding would appear to
    // work for the wrong reason.
    TriggerBinding trig;
    trig.id = "int-trigger-note";
    trig.source.kind = "midi_note";
    trig.source.channel = 1;
    trig.source.number = 36;
    trig.action.kind = "transport";
    trig.action.params = {{"op", "go"}};
    s.triggers.push_back(std::move(trig));

    // Also "op" here (host/src/feedback.cpp:28): "pause" lights the LED while
    // the transport is paused.
    FeedbackBinding fb;
    fb.id = "int-feedback-paused";
    fb.state.kind = "transport";
    fb.state.params = {{"op", "pause"}};
    fb.output.destination = "int-midi-loop";
    fb.output.type = "note_on";
    fb.output.channel = 1;
    fb.output.number = 40;
    fb.output.on_value = 127;
    fb.output.off_value = 0;
    s.feedback.push_back(std::move(fb));

    return s;
}

// The Spanish shows are the English ones with these names, so the two cannot
// drift apart in anything else. A name missing here stops the generator. Bus
// names stay: a new show has them in English in both languages.
const std::map<std::string, std::string> kSpanish = {
    {"Spectra tour", "Recorrido por Spectra"},
    {"Tour", "Recorrido"},
    {"GO: plain audio, no fades", "GO: audio sin más, sin fundidos"},
    {"GO: waits 0.5 s, fades in over 2 s, fades out over 1 s",
     "GO: espera 0,5 s, entra con un fundido de 2 s y sale con uno de 1 s"},
    {"GO: loops its middle 3 times then plays out. Volume rises and it pans left to right over "
     "the first 3 s",
     "GO: repite su parte central 3 veces y sigue hasta el final. En los primeros 3 s sube el "
     "volumen y pasa de izquierda a derecha"},
    {"GO: video at half size off-centre with its bottom edge pulled in. Follows straight on to "
     "cue 5",
     "GO: vídeo a la mitad de tamaño, descentrado y con el borde inferior encogido. Al acabar "
     "sigue la cue 5"},
    {"follows cue 4 by itself: still image held for 5 s",
     "sigue sola a la cue 4: imagen fija durante 5 s"},
    {"GO: timeline group, its two children on their own offsets",
     "GO: grupo en línea de tiempo, cada una de sus dos hijas en su momento"},
    {"starts now", "empieza ya"},
    {"starts 1 s in", "empieza al segundo"},
    {"GO: starts its first child only, playhead ENTERS the group. Next GO fires 7.2",
     "GO: inicia solo su primera hija y el cabezal ENTRA en el grupo. El próximo GO dispara la 7.2"},
    {"the one that fires now", "la que se dispara ahora"},
    {"waits for the next GO", "espera al próximo GO"},
    {"GO: starts its first child only, playhead LEAVES the group. Next GO fires cue 9, not 8.2",
     "GO: inicia solo su primera hija y el cabezal SALE del grupo. El próximo GO dispara la cue 9, "
     "no la 8.2"},
    {"never reached by GO", "GO nunca llega a esta"},
    {"GO: playlist, shuffled and repeating. GO again reshuffles and restarts it",
     "GO: lista de reproducción, en orden aleatorio y repetida. Otro GO la baraja y la reinicia"},
    {"one", "una"},
    {"two", "dos"},
    {"GO: choke group 1. Now fire 11 and hear this cut",
     "GO: grupo de corte 1. Ahora dispara la 11 y oirás cómo se corta esta"},
    {"GO: same choke group, cuts cue 10", "GO: mismo grupo de corte, corta la cue 10"},
    {"GO twice quickly: stacks a second voice (new_instance)",
     "GO dos veces seguidas: suena una segunda voz encima (Nueva instancia)"},
    {"GO twice: the second press does nothing (ignore)",
     "GO dos veces: la segunda no hace nada (Ignorar)"},
    {"GO: nothing happens, this cue is disarmed", "GO: no pasa nada, esta cue está desarmada"},
    {"GO: fades cue 3 to silence over 3 s then stops it",
     "GO: funde la cue 3 hasta el silencio en 3 s y la para"},
    {"GO: stops cue 3", "GO: para la cue 3"},
    {"GO: cue 3 leaves its loop and plays out",
     "GO: la cue 3 sale de su bucle y sigue hasta el final"},
    {"GO: to Main at unity, FX at -6 dB, Monitor at -12 dB",
     "GO: a Main sin atenuar, a FX a -6 dB y a Monitor a -12 dB"},
    {"Second list", "Segunda lista"},
    {"a cue in the other list", "una cue de la otra lista"},
    {"Tour buttons", "Botones del recorrido"},
    {"Button: stop cue 3", "Botón: para la cue 3"},
    {"Spectra integrations", "Integraciones de Spectra"},
    {"Integrations", "Integraciones"},
    {"Local OSC receiver", "Receptor OSC local"},
    {"Local HTTP receiver", "Receptor HTTP local"},
    {"loopMIDI", "loopMIDI"},
    {"GO: sends /spectra/example 1 to 127.0.0.1:9000",
     "GO: envía /spectra/example 1 a 127.0.0.1:9000"},
    {"GO: POSTs to 127.0.0.1:8080/example", "GO: hace un POST a 127.0.0.1:8080/example"},
    {"GO: note on, channel 1, note 60", "GO: nota on, canal 1, nota 60"},
    {"GO: switches to a scene called Spectra Example",
     "GO: cambia a una escena llamada Spectra Example"},
};

void to_spanish(std::string& name) {
    const auto it = kSpanish.find(name);
    if (it == kSpanish.end()) {
        std::cerr << "no Spanish for: " << name << "\n";
        std::exit(1);
    }
    name = it->second;
}

void to_spanish(std::vector<Cue>& cues) {
    for (Cue& c : cues) {
        to_spanish(c.name);
        to_spanish(c.children);
    }
}

Show in_spanish(Show s) {
    to_spanish(s.name);
    for (CueList& l : s.lists) {
        to_spanish(l.name);
        to_spanish(l.cues);
    }
    for (ButtonSet& b : s.button_sets) {
        to_spanish(b.name);
        for (ButtonSlot& slot : b.layout)
            if (slot.cue) to_spanish(slot.cue->name);
    }
    for (auto& d : s.osc_destinations) to_spanish(d.name);
    for (auto& d : s.http_destinations) to_spanish(d.name);
    for (auto& d : s.midi_destinations) to_spanish(d.name);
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

    const std::vector<std::pair<std::string, Show>> shows = {
        {"01-tour.spectra", build_tour()},
        {"01-recorrido.spectra", in_spanish(build_tour())},
        {"02-integrations.spectra", build_integrations()},
        {"02-integraciones.spectra", in_spanish(build_integrations())},
    };
    for (const auto& [file, show] : shows) {
        if (!save_show(show, g_dir / file)) {
            std::cerr << "failed to write " << file << "\n";
            return 1;
        }
        std::cout << "wrote " << file << "\n";
    }
    return 0;
}
