---
created: 2026-07-29
status: draft
slice: punto 7 del plan (s62) — salida MIDI + feedback a superficies
---

# Spectra — MIDI output cue + LED feedback

## Alcance

Segundo slice de salida del punto 7 (control externo). Dos features sobre un runtime
de salida MIDI compartido:

1. Cue-type `midi` que emite mensajes MIDI a un puerto de salida al dispararse.
2. Feedback a superficies (LEDs): el estado de spectra emite MIDI de salida para
   iluminar controles de la superficie.

Fuera de este slice: HTTP-out (slice posterior, mismo patrón de cue de integración).

Decisión del usuario (s74): alcance = MIDI-out + feedback juntos (comparten el runtime
de salida MIDI del que depende el feedback). Modelo de feedback: colección propia
`FeedbackBinding` (delegado al asistente con "recomienda lo mejor"; ver Razonamiento).

## Patrón heredado

La cue OSC de salida (s72) fija el molde que las cues de integración de salida heredan:

- Cue-type params-opaca (`OscCueType`, `host/src/osc_cue.cpp`): el core no aprende el
  catálogo; los params son JSON genérico.
- Encoder puro con tests de bytes (`osc_message`, `host/src/osc_message.cpp`).
- Seam de red (`OscSender`, `host/include/spectra_host/osc_sender.h`): fake registra,
  real toca el socket; todas las llamadas en el engine thread.
- Destinos con nombre a nivel de show (`OscDestination` en `core/.../show.h`),
  sincronizados al sender vía `BridgeContext.osc`; comandos add/edit/remove.

El modelo de triggers (s73) fija el molde del feedback como su reverso:

- `TriggerBinding{id, source, action, enabled}` en `Show.triggers`
  (`core/include/spectra/show.h:65`), catálogo de acciones abierto.
- `dispatch_trigger` (`host/src/trigger_dispatch.cpp`) corre en el engine thread,
  casa contra `show().triggers` vivo y traduce cada acción a un body de `apply_command`.

## Razonamiento del modelo de feedback

`FeedbackBinding` standalone (elegido) frente a las alternativas descartadas:

- Reverso simétrico del trigger: input = triggers, output = feedback; cada pieza con un
  solo propósito.
- Permite iluminar un LED por cualquier estado, tenga o no un trigger asociado. La
  alternativa "bidireccional en TriggerBinding" solo ilumina LEDs que además disparan algo.
- Un solo camino de código y UI. La alternativa "ambos" duplica mantenimiento.
- El caso grid (mismo pad dispara e ilumina) se logra emparejando un trigger y un
  feedback sobre la misma nota; sin caso especial.

## A. Runtime de salida MIDI (base compartida)

### Destinos MIDI con nombre

```
struct MidiDestination { std::string id; std::string name; std::string port_name; };
```

- En `Show.midi_destinations` + `find_midi_destination` (molde `OscDestination`).
- Un destino = handle a un puerto de salida MIDI físico, resuelto por nombre de puerto.
- Lo referencian la cue MIDI-out (`params.destination`) y el feedback
  (`FeedbackOutput.destination`).
- Comandos `add/edit/remove_midi_destination` en el bridge (molde de los comandos de
  destino OSC; undo por `removed_`+índice, `commands.cpp:51-65`), sincronizados al sender
  vía `BridgeContext.midi` tras `open_show` y cada comando.
- **Persistencia + snapshot**: serializar en `show_to_json`/`show_from_json`
  (`show_io.cpp:334-337`, junto a `osc_destinations`/`triggers`). Esto los persiste y, a la
  vez, los entrega a la UI: el snapshot embebe `show_to_json` (nota s72; `bridge_snapshot.cpp`
  no serializa destinos por su cuenta).
- Sin bump de `format_version` (aditivo, como OSC dest s72).

### Seam `MidiSender`

Molde `OscSender`:

```
class MidiSender {
  virtual ~MidiSender() = default;
  virtual void set_destinations(const std::vector<spectra::MidiDestination>& dests) = 0;
  virtual bool send(const std::string& dest_id, const std::vector<std::byte>& bytes) = 0;
};
```

- `send` devuelve `false` si el destino es desconocido o el puerto no está abierto.
- Fake registra las llamadas; `RealMidiSender` mantiene `map<dest_id, RtMidiOut>` abierto
  al puerto cuyo nombre casa con `port_name`, resuelto en `set_destinations`.
- Todas las llamadas en el engine thread (RtMidiOut es de un solo hilo; sin Qt).

### Encoder puro `midi_message`

Molde `osc_message`, simétrico con el `parse_midi` de entrada (s73):

```
struct MidiMsg { std::string type; int channel; int number; int value; };
namespace midi_message {
  std::vector<std::byte> encode(const MidiMsg& m);
}
```

- Tipos: `note_on` (0x90|ch, note, velocity), `note_off` (0x80|ch, note, 0),
  `cc` (0xB0|ch, cc, value), `program_change` (0xC0|ch, program — 2 bytes).
- `channel` 1..16 en el modelo, mapeado a 0..15 en el status byte.
- Puro, testeado a bytes contra vectores conocidos.

### Query de puertos disponibles

- Ruta `list_midi_ports` que enumera `RtMidiOut::getPortName`, para que la UI ofrezca un
  dropdown al crear un destino (teclear el nombre de puerto a mano es frágil).
- Vive en el plugin (RtMidi real); no se ejercita en tests offline.

## B. Cue-type `midi` (MIDI-out)

- params-opaca: `{destination, messages: [{type, channel, number, value}, ...]}`.
- Instantánea fire-and-forget (molde `OscCueType`): en `start()` codifica cada mensaje,
  lo envía por el `MidiSender`; `on_error` si el destino es desconocido; `on_finished`.
- Lista de mensajes (no limitada a uno): una cue puede emitir p.ej. note-on + cc.
- Mensajes crudos, sin note-off automático ni duración: un `note_on` sin su `note_off`
  deja la nota colgada (relevante solo si el destino es un sinte, no un LED). El usuario
  compone el note-off como otro mensaje o cue. Auto-off/duración quedan fuera de alcance.
- `validate`: destino no vacío; cada mensaje con `type` de la lista válida, `channel`
  1..16, `number`/`value` en rango 0..127 (program_change ignora `value`).
- UI: inspector `midi_destination` (dropdown de destinos, molde `osc_destination`) +
  `midi_messages` (filas: dropdown de tipo + inputs canal/número/valor, molde
  `osc_args`/`sends`); pestaña **MIDI** en el panel inferior (molde `osc_destinations.js`,
  con dropdown de puerto desde `list_midi_ports`); icono `midi`; módulo puro
  `midi_messages.mjs`. La cue aparece sola en la paleta (registry-driven).

## C. Feedback de LEDs (`FeedbackBinding` standalone)

### Modelo

Catálogo abierto simétrico con triggers, a nivel de show:

```
struct FeedbackState  { std::string kind; nlohmann::json params; };
struct FeedbackOutput { std::string destination; std::string type;  // "note_on"/"cc"
                        int channel; int number; int on_value; int off_value; };
struct FeedbackBinding{ std::string id; FeedbackState state; FeedbackOutput output;
                        bool enabled{true}; };
```

- `kind` del estado: `"cue"` (params `{cue_id}`), `"action_button"` (params
  `{page,row,col}`), `"transport"` (params `{op}`). Params opaco: el core no aprende el
  catálogo (molde `TriggerAction`).
- `FeedbackOutput.type` = tipo de mensaje del LED (`note_on` con velocity = color, o `cc`
  con value): distintos controladores usan uno u otro. Reusa el encoder `midi_message`.
- En `Show.feedback` + `find_feedback`. Comandos `add/edit/remove_feedback` en el bridge
  (molde de los comandos de trigger, `commands.cpp:70-83`).
- **Persistencia + snapshot**: serializar en `show_to_json`/`show_from_json` (junto a
  `triggers`), igual que los destinos MIDI: persiste y alimenta la UI vía el snapshot.
- Sin bump de `format_version`.

### FeedbackDriver

Dos capas por una restricción de acceso al engine: el listener del bus **no** recibe
`Engine&` (solo `Event`); todo lo que lee el engine va por `EngineThread::post` (molde del
handler de triggers `plugin_main.cpp:217` y el autosave `:246`). `BusManager`/`EventLogger`
se suscriben al bus pero no consultan el engine — no hay precedente de listener que lo lea.

- **Detección**: se suscribe al `EventBus` en el constructor, desuscribe en el destructor
  (molde `BusManager` `bus_manager.cpp:27`). El listener corre en el engine thread
  (`events.h:81`) pero sin `Engine&`.
- **Filtro**: reacciona solo al conjunto discreto de eventos —
  `cue_started`/`cue_stopped`/`cue_finished`/`cue_devamped`,
  `cue_paused`/`cue_resumed`, `transport_paused`/`transport_resumed`,
  `active_set_changed`/`active_list_changed` (repintar al cambiar de set/lista),
  `show_loaded` (sync inicial de todos los LEDs). Ignora los de alta frecuencia
  (`cue_progress`, `bus_level`, `playhead_moved`): reaccionar a ellos postearía por tick.
- **Evaluación**: ante un evento relevante, el listener hace
  `engine_thread.post([this](Engine& e){ reevaluate(e); })`. Dentro del lambda posteado
  (engine thread, con `Engine&`), `reevaluate` recorre los bindings enabled, evalúa
  `feedback_active(e, state)`, compara con un cache por binding, y al cambiar codifica
  note/cc con `on_value`/`off_value` y lo envía por el `MidiSender` (también engine thread).
  Latencia: un tick (~5ms), irrelevante para LEDs.
- `feedback_active(engine, state) -> bool` host-side (testeable con estado de engine fake):
  `cue` → `engine.live_count(cue_id) > 0`; `transport` →
  `engine.snapshot().transport_paused` (no hay getter público de transporte, solo el
  snapshot, `plugin_main.cpp:79`); `action_button` → `resolve_button_cue(show, page, row,
  col)` (helper factorizado de `press_button`, `bridge_commands.cpp:120-130`) y luego
  `live_count`.
- Sync inicial: `show_loaded` y el re-resolve de destinos (hotplug) fuerzan una reevaluación
  completa que emite el estado actual (on/off) de cada binding para que la superficie
  refleje la realidad.

## D. Wiring (`plugin_main`)

- `g_midi = std::make_unique<RealMidiSender>()`; `g_registry.register_type(
  std::make_shared<MidiCueType>(*g_midi))` (molde de `g_osc` / `OscCueType`,
  `plugin_main.cpp:143`).
- `g_feedback = std::make_unique<FeedbackDriver>(*g_engine, g_bus, *g_midi)` (`*g_engine`
  = el `EngineThread`, para `post`); se suscribe al `g_bus` en el constructor (molde
  `BusManager`); creado tras el engine y destruido antes del join (desuscribe en el
  destructor).
- `BridgeContext.midi` sincronizado en `open_show` y cada comando de destino MIDI. Los
  bindings de feedback viven en el show (sin sync extra).

## Verificación

- Core: data + comandos de `MidiDestination` y `FeedbackBinding` (round-trip/undo).
- Host: bytes de `midi_message`; `MidiCueType` validate/start/send con fake sender;
  `feedback_active` + driver diff/send con fake sender y estado de engine fake; comandos
  de destino MIDI y de feedback.
- Node: `midi_messages.mjs`.
- Sonda CDP: pestaña MIDI (add destino), inspector de cue MIDI, pestaña Feedback (add
  binding), sin excepciones.
- Smoke en vivo con loopMIDI (puerto virtual) + monitor MIDI: confirma los bytes de
  MIDI-out y el feedback dirigiendo estado del engine. De paso ejercita end-to-end la
  entrada MIDI de s73 (aún sin probar por falta de hardware).
- Dos gap-checks (patrón del proyecto): uno tras la spec, uno tras el plan.

## Hotplug de puertos de salida (decisión s74: opción a)

`RealMidiSender` resuelve `port_name -> índice` por enumeración, pero los índices cambian
con hotplug. Decisión del usuario: **rescan periódico de salida**, simétrico con la entrada
(`real_trigger_input.cpp:72`, rescan cada 1.5s). Un controlador conectado a mitad de show
enciende sus LEDs solo. El `RealMidiSender` mantiene un timer que re-resuelve el mapa
`dest_id -> puerto` cuando cambia el conteo de puertos; tras re-resolver, dispara un
re-sync de feedback para repintar los LEDs del controlador recién llegado.

## Fuera de alcance

- HTTP-out (slice posterior; mismo patrón de cue de integración: seam `HttpSender` +
  QNetworkAccessManager marshalado al hilo GUI).
- Tipos MIDI fuera del conjunto base (pitch-bend, aftertouch, sysex): no en este slice.
- Note-off automático / duración en la cue MIDI-out: mensajes crudos (ver B).
- Mapeo de paginación de superficie en el feedback: el LED es fijo por binding; si la
  superficie física pagina, el binding de un botón de otra página no se corresponde con el
  pad visible. Mapeo de superficie profundo, fuera de este slice.
