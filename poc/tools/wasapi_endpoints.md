# Qué acepta cada endpoint de esta máquina

Medido en s113 con `wasapi-manual.exe <device_id> shared|exclusive material-48000-plain.wav`,
fuera de OBS. El modo exclusivo no negocia: los candidatos se prueban en orden de fidelidad
descendente (float32, int32, int24, int16) y se abre el primero que devuelve `S_OK`.

| Endpoint | Modo | Formato negociado | Búfer | `GetStreamLatency` |
|---|---|---|---|---|
| Synaptics HD Audio | compartido | 48000 Hz, 2 ch, float32 | 1056 tramas (22,00 ms) | 0,00 ms |
| Synaptics HD Audio | exclusivo | 48000 Hz, 2 ch, **int16** | 160 tramas (3,33 ms) | 3,33 ms |
| Philips FTV (HDMI) | compartido | 48000 Hz, 2 ch, float32 | 1056 tramas (22,00 ms) | 0,00 ms |
| Philips FTV (HDMI) | exclusivo | 48000 Hz, 2 ch, **int16** | 160 tramas (3,33 ms) | 3,33 ms |

Ids: `synaptics = {0.0.0.00000000}.{8f642c0f-e0b1-4b14-b1ef-5fa7b8a12770}`,
`philips = {0.0.0.00000000}.{f3366269-154a-46c1-a030-790fe22fe9c8}`.

## Lo que esto decide

- **Ningún endpoint de esta máquina acepta float ni más de 16 bits en exclusivo.** Los tres
  candidatos por encima de int16 se rechazan en los dos. La cuantización a int16 la hacemos
  nosotros con el divisor 32768, el mismo del decodificador, así que material de 16 bits pasa
  exacto; material de más profundidad no puede salir por este camino sin perder bits, y eso es un
  dato de C2, no una limitación de la implementación.
- **El búfer del dispositivo en exclusivo es 6,6 veces más corto** que en compartido, y sale del
  periodo mínimo del dispositivo, no de una elección nuestra.
- **`GetStreamLatency` devuelve 0 en compartido** en los dos endpoints. En exclusivo devuelve
  exactamente el búfer. Eso lo inhabilita como término de la latencia de B3 en compartido: la cifra
  de B3 se mide, no se modela, salvo en el caso exclusivo de B4.
- Los dos endpoints se comportan igual, así que la réplica en un segundo dispositivo no distingue
  entre formatos ni profundidades: distingue driver y ruta física.

## Sin verificar todavía

- Que suene lo que se escribe. `wasapi-manual` reporta 0 fallos de escritura y las tramas
  entregadas, lo que dice que el cliente aceptó todo, no que el altavoz lo emitiera. La
  confirmación de oído y la captura por loopback son la Task 5.
