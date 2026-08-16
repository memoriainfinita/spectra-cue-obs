# ¿Puede la captura por loopback oír un flujo en modo exclusivo?

**No.** Verificado en s113, no supuesto. El spec lo daba por conocido, y de eso dependía que la
sonda de B2 no grabase silencio y se leyera como cero clicks.

Todo con `wasapi-manual.exe`, **sin OBS**: sin colección de escenas, sin cadena de monitoring y sin
cargar el plugin. Endpoint Synaptics HD Audio
(`{0.0.0.00000000}.{8f642c0f-e0b1-4b14-b1ef-5fa7b8a12770}`), material `material-48000-plain.wav`.

## Método

Dos procesos. Primero arranca el grabador —`wasapi_manual loopback <id> <s> <out.wav>`—, que mide
medio segundo de suelo antes de armarse; después entra el reproductor. El orden importa: en la
primera toma se lanzó al revés y la ventana de suelo se comió el tono, con lo que suelo y pico
salieron iguales (0,985 los dos) y la toma se leyó como muda. Es el mismo fallo que la regla del
banco previene, cometido en vivo.

## Resultado

| Toma | Tramas capturadas | Suelo | Pico tras armar | Veredicto |
|---|---|---|---|---|
| Reproducción **compartida** (control) | 258240 (5,38 s) | 0,000000 | **0,986626** | oye |
| Reproducción **exclusiva** | **0** | 0,000000 | 0,000000 | no oye |
| **Reposo**, nada sonando (control) | **0** | 0,000000 | 0,000000 | no oye |

El control en compartido es lo que hace válida la toma: sin él, "no se oye" no distingue entre un
flujo inaudible y una sonda rota.

**No es que capture silencio: no capta ni una trama.** El loopback en compartido no entrega paquetes
cuando el motor compartido no corre, y eso es exactamente lo que un flujo exclusivo produce, porque
se salta ese motor. La toma en reposo lo confirma: mismo cero, misma causa.

La grabación del control contiene el tono, no un pico suelto: 480 Hz medidos por cruces por cero,
primera muestra fuerte a 0,016 s y última a 4,991 s de una reproducción de 5,00 s.

## Consecuencias

- **B4 se queda como modelo, no como observación**, tal y como el plan preveía: latencia declarada
  por `GetStreamLatency` más el búfer, y confirmación de oído del usuario. En Synaptics y en Philips
  las dos cifras coinciden en 3,33 ms (`wasapi_endpoints.md`).
- **Un endpoint tomado en exclusivo no admite a nadie más.** Abrir el mismo endpoint en compartido
  mientras el exclusivo lo sostiene falla con `0x8889000A` (`AUDCLNT_E_DEVICE_IN_USE`), medido. Si la
  salida propia va en exclusivo, OBS **no puede** sonar por ese mismo dispositivo: exige endpoint
  dedicado. Es una restricción de producto, no del banco.
- **El nivel capturado no es comparable con el del archivo.** El material tiene pico 20000 y la
  grabación 32329: el loopback toma la mezcla después del control de volumen del sistema. Cada toma
  se juzga contra su propio suelo, nunca contra el material.

## Lo que esto no dice

- Nada sobre si el exclusivo tiene menos clicks que el compartido. Esa comparación (B2) solo puede
  hacerse por loopback entre **compartido** nuestro y **monitoring de OBS**, que es lo que el plan ya
  contempla.
