# Audio y buses

En Spectra el audio pasa por **buses**. Una cue de audio (o de vídeo con sonido) envía su
audio a uno o más buses; cada bus mezcla lo que recibe y lo lleva a las pistas de audio de
OBS.

## Envíos (por cue)

En el inspector de una cue de audio o de vídeo, el campo **Envíos** enumera los buses en
los que suena. Cada envío tiene su propio nivel (fader en dB), así que una cue puede
alimentar varios buses a niveles distintos. Una cue sin ningún bus que funcione se marca
como rota.

## Gestionar los buses (Ajustes → Buses)

**Ajustes → Buses** gestiona los buses del show. **Añadir bus** crea uno; todo show tiene
un bus **principal** que no se puede quitar (en un show nuevo se llama «Main»). A qué buses
envía una *cue* se elige en su inspector (**Envíos**, más arriba): el diálogo define los
buses y el inspector los asigna.

![Ajustes, Buses: tres buses con nivel, silencio, balance, pistas y monitorización](../../images/es/settings-buses.png)

Cada fila de bus tiene:

| Control | Notas |
|---------|-------|
| **Nombre** | Renombra el bus. |
| **Volumen** | Fader de nivel con lectura en dB. |
| **Silenciar** (**M**) | Silencia el bus o le devuelve el sonido. |
| **Balance** | Balance I/D; doble clic lo centra. |
| **Pistas 1–6** | A cuáles de las seis pistas de audio de OBS va el bus. |
| **Monitorización** | Sin monitorización, Solo monitor o Monitor y salida. Un bus al que nunca se le ha puesto usa la de **Ajustes → General**. |
| **✕** | Quita el bus (no sale en el principal). |

### Oír el show en este equipo

Un bus va a la salida de OBS, es decir, a la grabación y a la emisión, y con **Sin
monitorización** a ningún sitio más. Eso es lo que viene por defecto, y los altavoces del
equipo quedan en silencio. Para oír un bus aquí, o mandarlo al equipo de sonido de la sala
desde este ordenador, ponlo en **Monitor y salida** o en **Solo monitor**. Por dónde sale
el audio monitorizado se elige en OBS, en **Ajustes → Audio → Avanzado → Dispositivo de
monitorización de audio**.

Cada bus aparece también en el mezclador de audio de OBS, como *Spectra Bus:* y su nombre.

Cambiar de colección de escenas en OBS para todo lo que esté sonando, porque OBS retira
todas las fuentes. El show sigue abierto y sus buses vuelven con sus niveles.

Los faders, el silencio y el balance de los buses actúan al momento; el show recoge sus
valores cuando guardas.
